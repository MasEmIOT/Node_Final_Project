#include <string.h>
#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_crt_bundle.h"
#include "sdkconfig.h"
#include "firebase.h"
#include "gw_config.h"

static const char *TAG = "firebase";

#define FB_MAX_TRIES   3

static esp_err_t firebase_send_once(const char *url, esp_http_client_method_t method,
                                    const char *json, int *out_status)
{
    esp_http_client_config_t cfg = {
        .url = url,
        .method = method,
        .crt_bundle_attach = esp_crt_bundle_attach,   /* TLS dung CA bundle cua IDF */
        .timeout_ms = 15000,
        .keep_alive_enable = false,
    };
    esp_http_client_handle_t cli = esp_http_client_init(&cfg);
    if (cli == NULL) {
        return ESP_FAIL;
    }
    esp_http_client_set_header(cli, "Content-Type", "application/json");
    esp_http_client_set_post_field(cli, json, (int)strlen(json));

    esp_err_t err = esp_http_client_perform(cli);
    *out_status = esp_http_client_get_status_code(cli);
    esp_http_client_cleanup(cli);
    return err;
}

esp_err_t firebase_send(const char *subpath, esp_http_client_method_t method, const char *json)
{
    char url[600];
    const char *base = GW_FIREBASE_URL;
    size_t blen = strlen(base);
    while (blen > 0 && base[blen - 1] == '/') {
        blen--;                                    /* bo dau '/' o cuoi URL */
    }

    int n;
    if (strlen(GW_FIREBASE_AUTH) > 0) {
        n = snprintf(url, sizeof(url), "%.*s/%s.json?auth=%s",
                     (int)blen, base, subpath, GW_FIREBASE_AUTH);
    } else {
        n = snprintf(url, sizeof(url), "%.*s/%s.json", (int)blen, base, subpath);
    }
    if (n <= 0 || n >= (int)sizeof(url)) {
        return ESP_ERR_INVALID_SIZE;
    }

    /* Thu lai vai lan: loi mo socket (DNS/TLS) thuong la tam thoi. */
    esp_err_t err = ESP_FAIL;
    int status = 0;
    for (int i = 0; i < FB_MAX_TRIES; i++) {
        err = firebase_send_once(url, method, json, &status);
        if (err == ESP_OK && (status == 200 || status == 204)) {
            return ESP_OK;
        }
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "HTTP loi (lan %d/%d): %s", i + 1, FB_MAX_TRIES, esp_err_to_name(err));
        } else {
            ESP_LOGW(TAG, "Firebase HTTP %d (lan %d/%d, path=%s)", status, i + 1, FB_MAX_TRIES, subpath);
        }
        vTaskDelay(pdMS_TO_TICKS(1000));
    }

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "HTTP that bai sau %d lan: %s (kiem tra Internet/DNS cua AP)",
                 FB_MAX_TRIES, esp_err_to_name(err));
        return err;
    }
    ESP_LOGE(TAG, "Firebase tra ve HTTP %d (path=%s) - kiem tra URL/rules/auth", status, subpath);
    return ESP_FAIL;
}
