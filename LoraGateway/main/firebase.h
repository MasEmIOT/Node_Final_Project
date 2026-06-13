/* firebase.h - Ghi du lieu len Firebase Realtime Database qua REST */
#pragma once

#include "esp_err.h"
#include "esp_http_client.h"

/*
 * Gui JSON len <FIREBASE_URL>/<subpath>.json (them ?auth=... neu co cau hinh).
 * method: HTTP_METHOD_PUT (ghi de) hoac HTTP_METHOD_POST (push them ban ghi moi).
 */
esp_err_t firebase_send(const char *subpath, esp_http_client_method_t method, const char *json);
