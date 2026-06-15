/*
 * LoRa Gateway - ESP32-S3 (RELAY MONG)
 *
 * Triet ly: NODE tinh toan toan bo (edge computing). Gateway chi:
 *   1) Nhan goi MA HOA, GIAI MA (AES/ASCON), tra ACK kem RSSI uplink.
 *   2) CHUYEN TIEP nguyen cac so lieu node da tinh (rtt, distance, pph, sps,
 *      tx/ack count, FSM...) ra USB Serial JSON cho HIL tool + len Firebase.
 *   3) Chen them duy nhat thong tin chi gateway biet: RSSI/SNR do duoc,
 *      tai nguyen cua chinh gateway, va override mo phong loi khi chay test.
 *
 * Khong con: bang theo doi seq, tinh PDR/bang thong, FSM... (da chuyen sang node).
 */
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "esp_log.h"
#include "esp_err.h"
#include "esp_timer.h"
#include "esp_task_wdt.h"
#include "esp_sntp.h"
#include "nvs_flash.h"
#include "driver/gpio.h"
#include "sdkconfig.h"

#include "board_pins.h"
#include "packet.h"
#include "crypto.h"
#include "crypto_cfg.h"
#include "sx127x.h"
#include "wifi_sta.h"
#include "firebase.h"
#include "cpu_load.h"
#include "serial_cmd.h"
#include "gw_config.h"

static const char *TAG = "gateway";

/* Loi mo phong tu HIL tool (chi dung khi chay test) */
static volatile bool s_sim_i2c_fault, s_sim_lora_jam, s_force_emergency;

static int64_t s_boot_us;
static volatile bool s_fb_ok = false;

typedef struct {
    app_payload_t pl;
    int16_t rssi;
    float   snr;
} rx_item_t;
static QueueHandle_t s_queue;

/* ---------------- LED ---------------- */
static void leds_init(void)
{
    gpio_config_t io = {
        .pin_bit_mask = (1ULL << PIN_LED_R) | (1ULL << PIN_LED_G) | (1ULL << PIN_LED_B),
        .mode = GPIO_MODE_OUTPUT,
    };
    ESP_ERROR_CHECK(gpio_config(&io));
    gpio_set_level(PIN_LED_R, !LED_ON_LEVEL);
    gpio_set_level(PIN_LED_G, !LED_ON_LEVEL);
    gpio_set_level(PIN_LED_B, !LED_ON_LEVEL);
}
static void led_blink(gpio_num_t pin, uint32_t ms)
{
    gpio_set_level(pin, LED_ON_LEVEL);
    vTaskDelay(pdMS_TO_TICKS(ms));
    gpio_set_level(pin, !LED_ON_LEVEL);
}

/* ---------------- Lenh tu HIL tool (mo phong loi) ---------------- */
static bool json_get_str(const char *json, const char *key, char *out, size_t n)
{
    char pat[40];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    const char *p = strstr(json, pat);
    if (!p) return false;
    p += strlen(pat);
    while (*p == ' ' || *p == ':') p++;
    if (*p != '"') return false;
    p++;
    size_t i = 0;
    while (*p && *p != '"' && i < n - 1) out[i++] = *p++;
    out[i] = '\0';
    return true;
}

static void serial_on_line(const char *line)
{
    if (line[0] != '{') return;
    char cmd[32] = {0}, tgt[32] = {0};
    if (!json_get_str(line, "cmd", cmd, sizeof(cmd))) return;
    json_get_str(line, "target", tgt, sizeof(tgt));

    if (strcmp(cmd, "inject_fault") == 0) {
        if (strcmp(tgt, "i2c") == 0 || strcmp(tgt, "sht30") == 0) s_sim_i2c_fault = true;
        else if (strcmp(tgt, "lora") == 0) s_sim_lora_jam = true;
    } else if (strcmp(cmd, "jam_lora") == 0) {
        s_sim_lora_jam = true;
    } else if (strcmp(cmd, "force_fsm") == 0 || strcmp(cmd, "force_emergency") == 0) {
        s_force_emergency = true;
    } else if (strcmp(cmd, "clear") == 0 || strcmp(cmd, "clear_faults") == 0 ||
               strcmp(cmd, "reset") == 0) {
        s_sim_i2c_fault = s_sim_lora_jam = s_force_emergency = false;
    }
    char resp[160];
    snprintf(resp, sizeof(resp), "{\"resp\":\"ok\",\"cmd\":\"%s\",\"target\":\"%s\"}", cmd, tgt);
    serial_cmd_send_line(resp);
}

