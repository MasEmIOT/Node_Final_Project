/*
 * LoRa Gateway - ESP32-S3 (chi LoRa, khong cam bien)
 *
 *   - Nhan goi MA HOA tu nhieu node, GIAI MA (AES/ASCON), tra ACK kem RSSI uplink.
 *   - Theo doi TUNG NODE: cam bien, RSSI/SNR/PDR, RTT, khoang cach, proc/enc time,
 *     bang thong (goi/gio), thoi gian phan ung.
 *   - FSM SAFE/WARN/EMERGENCY + alert (toan cuc, dieu khien tu HIL tool).
 *   - Profiling: heap + %CPU 2 core.
 *   - Kenh USB Serial JSON cho HIL tool (telemetry per-node + status gateway).
 *   - Day du lieu len Firebase theo nodes/<id>/latest + history.
 *   - Watchdog.
 */
#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "esp_log.h"
#include "esp_err.h"
#include "esp_timer.h"
#include "esp_task_wdt.h"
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

#define TEMP_WARN_C    40.0f
#define TEMP_EMERG_C   50.0f
#define LINK_STALE_MS  12000
#define MAX_NODES      16

static const char *TAG = "gateway";

/* ---------------- Trang thai tung node ---------------- */
typedef struct {
    bool     used;
    uint8_t  node_id;
    float    t, h, lux, press, bmp_t;
    bool     sht_ok, bmp_ok, bh_ok;
    int16_t  rssi;       /* uplink RSSI gateway thay */
    float    snr;
    uint16_t rtt_ms, dist_dm, proc_us, enc_us;
    uint8_t  algo;
    uint32_t gw_proc_us; /* thoi gian gateway xu ly 1 goi */
    int64_t  last_rx_us;
    int64_t  last_pkt_us;
    uint32_t rx_count;
    bool     seq_init;
    uint16_t first_seq, last_seq;
    double   pph_ema;    /* goi/gio (EMA) */
} node_state_t;

static node_state_t s_nodes[MAX_NODES];

/* Loi mo phong tu HIL tool (toan cuc) */
static bool s_sim_i2c_fault, s_sim_lora_jam, s_force_emergency;

static SemaphoreHandle_t g_lock;
#define LOCK()    xSemaphoreTake(g_lock, portMAX_DELAY)
#define UNLOCK()  xSemaphoreGive(g_lock)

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
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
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

/* ---------------- Node table ---------------- */
static node_state_t *find_node(uint8_t id)
{
    for (int i = 0; i < MAX_NODES; i++) {
        if (s_nodes[i].used && s_nodes[i].node_id == id) return &s_nodes[i];
    }
    for (int i = 0; i < MAX_NODES; i++) {
        if (!s_nodes[i].used) {
            memset(&s_nodes[i], 0, sizeof(s_nodes[i]));
            s_nodes[i].used = true;
            s_nodes[i].node_id = id;
            return &s_nodes[i];
        }
    }
    return NULL;
}

/* ---------------- FSM ---------------- */
static const char *node_fsm(const node_state_t *n, int *alert)
{
    int64_t now = esp_timer_get_time();
    bool stale = (now - n->last_rx_us) > (int64_t)LINK_STALE_MS * 1000;
    const char *fsm;
    if (s_force_emergency || n->t >= TEMP_EMERG_C) {
        fsm = "EMERGENCY";
    } else if (s_sim_i2c_fault || s_sim_lora_jam || stale || n->t >= TEMP_WARN_C) {
        fsm = "WARN";
    } else {
        fsm = "SAFE";
    }
    *alert = (strcmp(fsm, "SAFE") != 0) ? 1 : 0;
    return fsm;
}

