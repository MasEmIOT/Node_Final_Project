/*
 * gw_config.h - CHINH SUA NHANH O DAY
 * ====================================
 * Doi WiFi / Firebase / tan so LoRa cho Gateway ngay tai file nay (khong can
 * vao menuconfig). Cac gia tri o day se DUOC UU TIEN hon Kconfig.
 */
#pragma once

/* ---------------- WiFi ---------------- */
#define GW_WIFI_SSID        "huu nam"
#define GW_WIFI_PASS        "matkhau987"

/* ---------------- Firebase Realtime Database ---------------- */
/* URL goc cua Realtime Database (lay trong Firebase console). Co the co/khong '/'
   o cuoi deu duoc - code tu cat. */
#define GW_FIREBASE_URL     "https://embedded-34716-default-rtdb.asia-southeast1.firebasedatabase.app"
/* Database secret hoac ID token. De "" (chuoi rong) neu rules dang o test mode. */
#define GW_FIREBASE_AUTH    ""

/* ---------------- LoRa (PHAI GIONG NODE) ---------------- */
#define GW_LORA_FREQ_HZ     433000000
#define GW_LORA_SF          9

/* ---------------- Watchdog ---------------- */
#define GW_WDT_TIMEOUT_S    10
