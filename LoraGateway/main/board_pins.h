/*
 * board_pins.h - Gateway chay tren cung PCB "Node Sensor" Rev 1.0 (ESP32-S3-WROOM-1),
 * chi dung LoRa + LED. Pin map giong het node.
 */
#pragma once

#include "driver/gpio.h"

/* ---------- LoRa SX1278 (Ra-02) ---------- */
#define PIN_LORA_SCK        GPIO_NUM_10
#define PIN_LORA_MISO       GPIO_NUM_11
#define PIN_LORA_MOSI       GPIO_NUM_12
#define PIN_LORA_NSS        GPIO_NUM_13
#define PIN_LORA_RST        GPIO_NUM_9
#define PIN_LORA_DIO0       GPIO_NUM_15   /* khong dung trong code (polling) */

/* Sync word rieng cho mang nay - PHAI GIONG NHAU o Node va Gateway */
#define LORA_SYNC_WORD      0x12
#define LORA_BW_HZ          125000
#define LORA_CR_DENOM       5             /* coding rate 4/5 */

/* ---------- LED bao trang thai ---------- */
#define PIN_LED_B           GPIO_NUM_39
#define PIN_LED_G           GPIO_NUM_40
#define PIN_LED_R           GPIO_NUM_41
#define LED_ON_LEVEL        1             /* doi thanh 0 neu LED noi kieu active-low */