/* ---------------- Telemetry JSON ---------------- */
static void emit_node_json(const node_state_t *n, uint8_t c0, uint8_t c1)
{
    node_state_t s = *n;   /* da nam trong LOCK khi goi */

    uint32_t pdr = 100;
    if (s.seq_init) {
        uint32_t span = (uint32_t)(s.last_seq - s.first_seq) + 1;
        if (span > 0) { pdr = (s.rx_count * 100U) / span; if (pdr > 100) pdr = 100; }
    }
    int16_t rssi = s.rssi; float snr = s.snr;
    if (s_sim_lora_jam) { rssi -= 40; snr -= 10.0f; if (pdr > 20) pdr = 20; }

    int alert = 0;
    const char *fsm = node_fsm(&s, &alert);
    int online = ((esp_timer_get_time() - s.last_rx_us) < (int64_t)LINK_STALE_MS * 1000) ? 1 : 0;

    char line[480];
    snprintf(line, sizeof(line),
        "{\"type\":\"node\",\"node\":%u,"
        "\"sys\":{\"heap\":%u,\"c0_cpu\":%u,\"c1_cpu\":%u},"
        "\"sensor\":{\"t\":%.1f,\"h\":%.1f,\"lux\":%.0f,\"press\":%.1f,\"bmp_t\":%.1f},"
        "\"lora\":{\"rssi\":%d,\"snr\":%.1f,\"pdr\":%u,\"ul_rssi\":%d},"
        "\"metrics\":{\"rtt\":%u,\"dist\":%.1f,\"proc\":%u,\"enc\":%u,\"resp\":%u,"
        "\"gwproc\":%u,\"pph\":%.0f,\"algo\":\"%s\"},"
        "\"alert\":%d,\"fsm\":\"%s\",\"online\":%d}",
        (unsigned)s.node_id,
        (unsigned)esp_get_free_heap_size(), (unsigned)c0, (unsigned)c1,
        (double)s.t, (double)s.h, (double)s.lux, (double)s.press, (double)s.bmp_t,
        (int)rssi, (double)snr, (unsigned)pdr, (int)s.rssi,
        (unsigned)s.rtt_ms, (double)s.dist_dm / 10.0, (unsigned)s.proc_us,
        (unsigned)s.enc_us, (unsigned)s.rtt_ms, (unsigned)s.gw_proc_us,
        s.pph_ema, crypto_algo_name(s.algo),
        alert, fsm, online);
    serial_cmd_send_line(line);
}