/* ---------------- Chuyen tiep 1 goi node ra telemetry JSON ---------------- */
static void emit_node_line(const app_payload_t *pl, int16_t rssi, float snr)
{
    /* PDR do NODE cung cap: ack/tx */
    uint32_t pdr = (pl->tx_total > 0) ? ((uint32_t)pl->ack_total * 100U / pl->tx_total) : 100;

    /* FSM node tu quyet; gateway chi override khi test mo phong */
    const char *fsm = fsm_name(pl->fsm);
    if (s_force_emergency) fsm = "EMERGENCY";
    else if ((s_sim_i2c_fault || s_sim_lora_jam) && pl->fsm == FSM_SAFE) fsm = "WARN";
    int alert = (strcmp(fsm, "SAFE") != 0) ? 1 : 0;

    int16_t r = rssi; float sn = snr;
    if (s_sim_lora_jam) { r -= 40; sn -= 10.0f; if (pdr > 20) pdr = 20; }

    float sht_t = (pl->flags & PKT_F_SHT30_OK) ? pl->sht_temp_c : 0.0f;
    float hum   = (pl->flags & PKT_F_SHT30_OK) ? pl->sht_hum_pct : 0.0f;
    float bmp_t = (pl->flags & PKT_F_BMP180_OK) ? pl->bmp_temp_c : 0.0f;
    float press = (pl->flags & PKT_F_BMP180_OK) ? pl->bmp_press_hpa : 0.0f;
    float lux   = (pl->flags & PKT_F_BH1750_OK) ? pl->lux : 0.0f;
    float tshow = (pl->flags & PKT_F_SHT30_OK) ? sht_t : bmp_t;

    int backlog = (pl->flags & PKT_F_BACKLOG) ? 1 : 0;

    char line[640];
    snprintf(line, sizeof(line),
        "{\"type\":\"node\",\"src\":\"gw\",\"node\":%u,"
        "\"sys\":{\"heap\":%u,\"c0_cpu\":0,\"c1_cpu\":0},"
        "\"sensor\":{\"t\":%.1f,\"h\":%.1f,\"lux\":%.0f,\"press\":%.1f,\"bmp_t\":%.1f},"
        "\"lora\":{\"rssi\":%d,\"snr\":%.1f,\"pdr\":%u,\"ul_rssi\":%d},"
        "\"metrics\":{\"rtt\":%u,\"dist\":%.1f,\"proc\":%u,\"enc\":%u,\"pph\":%u,"
        "\"rx\":%u,\"sent\":%u,\"sps\":%.2f,\"algo\":\"%s\"},"
        "\"buf\":{\"count\":%u,\"cap\":%u,\"stored\":%u,\"flushed\":%u,\"dropped\":%u},"
        "\"backlog\":%d,\"epoch\":%u,"
        "\"alert\":%d,\"fsm\":\"%s\",\"online\":1}",
        (unsigned)pl->node_id,
        (unsigned)pl->heap_kb * 1024U,
        (double)tshow, (double)hum, (double)lux, (double)press, (double)bmp_t,
        (int)r, (double)sn, (unsigned)pdr, (int)rssi,
        (unsigned)pl->rtt_ms, (double)pl->dist_dm / 10.0, (unsigned)pl->proc_us,
        (unsigned)pl->enc_us, (unsigned)pl->pph,
        (unsigned)pl->ack_total, (unsigned)pl->tx_total, (double)pl->sps_x100 / 100.0,
        crypto_algo_name(pl->algo),
        (unsigned)pl->buf_count, (unsigned)pl->buf_cap, (unsigned)pl->buf_stored,
        (unsigned)pl->buf_flushed, (unsigned)pl->buf_dropped,
        backlog, (unsigned)pl->epoch,
        alert, fsm);
    serial_cmd_send_line(line);
}

