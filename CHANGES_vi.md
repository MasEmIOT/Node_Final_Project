# Tổng hợp thay đổi — Node & Gateway

## 1. Đổi BMP280 → BMP180
- Driver mới: `NodeSensor_test/main/bmp180.c` + `bmp180.h`
  (đọc EEPROM hiệu chuẩn AC1..MD, bù số nguyên theo datasheet Bosch, OSS=3).
- BMP180 địa chỉ I2C **cố định 0x77**, Chip ID `0xD0 = 0x55`.
- `main.c` của node giờ probe đúng 0x77 và gọi `bmp180_read()`.
- `CMakeLists.txt` thay `bmp280.c` bằng `bmp180.c`.
- `packet.h` (cả 2 project) đổi cờ `PKT_F_BMP280_OK` → `PKT_F_BMP180_OK`
  (giữ macro cũ trỏ tới cờ mới để không vỡ code), bump `SENSOR_PKT_VERSION = 2`.
- Trường gói tin giữ tên `bmp_temp_c`, `bmp_press_hpa` (dùng chung cho BMP180).
- *Lưu ý:* `bmp280.c/.h` vẫn còn trong thư mục nhưng **không còn được biên dịch**.

## 2. Chu kỳ nhanh 3–4 giây
- `CONFIG_NODE_SEND_INTERVAL_S`: range đổi thành **3–60**, mặc định **4** giây.
- Node đo thời gian "active" thực tế rồi light-sleep đúng phần còn lại để
  tổng chu kỳ bám sát giá trị cấu hình.

## 3. Cơ chế XÁC NHẬN (ACK) — trong ngân sách 3–4 giây
Gói ACK mới `ack_packet_t` (8 byte, magic `0x5A 0xA5`) trong `packet.h`.

Luồng 1 chu kỳ của Node (`send_with_ack`):
1. Đo sensor (~50 ms).
2. LoRa **TX** gói 28 byte (SF9/BW125 ≈ 120–180 ms airtime).
3. Chuyển sang **RX**, chờ ACL tối đa `CONFIG_NODE_ACK_TIMEOUT_MS` (mặc định **800 ms**).
4. Nếu không có ACK → gửi lại, tối đa `CONFIG_NODE_ACK_RETRIES` (mặc định **2**) lần.
5. Có ACK đúng `node_id`+`seq` → coi như chu kỳ thành công (LED xanh), **rồi mới** đi ngủ.

Ngân sách thời gian xấu nhất ≈ `(TX + 0.8s) × 3 lần` ≈ **< 3 s**, vẫn nằm trong 3–4 s.
Gateway (`send_ack`) trả ACK **ngay khi** nhận gói hợp lệ, trước khi làm việc nặng (Firebase).

## 4. Hybrid light-sleep + FreeRTOS (Node)
- Toàn bộ vòng lặp chạy trên 1 task FreeRTOS (`sensor_cycle_task`).
- Sau khi gửi+ACK xong → `esp_light_sleep_start()` phần thời gian còn lại
  (RTOS được giữ nguyên, không reset như deep sleep).
- **Thức dậy bởi**:
  - **Timer** — hết chu kỳ, đo lần kế tiếp;
  - **GPIO** — "sự kiện bất ngờ": chân `PIN_WAKE_EVENT = DIO0 (GPIO15)` của LoRa
    kéo lên khi có gói đến (radio để ở RX liên tục trong lúc ngủ).
- Bật/tắt qua `CONFIG_NODE_LIGHT_SLEEP` (mặc định bật). `PM_ENABLE=n` để tránh DFS
  can thiệp timing SPI/I2C.

## 5. Watchdog khi treo
- Cả Node và Gateway dùng **Task WDT** (`esp_task_wdt`):
  - Node: task `sensor_cycle` đăng ký WDT, `esp_task_wdt_reset()` ở mỗi bước;
    timeout `CONFIG_NODE_WDT_TIMEOUT_S` (mặc định 10 s) → panic/reset.
  - Gateway: task `lora_rx` và `telemetry` đăng ký WDT.
- `trigger_panic = true` ⇒ hệ treo quá timeout sẽ tự reset chip.

## 6. Gateway: ACK + FSM + Profiling + Kênh USB JSON (cho HIL tool)
- **ACK TX** mỗi khi nhận gói hợp lệ (mục 3).
- **FSM**: `SAFE / WARN / EMERGENCY` + cờ `alert` (ngưỡng nhiệt 40/50 °C,
  mất gói > 12 s, hoặc lệnh ép từ tool). 
- **Profiling FreeRTOS**: `cpu_load.c` ước lượng %CPU 2 core qua idle-hook;
  heap qua `esp_get_free_heap_size()`.
- **Kênh USB Serial JSON**: `serial_cmd.c` đọc lệnh JSON từ PC (UART0) và
  phát telemetry 1 dòng/giây đúng định dạng HIL tool yêu cầu.
  *Tự parse JSON bằng tay (không cần cJSON)* → tránh lỗi component `json` trên ESP-IDF v6.
- **Vẫn giữ Firebase** qua WiFi như cũ (PUT latest + POST history).
- `sdkconfig.defaults` ép console UART0 @115200 để PC nói chuyện được.

### Sửa nhanh WiFi / Firebase / LoRa — `LoraGateway/main/gw_config.h`
Mở **`gw_config.h`** và đổi trực tiếp (không cần `menuconfig`):
```c
#define GW_WIFI_SSID        "huu nam"
#define GW_WIFI_PASS        "matkhau987"
#define GW_FIREBASE_URL     "https://embedded-34716-default-rtdb.asia-southeast1.firebasedatabase.app/"
#define GW_FIREBASE_AUTH    ""          // de rong neu rules test mode
#define GW_LORA_FREQ_HZ     433000000   // PHAI GIONG NODE
#define GW_LORA_SF          9           // PHAI GIONG NODE
```
Các giá trị này được ưu tiên; mục tương ứng trong menuconfig không còn tác dụng.

## 7. Build firmware (ESP-IDF)
```bat
REM Node
cd NodeSensor_test
idf.py set-target esp32s3
idf.py menuconfig      REM "Node Sensor Configuration": chỉnh interval/ACK/sleep/WDT
idf.py build flash monitor

REM Gateway
cd ..\LoraGateway
idf.py set-target esp32s3
idf.py menuconfig      REM "LoRa Gateway Configuration": WiFi/Firebase/SF/WDT
idf.py build flash monitor
```
> Quan trọng: `LORA_FREQ_HZ`, `LORA_SF`, `LORA_BW_HZ`, `LORA_SYNC_WORD`
> **phải giống nhau** giữa Node và Gateway. Với chu kỳ 3–4 s nên dùng SF7–9.

## 8. Tool giám sát/test
Xem `HIL_Tool/README.md` — chạy bằng Python hoặc build `EdgeProfiler.exe`.