static void telemetry_task(void *arg)
{
    (void)arg;
    esp_task_wdt_add(NULL);
    while (1) {
        uint8_t c0 = 0, c1 = 0;
        cpu_load_sample(&c0, &c1);

        int online = 0;
        LOCK();
        for (int i = 0; i < MAX_NODES; i++) {
            if (s_nodes[i].used) {
                emit_node_json(&s_nodes[i], c0, c1);
                if ((esp_timer_get_time() - s_nodes[i].last_rx_us) < (int64_t)LINK_STALE_MS * 1000)
                    online++;
            }
        }
        UNLOCK();

        /* Dong trang thai gateway */
        char gw[256];
        snprintf(gw, sizeof(gw),
            "{\"type\":\"gw\",\"sys\":{\"heap\":%u,\"c0_cpu\":%u,\"c1_cpu\":%u},"
            "\"uptime\":%lld,\"nodes_online\":%d,\"wifi\":%d,\"fb_ok\":%d,\"algo\":\"%s\"}",
            (unsigned)esp_get_free_heap_size(), (unsigned)c0, (unsigned)c1,
            (long long)((esp_timer_get_time() - s_boot_us) / 1000000),
            online, wifi_sta_is_connected() ? 1 : 0, s_fb_ok ? 1 : 0,
            crypto_algo_name(CRYPTO_ALGO));
        serial_cmd_send_line(gw);

        esp_task_wdt_reset();
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

/* ---------------- Lenh tu HIL tool ---------------- */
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

    LOCK();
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
    UNLOCK();

    char resp[160];
    snprintf(resp, sizeof(resp), "{\"resp\":\"ok\",\"cmd\":\"%s\",\"target\":\"%s\"}", cmd, tgt);
    serial_cmd_send_line(resp);
}

/* ---------------- LoRa RX + decrypt + ACK ---------------- */
static void send_ack(uint8_t node_id, uint16_t seq, int16_t ul_rssi, float ul_snr)
{
    ack_packet_t ack;
    int8_t snr8 = (int8_t)((ul_snr > 127) ? 127 : (ul_snr < -128 ? -128 : ul_snr));
    ack_pkt_seal(&ack, node_id, seq, ul_rssi, snr8, ACK_STATUS_OK);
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
            int64_t t_proc0 = esp_timer_get_time();
            app_payload_t pl;
            uint8_t algo = 0;
            int r = packet_open(buf, len, CRYPTO_KEY, &pl, &algo);
            if (r != 0) {
                ESP_LOGW(TAG, "Giai ma/xac thuc that bai (%d) - bo goi", r);
                vTaskDelay(1);
                continue;
            }

            /* Tra ACK ngay (kem RSSI/SNR uplink de node tinh khoang cach) */
            send_ack(pl.node_id, pl.seq, rssi, snr);
            led_blink(PIN_LED_B, 15);

            uint32_t gw_proc = (uint32_t)(esp_timer_get_time() - t_proc0);

            LOCK();
            node_state_t *n = find_node(pl.node_id);
            if (n) {
                n->sht_ok = (pl.flags & PKT_F_SHT30_OK) != 0;
                n->bmp_ok = (pl.flags & PKT_F_BMP180_OK) != 0;
                n->bh_ok  = (pl.flags & PKT_F_BH1750_OK) != 0;
                if (n->sht_ok) { n->t = pl.sht_temp_c; n->h = pl.sht_hum_pct; }
                if (n->bmp_ok) { n->bmp_t = pl.bmp_temp_c; n->press = pl.bmp_press_hpa;
                                 if (!n->sht_ok) n->t = pl.bmp_temp_c; }
                if (n->bh_ok)  { n->lux = pl.lux; }
                n->rssi = rssi; n->snr = snr;
                n->rtt_ms = pl.rtt_ms; n->dist_dm = pl.dist_dm;
                n->proc_us = pl.proc_us; n->enc_us = pl.enc_us; n->algo = pl.algo;
                n->gw_proc_us = gw_proc;

                int64_t now = esp_timer_get_time();
                if (n->last_pkt_us > 0) {
                    double dt_us = (double)(now - n->last_pkt_us);
                    if (dt_us > 0) {
                        double inst_pph = 3600e6 / dt_us;
                        n->pph_ema = (n->pph_ema <= 0) ? inst_pph
                                                       : (0.7 * n->pph_ema + 0.3 * inst_pph);
                    }
                }
                n->last_pkt_us = now;
                n->last_rx_us = now;
                if (!n->seq_init) {
                    n->seq_init = true; n->first_seq = pl.seq; n->last_seq = pl.seq;
                    n->rx_count = 1;
                } else {
                    if (pl.seq > n->last_seq) n->last_seq = pl.seq;
                    n->rx_count++;
                }
            }
            UNLOCK();

            ESP_LOGI(TAG, "Node %u | #%u | RSSI %d | SNR %.1f | %s | ~%.1fm rtt %ums | ACK gui",
                     (unsigned)pl.node_id, (unsigned)pl.seq, (int)rssi, (double)snr,
                     crypto_algo_name(pl.algo), (double)pl.dist_dm / 10.0, (unsigned)pl.rtt_ms);

            rx_item_t item;
            item.pl = pl; item.rssi = rssi; item.snr = snr;
            if (xQueueSend(s_queue, &item, 0) != pdTRUE) {
                ESP_LOGW(TAG, "Queue day, bo goi #%u", (unsigned)pl.seq);
            }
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
    char t1[16], h1[16], t2[16], pr[16], lx[16];
    uint8_t f = it->pl.flags;
    num_or_null(t1, sizeof(t1), (f & PKT_F_SHT30_OK)  != 0, it->pl.sht_temp_c, 2);
    num_or_null(h1, sizeof(h1), (f & PKT_F_SHT30_OK)  != 0, it->pl.sht_hum_pct, 1);
    num_or_null(t2, sizeof(t2), (f & PKT_F_BMP180_OK) != 0, it->pl.bmp_temp_c, 2);
    num_or_null(pr, sizeof(pr), (f & PKT_F_BMP180_OK) != 0, it->pl.bmp_press_hpa, 2);
    num_or_null(lx, sizeof(lx), (f & PKT_F_BH1750_OK) != 0, it->pl.lux, 1);

    snprintf(out, n,
        "{\"node\":%u,\"seq\":%u,"
        "\"temp\":%s,\"hum\":%s,\"temp_bmp\":%s,\"press\":%s,\"lux\":%s,"
        "\"rssi\":%d,\"snr\":%.1f,\"rtt\":%u,\"dist_m\":%.1f,"
        "\"proc_us\":%u,\"enc_us\":%u,\"algo\":\"%s\","
        "\"ts\":{\".sv\":\"timestamp\"}}",
        (unsigned)it->pl.node_id, (unsigned)it->pl.seq,
        t1, h1, t2, pr, lx,
        (int)it->rssi, (double)it->snr, (unsigned)it->pl.rtt_ms,
        (double)it->pl.dist_dm / 10.0, (unsigned)it->pl.proc_us, (unsigned)it->pl.enc_us,
        crypto_algo_name(it->pl.algo));
}

static void upload_task(void *arg)
{
    (void)arg;
    rx_item_t item;
    char json[384];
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
        if (s_fb_ok) {
            ESP_LOGI(TAG, "Firebase OK (node %u, #%u)", (unsigned)item.pl.node_id, (unsigned)item.pl.seq);
            led_blink(PIN_LED_G, 60);
        } else {
            ESP_LOGE(TAG, "Firebase LOI (node %u, #%u)", (unsigned)item.pl.node_id, (unsigned)item.pl.seq);
            led_blink(PIN_LED_R, 200);
        }
    }
}

/* ---------------- main ---------------- */
void app_main(void)
{
    s_boot_us = esp_timer_get_time();
    ESP_LOGI(TAG, "=== LORA GATEWAY (crypto %s, multi-node) ===", crypto_algo_name(CRYPTO_ALGO));

    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);

    g_lock = xSemaphoreCreateMutex();
    configASSERT(g_lock != NULL);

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
    xTaskCreatePinnedToCore(telemetry_task, "telemetry", 6144,  NULL, 4,  NULL, 0);
}