/* ---------------- Trang thai gateway (1s/lan) ---------------- */
static void gw_status_task(void *arg)
{
    (void)arg;
    esp_task_wdt_add(NULL);
    while (1) {
        uint8_t c0 = 0, c1 = 0;
        cpu_load_sample(&c0, &c1);
        char gw[256];
        snprintf(gw, sizeof(gw),
            "{\"type\":\"gw\",\"sys\":{\"heap\":%u,\"c0_cpu\":%u,\"c1_cpu\":%u},"
            "\"uptime\":%lld,\"wifi\":%d,\"fb_ok\":%d,\"algo\":\"%s\"}",
            (unsigned)esp_get_free_heap_size(), (unsigned)c0, (unsigned)c1,
            (long long)((esp_timer_get_time() - s_boot_us) / 1000000),
            wifi_sta_is_connected() ? 1 : 0, s_fb_ok ? 1 : 0,
            crypto_algo_name(CRYPTO_ALGO));
        serial_cmd_send_line(gw);
        esp_task_wdt_reset();
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

/* Lay Unix epoch hien tai; 0 neu chua dong bo SNTP (de node khong sync nham). */
static uint32_t gw_epoch_now(void)
{
    time_t now = time(NULL);
    return (now > 1600000000) ? (uint32_t)now : 0;   /* > nam 2020 moi coi la hop le */
}

/* ---------------- LoRa RX + decrypt + ACK ---------------- */
static void send_ack(uint8_t node_id, uint16_t seq, int16_t ul_rssi, float ul_snr)
{
    ack_packet_t ack;
    int8_t snr8 = (int8_t)((ul_snr > 127) ? 127 : (ul_snr < -128 ? -128 : ul_snr));
    ack_pkt_seal(&ack, node_id, seq, ul_rssi, snr8, ACK_STATUS_OK, gw_epoch_now());
    sx127x_send((const uint8_t *)&ack, sizeof(ack), 1000);
    sx127x_start_rx();
}

static void lora_rx_task(void *arg)
{
    (void)arg;
    uint8_t buf[SX127X_MAX_PAYLOAD];
    esp_task_wdt_add(NULL);
    ESP_ERROR_CHECK(sx127x_start_rx());
    ESP_LOGI(TAG, "Dang lang nghe LoRa (giai ma %s)...", crypto_algo_name(CRYPTO_ALGO));

    while (1) {
        esp_task_wdt_reset();
        uint8_t len = 0;
        int16_t rssi = 0;
        float snr = 0;
        esp_err_t err = sx127x_receive(buf, sizeof(buf), &len, &rssi, &snr);

        if (err == ESP_OK && len >= sizeof(env_header_t) + ENV_TAG_LEN) {
            app_payload_t pl;
            uint8_t algo = 0;
            if (packet_open(buf, len, CRYPTO_KEY, &pl, &algo) != 0) {
                ESP_LOGW(TAG, "Giai ma/xac thuc that bai - bo goi");
                vTaskDelay(1);
                continue;
            }
            /* Tra ACK ngay (kem RSSI/SNR uplink de node tinh khoang cach) */
            send_ack(pl.node_id, pl.seq, rssi, snr);
            led_blink(PIN_LED_B, 12);

            /* Chuyen tiep nguyen so lieu node da tinh */
            emit_node_line(&pl, rssi, snr);

            ESP_LOGI(TAG, "Node %u #%u | RSSI %d SNR %.1f | %s | %.1fm rtt %ums | TX %u/ACK %u",
                     (unsigned)pl.node_id, (unsigned)pl.seq, (int)rssi, (double)snr,
                     crypto_algo_name(pl.algo), (double)pl.dist_dm / 10.0,
                     (unsigned)pl.rtt_ms, (unsigned)pl.tx_total, (unsigned)pl.ack_total);

            rx_item_t item = { .pl = pl, .rssi = rssi, .snr = snr };
            xQueueSend(s_queue, &item, 0);
        }
        vTaskDelay(1);
    }
}

/* ---------------- Upload Firebase ---------------- */
static void num_or_null(char *dst, size_t n, bool ok, float v, int prec)
{
    if (ok) snprintf(dst, n, "%.*f", prec, (double)v);
    else    snprintf(dst, n, "null");
}

static void build_json(const rx_item_t *it, char *out, size_t n)
{
    const app_payload_t *pl = &it->pl;
    char t1[16], h1[16], t2[16], pr[16], lx[16];
    uint8_t f = pl->flags;
    num_or_null(t1, sizeof(t1), (f & PKT_F_SHT30_OK)  != 0, pl->sht_temp_c, 2);
    num_or_null(h1, sizeof(h1), (f & PKT_F_SHT30_OK)  != 0, pl->sht_hum_pct, 1);
    num_or_null(t2, sizeof(t2), (f & PKT_F_BMP180_OK) != 0, pl->bmp_temp_c, 2);
    num_or_null(pr, sizeof(pr), (f & PKT_F_BMP180_OK) != 0, pl->bmp_press_hpa, 2);
    num_or_null(lx, sizeof(lx), (f & PKT_F_BH1750_OK) != 0, pl->lux, 1);

    int backlog = (f & PKT_F_BACKLOG) ? 1 : 0;
    /* Backlog: dung dung THOI DIEM goc (epoch ms). Live: timestamp cua server. */
    char ts[48];
    if (backlog && pl->epoch > 0) {
        snprintf(ts, sizeof(ts), "%llu", (unsigned long long)pl->epoch * 1000ULL);
    } else {
        snprintf(ts, sizeof(ts), "{\".sv\":\"timestamp\"}");
    }

    snprintf(out, n,
        "{\"node\":%u,\"seq\":%u,"
        "\"temp\":%s,\"hum\":%s,\"temp_bmp\":%s,\"press\":%s,\"lux\":%s,"
        "\"rssi\":%d,\"snr\":%.1f,\"rtt\":%u,\"dist_m\":%.1f,"
        "\"proc_us\":%u,\"enc_us\":%u,\"pph\":%u,\"tx\":%u,\"ack\":%u,"
        "\"backlog\":%d,\"epoch\":%u,"
        "\"fsm\":\"%s\",\"algo\":\"%s\",\"ts\":%s}",
        (unsigned)pl->node_id, (unsigned)pl->seq,
        t1, h1, t2, pr, lx,
        (int)it->rssi, (double)it->snr, (unsigned)pl->rtt_ms,
        (double)pl->dist_dm / 10.0, (unsigned)pl->proc_us, (unsigned)pl->enc_us,
        (unsigned)pl->pph, (unsigned)pl->tx_total, (unsigned)pl->ack_total,
        backlog, (unsigned)pl->epoch,
        fsm_name(pl->fsm), crypto_algo_name(pl->algo), ts);
}

static void upload_task(void *arg)
{
    (void)arg;
    rx_item_t item;
    char json[420];
    char path[64];

    while (1) {
        if (xQueueReceive(s_queue, &item, portMAX_DELAY) != pdTRUE) continue;
        if (!wifi_sta_wait_connected(30000)) {
            ESP_LOGW(TAG, "WiFi chua ket noi, bo goi #%u", (unsigned)item.pl.seq);
            continue;
        }
        build_json(&item, json, sizeof(json));

        snprintf(path, sizeof(path), "nodes/%u/latest", (unsigned)item.pl.node_id);
        esp_err_t e1 = firebase_send(path, HTTP_METHOD_PUT, json);
        snprintf(path, sizeof(path), "nodes/%u/history", (unsigned)item.pl.node_id);
        esp_err_t e2 = firebase_send(path, HTTP_METHOD_POST, json);

        s_fb_ok = (e1 == ESP_OK && e2 == ESP_OK);
        if (s_fb_ok) led_blink(PIN_LED_G, 60);
        else         led_blink(PIN_LED_R, 200);
    }
}

/* ---------------- main ---------------- */
void app_main(void)
{
    s_boot_us = esp_timer_get_time();
    ESP_LOGI(TAG, "=== LORA GATEWAY (relay mong, crypto %s) ===", crypto_algo_name(CRYPTO_ALGO));

    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);

    esp_task_wdt_config_t wdt_cfg = {
        .timeout_ms = GW_WDT_TIMEOUT_S * 1000, .idle_core_mask = 0, .trigger_panic = true,
    };
    if (esp_task_wdt_init(&wdt_cfg) == ESP_ERR_INVALID_STATE) {
        esp_task_wdt_reconfigure(&wdt_cfg);
    }

    leds_init();
    cpu_load_init();
    serial_cmd_init(serial_on_line);
    ESP_ERROR_CHECK(wifi_sta_start(GW_WIFI_SSID, GW_WIFI_PASS));

    /* SNTP: lay gio thuc de gan timestamp + dong bo cho node qua ACK */
    esp_sntp_setoperatingmode(ESP_SNTP_OPMODE_POLL);
    esp_sntp_setservername(0, "pool.ntp.org");
    esp_sntp_setservername(1, "time.google.com");
    esp_sntp_init();

    sx127x_config_t lora = {
        .spi_host = SPI2_HOST,
        .pin_sck  = PIN_LORA_SCK, .pin_miso = PIN_LORA_MISO, .pin_mosi = PIN_LORA_MOSI,
        .pin_nss  = PIN_LORA_NSS, .pin_rst  = PIN_LORA_RST,
        .freq_hz  = GW_LORA_FREQ_HZ, .sf = GW_LORA_SF,
        .bw_hz    = LORA_BW_HZ, .cr_denom = LORA_CR_DENOM,
        .tx_power_dbm = 17, .sync_word = LORA_SYNC_WORD, .preamble_len = 8,
    };
    while (sx127x_init(&lora) != ESP_OK) {
        ESP_LOGE(TAG, "Khoi tao LoRa that bai, thu lai sau 5s...");
        led_blink(PIN_LED_R, 200);
        vTaskDelay(pdMS_TO_TICKS(5000));
    }

    s_queue = xQueueCreate(24, sizeof(rx_item_t));
    configASSERT(s_queue != NULL);

    xTaskCreatePinnedToCore(lora_rx_task,   "lora_rx",   6144,  NULL, 10, NULL, 1);
    xTaskCreatePinnedToCore(upload_task,    "upload",    10240, NULL, 5,  NULL, 0);
    xTaskCreatePinnedToCore(gw_status_task, "gw_status", 4096,  NULL, 4,  NULL, 0);
}
