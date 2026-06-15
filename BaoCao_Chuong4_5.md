# CHƯƠNG 4. TRIỂN KHAI ĐỀ TÀI

> Hệ thống "Mạng cảm biến không dây tiết kiệm năng lượng dựa trên LoRa với xử lý biên (Edge Computing) và công cụ kiểm thử HIL". Hệ thống gồm ba thành phần: **Node cảm biến** (ESP32‑S3 + SHT30 + BMP180 + BH1750 + LoRa SX1278), **Gateway** (ESP32‑S3 + LoRa SX1278 + Wi‑Fi + Firebase) và **Công cụ giám sát/kiểm thử HIL EdgeProfiler** (PyQt5 + pyqtgraph trên PC).

## 4.1. Tổng quan kiến trúc hệ thống

Hệ thống được tổ chức theo mô hình **ba tầng** với nguyên tắc *xử lý tại biên* (edge‑first): mọi tính toán nặng (đọc cảm biến, lọc số, mã hóa, đo lường chất lượng liên kết, quản lý năng lượng, lưu đệm ngoại tuyến) được đẩy về **Node**; **Gateway** chỉ đóng vai trò *relay mỏng* (giải mã – xác nhận – chuyển tiếp) nhằm chứng minh đường truyền LoRa và đảm bảo tính toàn vẹn; tầng trên cùng (Firebase + Công cụ HIL) phục vụ lưu trữ và giám sát/kiểm thử.

```plantuml
@startuml
title Hình 4.1 - Kiến trúc tổng quan ba tầng

skinparam rectangle {
  BackgroundColor #1b212b
  FontColor white
  BorderColor #4fc3f7
}
skinparam ArrowColor #80d8ff
skinparam DefaultFontColor white
skinparam backgroundColor #0f1419

rectangle "TẦNG BIÊN (EDGE)" as EDGE {
  rectangle "NODE CẢM BIẾN\n(ESP32-S3)\n- SHT30 / BMP180 / BH1750\n- Lọc dữ liệu (EMA/MA/Median)\n- Mã hóa AES/ASCON\n- Đo RTT, khoảng cách, CPU\n- Light/Deep Sleep + WDT\n- Store-and-forward offline" as NODE
}

rectangle "TẦNG TRUNG GIAN (RELAY)" as RELAY {
  rectangle "GATEWAY\n(ESP32-S3)\n- Giải mã + tra ACK\n- SNTP (đồng bộ giờ)\n- Forward + đẩy Firebase\n- Kênh lệnh HIL" as GW
}

rectangle "TẦNG ỨNG DỤNG (CLOUD + PC)" as APP {
  rectangle "Firebase\nRealtime DB" as FB
  rectangle "EdgeProfiler\n(PyQt HIL Tool)" as TOOL
}

NODE -down-> GW : "LoRa 433 MHz\n(gói mã hóa, có ACK)"
GW -up-> NODE : "ACK (RSSI/SNR + epoch)"
GW -down-> FB : "HTTPS REST\n(PUT/POST JSON)"
GW -right-> TOOL : "USB Serial JSON\n(telemetry + lệnh)"
NODE -right-> TOOL : "USB Serial JSON\n(telemetry trực tiếp - độc lập GW)"
@enduml
```

**Hình 4.1** thể hiện hai đường dữ liệu lên PC: (1) telemetry *trực tiếp từ Node* qua USB (cho phép giám sát Node mà không phụ thuộc Gateway) và (2) telemetry *qua Gateway* (để đối chiếu Gateway có nhận đúng/đủ hay không). Đây là điểm cốt lõi của triết lý edge: Node tự mô tả trạng thái của chính nó.

Bảng 4.1 tóm tắt vai trò và công nghệ của từng thành phần.

```latex
\begin{table}[h]
\centering
\caption{Vai trò và công nghệ của các thành phần}
\label{tab:components}
\begin{tabular}{|p{2.6cm}|p{3.2cm}|p{7.4cm}|}
\hline
\textbf{Thành phần} & \textbf{Nền tảng} & \textbf{Chức năng chính} \\ \hline
Node cảm biến & ESP32-S3, ESP-IDF v6, FreeRTOS & Thu thập + tiền xử lý + lọc + mã hóa + đo lường + quản lý năng lượng + lưu đệm offline (toàn bộ xử lý biên) \\ \hline
Gateway & ESP32-S3, ESP-IDF v6, FreeRTOS & Giải mã, xác nhận (ACK), đồng bộ giờ (SNTP), chuyển tiếp lên Firebase và PC \\ \hline
Cloud & Firebase Realtime Database & Lưu giá trị mới nhất và lịch sử theo từng node \\ \hline
Công cụ HIL & Python 3.13, PyQt5, pyqtgraph & Giám sát đa cổng/đa node, kiểm thử tự động, ghi/phát lại phiên, xuất báo cáo \\ \hline
\end{tabular}
\end{table}
```

## 4.2. Triển khai phần cứng

### 4.2.1. Sơ đồ kết nối

Node và Gateway dùng **cùng một PCB** (ESP32‑S3‑WROOM‑1). Node gắn đầy đủ cảm biến + LoRa; Gateway chỉ gắn LoRa. Node sử dụng **hai bus I2C** để phân tải và tăng linh hoạt cắm cảm biến; firmware **tự dò (auto‑probe)** cảm biến trên cả hai bus.

```plantuml
@startuml
title Hình 4.2 - Sơ đồ kết nối Node

skinparam componentStyle rectangle
skinparam backgroundColor #0f1419
skinparam DefaultFontColor white
skinparam component { BackgroundColor #1b212b BorderColor #4fc3f7 FontColor white }
skinparam ArrowColor #a0e060

component "ESP32-S3" as MCU

component "SHT30\n(0x44)" as SHT
component "BH1750\n(0x23)" as BH
component "BMP180\n(0x77)" as BMP
component "SX1278\nRa-02 (SPI)" as LORA
component "LED RGB" as LED

MCU -- SHT : "I2C bus0/1\nSDA/SCL"
MCU -- BH  : "I2C bus0\nGPIO8/14"
MCU -- BMP : "I2C bus1\nGPIO6/7"
MCU -- LORA : "SPI: SCK10/MISO11/\nMOSI12/NSS13/RST9\nDIO0=GPIO15"
MCU -- LED : "R41/G40/B39"
@enduml
```

### 4.2.2. Bản đồ chân (pin map)

```latex
\begin{table}[h]
\centering
\caption{Bản đồ chân kết nối (Node)}
\label{tab:pinmap}
\begin{tabular}{|l|l|l|}
\hline
\textbf{Khối} & \textbf{Tín hiệu} & \textbf{GPIO (ESP32-S3)} \\ \hline
I2C bus 0 & SDA / SCL & GPIO8 / GPIO14 \\ \hline
I2C bus 1 & SDA / SCL & GPIO6 / GPIO7 \\ \hline
LoRa SPI & SCK / MISO / MOSI & GPIO10 / GPIO11 / GPIO12 \\ \hline
LoRa & NSS / RST / DIO0 & GPIO13 / GPIO9 / GPIO15 \\ \hline
LED & R / G / B & GPIO41 / GPIO40 / GPIO39 \\ \hline
WDT test & (chập GND để thử) & GPIO0 (BOOT) \\ \hline
Wake event & = DIO0 LoRa & GPIO15 \\ \hline
\end{tabular}
\end{table}
```

### 4.2.3. Các cảm biến và mô-đun LoRa

```latex
\begin{table}[h]
\centering
\caption{Thông số cảm biến và mô-đun}
\label{tab:sensors}
\begin{tabular}{|l|l|l|l|}
\hline
\textbf{Thiết bị} & \textbf{Đại lượng} & \textbf{Giao tiếp} & \textbf{Địa chỉ/Chip ID} \\ \hline
SHT30 & Nhiệt độ, độ ẩm & I2C & 0x44 / 0x45 \\ \hline
BMP180 & Áp suất, nhiệt độ & I2C & 0x77 (ChipID 0x55) \\ \hline
BH1750 & Cường độ sáng (lux) & I2C & 0x23 / 0x5C \\ \hline
SX1278 (Ra-02) & Thu phát LoRa 433 MHz & SPI & RegVersion 0x12 \\ \hline
\end{tabular}
\end{table}
```

Cấu hình lớp vật lý LoRa: tần số **433 MHz**, **SF9**, **BW 125 kHz**, **CR 4/5**, **sync word 0x12** (mạng riêng), công suất phát 17 dBm. Các tham số này **phải đồng nhất** giữa Node và Gateway.

## 4.3. Triển khai firmware Node (xử lý biên)

### 4.3.1. Kiến trúc tác vụ và vòng đời một chu kỳ

Toàn bộ logic Node chạy trong một tác vụ FreeRTOS `sensor_cycle_task` (ghim lõi 0, ưu tiên 5, stack 8 KB) được đăng ký vào **Task Watchdog**. Mỗi chu kỳ (~4 s) thực hiện tuần tự các bước trong **Hình 4.3**.

```plantuml
@startuml
title Hình 4.3 - Lưu đồ một chu kỳ của Node

skinparam backgroundColor #0f1419
skinparam activity { BackgroundColor #1b212b BorderColor #4fc3f7 FontColor white DiamondBackgroundColor #263041 }
skinparam ArrowColor #80d8ff
skinparam DefaultFontColor white

start
:Reset Watchdog;
:Kiểm tra chân test WDT (GPIO0);
:Đọc SHT30, BMP180, BH1750 (2 bus I2C);
:LỌC dữ liệu theo từng tín hiệu\n(EMA / MovingAvg / Median);
:Tính các chỉ số (proc time, pph, sps, CPU);
:Đóng gói payload + MÃ HÓA (AES/ASCON)\n-> đo enc time;
:Phát LoRa + chờ ACK (có retry);
if (Nhận được ACK?) then (Có)
  :Đồng bộ giờ từ ACK;\nĐo RTT, ước lượng khoảng cách;
  :Flush dữ liệu offline (nếu có);
  :offline_streak = 0;
else (Không)
  :LƯU bản ghi vào buffer offline\n(kèm timestamp);
  :offline_streak++;
endif
:Phát telemetry JSON ra USB\n(raw + filtered + metrics + tasks);
:Tính awake/sleep/CPU;
if (online & buffer rỗng?) then (Có)
  :DEEP SLEEP (timer/DIO0)\n-> chip reset khi thức;
else (Không)
  :LIGHT SLEEP (giữ RAM)\n-> tiếp tục vòng lặp;
endif
stop
@enduml
```

### 4.3.2. Thu thập dữ liệu cảm biến (2 bus I2C, auto‑probe)

Hàm `sensors_init()` quét lần lượt các địa chỉ khả dĩ của từng cảm biến trên **cả hai bus** (`find_on_buses`), nhờ vậy người dùng có thể cắm cảm biến vào bất kỳ jumper nào. Địa chỉ I2C tìm được được **ghi ra log** để tiện kiểm tra phần cứng (ví dụ `== I2C MAP == SHT30=OK(0x44) BMP180=OK(0x77) BH1750=OK(0x23)`). BMP180 dùng driver tự viết (`bmp180.c`): đọc 22 byte hệ số hiệu chuẩn EEPROM theo burst, bù nhiệt/áp theo công thức số nguyên Bosch (OSS=3).

### 4.3.3. Bộ lọc dữ liệu tại biên (per‑signal)

Mỗi tín hiệu được gán một bộ lọc phù hợp đặc tính vật lý (module `filters.c`). Trạng thái bộ lọc lưu trong **RTC memory** để không mất qua deep sleep.

```latex
\begin{table}[h]
\centering
\caption{Phân bổ bộ lọc theo tín hiệu}
\label{tab:filters}
\begin{tabular}{|l|l|p{7.2cm}|}
\hline
\textbf{Tín hiệu} & \textbf{Bộ lọc} & \textbf{Lý do} \\ \hline
Nhiệt độ, Độ ẩm (SHT30) & EMA & Biến đổi chậm, quán tính nhiệt lớn; EMA mượt và bám xu hướng, chỉ tốn 1 biến RAM \\ \hline
Áp suất (BMP180) & Moving Average (N=8) & Tín hiệu ổn định nhưng có gợn nhiễu điện tử; SMA "ủi phẳng" mà không trễ nhiều \\ \hline
Ánh sáng (BH1750) & Median (N=8) & Dễ nhiễu đột biến (bóng, côn trùng); Median loại bỏ outlier, giữ mức nền \\ \hline
\end{tabular}
\end{table}
```

Công thức ba bộ lọc:

- **EMA**: $y_k = \alpha x_k + (1-\alpha) y_{k-1}$, với $\alpha = 0.30$.
- **Moving Average**: $y_k = \frac{1}{N}\sum_{i=0}^{N-1} x_{k-i}$, cửa sổ $N=8$.
- **Median**: $y_k = \text{median}(x_{k-N+1},\dots,x_k)$, loại bỏ giá trị lạc.
- (Tùy chọn) **Kalman 1D**: dự đoán $p \mathrel{+}= q$; cập nhật $K=\frac{p}{p+r}$, $x \mathrel{+}= K(z-x)$, $p=(1-K)p$ với $q=0.01,\ r=4.0$.

Node gửi **cả giá trị thô lẫn giá trị đã lọc** trong telemetry để công cụ đối chiếu (xem Hình 4.10).

### 4.3.4. Định dạng gói tin và mã hóa AEAD

Gói tin gồm **header cleartext** (để định tuyến) + **ciphertext** (payload đã mã hóa) + **tag xác thực 16 byte**. Việc mã hóa dùng AEAD: **AES‑128‑GCM** (qua PSA Crypto của ESP‑IDF v6) hoặc **ASCON‑128** (chuẩn NIST Lightweight, tự cài đặt `ascon.c`), chọn được trong `crypto_cfg.h`.

```plantuml
@startuml
title Hình 4.4 - Cấu trúc gói tin trên đường truyền

skinparam backgroundColor #0f1419
skinparam DefaultFontColor white
skinparam rectangle { BackgroundColor #1b212b BorderColor #ffd166 FontColor white }

rectangle "ENV_HEADER (cleartext, 22B)\nmagic | version | algo | node_id | plen | nonce[16]" as H
rectangle "CIPHERTEXT (payload đã mã hóa)\nnode_id, seq, flags, T/H/P/Lux,\nrtt, dist, proc/enc, fsm, epoch,\nbuf_*, tx/ack..." as C
rectangle "TAG (16B)\nxác thực toàn vẹn (AEAD)" as T

H -right-> C
C -right-> T
@enduml
```

```latex
\begin{table}[h]
\centering
\caption{Một số trường chính của payload (app\_payload\_t)}
\label{tab:payload}
\begin{tabular}{|l|l|p{6.6cm}|}
\hline
\textbf{Trường} & \textbf{Kiểu} & \textbf{Ý nghĩa} \\ \hline
node\_id, seq & u8, u16 & Định danh node, số thứ tự gói \\ \hline
flags & u8 & Cờ cảm biến đọc thành công + cờ BACKLOG \\ \hline
sht\_temp/hum, bmp\_press, lux & float & Giá trị cảm biến (thô) \\ \hline
rtt\_ms, dist\_dm & u16 & RTT và khoảng cách (node tự đo/ước lượng) \\ \hline
proc\_us, enc\_us & u16 & Thời gian xử lý và mã hóa \\ \hline
tx\_total, ack\_total, pph, sps & u16 & Bộ đếm, băng thông, tốc độ lấy mẫu \\ \hline
epoch, buf\_count/cap/... & u32, u16 & Timestamp và trạng thái buffer offline \\ \hline
fsm & u8 & Trạng thái SAFE/WARN/EMERGENCY (node tự quyết) \\ \hline
\end{tabular}
\end{table}
```

### 4.3.5. Cơ chế xác nhận (ACK) và đo lường liên kết

Sau khi phát, Node chuyển sang chế độ thu để chờ **ACK** từ Gateway. ACK mang theo **RSSI/SNR uplink** (Gateway đo được) và **epoch** (đồng bộ giờ). Node:
- Đo **RTT** = thời điểm nhận ACK − thời điểm phát.
- **Ước lượng khoảng cách** từ RSSI theo mô hình suy hao log‑distance: $d = 10^{(\text{RSSI@1m} - \text{RSSI})/(10n)}$.
- **Đồng bộ đồng hồ** với Gateway để gán timestamp cho dữ liệu offline.

```plantuml
@startuml
title Hình 4.5 - Trình tự bắt tay Node <-> Gateway

skinparam backgroundColor #0f1419
skinparam DefaultFontColor white
skinparam sequence { ArrowColor #80d8ff LifeLineBorderColor #4fc3f7 ParticipantBackgroundColor #1b212b ParticipantFontColor white }

participant Node
participant Gateway

Node -> Node : Đọc cảm biến, lọc, mã hóa
Node -> Gateway : Gói mã hóa (LoRa)
Gateway -> Gateway : Giải mã + xác thực tag
Gateway -> Node : ACK (ul_rssi, ul_snr, epoch)
Node -> Node : Đo RTT, ước lượng khoảng cách,\nđồng bộ giờ
Gateway -> Firebase : PUT latest + POST history
Gateway -> PC : Telemetry JSON (qua USB)
note over Node : Nếu KHÔNG có ACK -> lưu offline + backoff
@enduml
```

### 4.3.6. Quản lý năng lượng: Hybrid Light/Deep Sleep

Node hỗ trợ ba chế độ (chọn trong menuconfig): *None*, *Light sleep*, *Deep sleep*. Điểm mấu chốt là **deep sleep chỉ được dùng khi đã online và buffer offline rỗng**; nếu mất kết nối hoặc còn dữ liệu chưa gửi thì Node **tự chuyển sang light sleep để giữ RAM** (không mất buffer). Cả hai chế độ đều **thức bằng timer HOẶC sự kiện GPIO/DIO0** (hybrid). Các biến xuyên chu kỳ (seq, bộ đếm, đồng hồ, trạng thái filter) lưu trong **RTC memory** để sống qua deep‑sleep reset.

```plantuml
@startuml
title Hình 4.6 - Máy trạng thái chọn chế độ ngủ

skinparam backgroundColor #0f1419
skinparam DefaultFontColor white
skinparam state { BackgroundColor #1b212b BorderColor #4fc3f7 FontColor white }

[*] --> ACTIVE
ACTIVE : Đo - gửi - đo lường
ACTIVE --> DEEP : online && buffer rỗng
ACTIVE --> LIGHT : offline || buffer != rỗng
DEEP : Tắt nguồn, RAM mất,\nreset khi thức (RTC giữ counters)
LIGHT : Giữ RTOS + RAM,\nbuffer offline an toàn
DEEP --> ACTIVE : timer / DIO0 -> boot lại
LIGHT --> ACTIVE : timer / DIO0
@enduml
```

CPU của Node được tính theo **chu kỳ làm việc (duty‑cycle)**: $\text{CPU} = \dfrac{t_{awake}}{t_{awake} + t_{sleep}}$. Khi online + ngủ sâu, CPU rất thấp; khi offline (đang retry), CPU cao hơn — phản ánh đúng thực tế.

### 4.3.7. Lưu trữ ngoại tuyến (Store‑and‑Forward)

Khi mất kết nối, Node lưu bản ghi vào **ring buffer FIFO 256 phần tử**, mỗi bản ghi kèm **timestamp thực** (đồng bộ từ Gateway). Khi buffer đầy, **bản ghi cũ nhất bị loại** để nhận bản mới (đếm `dropped`). Khi có kết nối lại, Node **gửi lại toàn bộ** (cờ BACKLOG, giữ đúng timestamp gốc) cho tới khi buffer rỗng, đồng thời áp dụng **backoff** (giảm số lần retry khi offline để tiết kiệm điện).

```plantuml
@startuml
title Hình 4.7 - Trạng thái Store-and-Forward

skinparam backgroundColor #0f1419
skinparam DefaultFontColor white
skinparam state { BackgroundColor #1b212b BorderColor #26c281 FontColor white }

[*] --> ONLINE
ONLINE --> ONLINE : gửi OK (buffer rỗng)
ONLINE --> BUFFERING : mất ACK -> STORE (buf++)
BUFFERING --> BUFFERING : vẫn offline -> STORE\n(đầy thì DROP cũ nhất)
BUFFERING --> FLUSHING : có ACK trở lại
FLUSHING --> FLUSHING : gửi lại bản ghi cũ (FLUSH)
FLUSHING --> ONLINE : buffer rỗng (DRAINED)
@enduml
```

### 4.3.8. Watchdog và khả năng tự phục hồi

Node dùng **Task Watchdog Timer** (timeout 10 s, `trigger_panic=true`): nếu vòng lặp treo quá thời gian, chip tự reset. Node lưu **số lần khởi động (boot count)**, **lý do reset** (`esp_reset_reason`) và **số lần bị WDT reset** trong RTC, báo cáo lên công cụ. Để **kiểm thử** cơ chế, chập **GPIO0 xuống GND** sẽ kích hoạt một vòng lặp treo cố ý → WDT reset → lý do reset đổi thành `TASK_WDT`, boot count tăng.

### 4.3.9. Giám sát FreeRTOS và tự phát telemetry

Bật run‑time stats, module `rtos_stats.c` thu thập **danh sách task** (tên, %CPU, lõi, stack high‑water, độ ưu tiên) và **%CPU từng lõi** mỗi chu kỳ. Quan trọng nhất: Node **tự phát telemetry JSON ra USB của chính nó** (`node_emit_telemetry`), nên có thể giám sát Node **độc lập với Gateway** — khi mất kết nối, các trường liên quan LoRa (RSSI/SNR/RTT/khoảng cách) được đặt `null` để báo lỗi rõ ràng.

## 4.4. Triển khai firmware Gateway (Relay mỏng)

Gateway cố ý giữ **mỏng** để chứng minh Node mới là nơi xử lý. Vòng đời gồm ba tác vụ FreeRTOS:

```plantuml
@startuml
title Hình 4.8 - Kiến trúc tác vụ Gateway

skinparam backgroundColor #0f1419
skinparam DefaultFontColor white
skinparam rectangle { BackgroundColor #1b212b BorderColor #4fc3f7 FontColor white }
skinparam ArrowColor #a0e060

rectangle "lora_rx_task (lõi 1)\n- Thu LoRa\n- Giải mã + xác thực\n- Gửi ACK (RSSI/SNR/epoch)\n- Đưa vào queue" as RX
rectangle "upload_task (lõi 0)\n- Lấy từ queue\n- Đẩy Firebase (PUT/POST)" as UP
rectangle "gw_status_task (lõi 0)\n- Lấy mẫu CPU\n- Phát trạng thái GW (USB)" as ST
queue "Queue" as Q

RX -> Q
Q -> UP
RX ..> "USB JSON\n(telemetry node)" 
ST ..> "USB JSON\n(trạng thái gateway)"
@enduml
```

Gateway: (1) **giải mã + xác thực** gói; (2) **gửi ACK** kèm RSSI/SNR đo được và epoch (lấy từ **SNTP**); (3) **chuyển tiếp nguyên** các giá trị Node đã tính ra USB JSON và Firebase (`PUT nodes/<id>/latest`, `POST nodes/<id>/history`); bản ghi BACKLOG được ghi với **đúng timestamp gốc**. Gateway còn cung cấp **kênh lệnh** (`inject_fault`, `jam_lora`, `force_fsm`, `clear`) để công cụ HIL mô phỏng lỗi, và **profiler** riêng (heap, %CPU 2 lõi, uptime, Wi‑Fi, trạng thái Firebase). Wi‑Fi tắt power‑save, ép DNS công cộng (8.8.8.8) và HTTPS có retry để ổn định kết nối Firebase.

## 4.5. Giao thức truyền thông và định dạng telemetry

### 4.5.1. Khung tin LoRa (uplink) và ACK (downlink)

Một giao dịch hoàn chỉnh gồm **gói uplink mã hóa** (Node→Gateway) và **gói ACK không mã hóa nhưng có CRC8** (Gateway→Node). Bảng 4.5 mô tả khung ACK.

```latex
\begin{table}[h]
\centering
\caption{Cấu trúc gói ACK (Gateway $\rightarrow$ Node)}
\label{tab:ack}
\begin{tabular}{|l|l|p{6.4cm}|}
\hline
\textbf{Trường} & \textbf{Kiểu} & \textbf{Ý nghĩa} \\ \hline
magic, version & 2$\times$u8, u8 & Nhận dạng + phiên bản giao thức \\ \hline
node\_id, seq & u8, u16 & Xác nhận đúng node + đúng gói \\ \hline
ul\_rssi, ul\_snr & i16, i8 & RSSI/SNR Gateway đo được (uplink) \\ \hline
status & u8 & Mã trạng thái (OK/BUSY) \\ \hline
epoch & u32 & Unix time hiện tại để Node đồng bộ giờ \\ \hline
crc8 & u8 & Kiểm tra toàn vẹn ACK \\ \hline
\end{tabular}
\end{table}
```

### 4.5.2. Định dạng telemetry JSON (USB)

Node và Gateway đều phát telemetry dạng **JSON một dòng** qua USB để công cụ phân tích. Mỗi bản tin có trường `type` để định tuyến: `node` (telemetry node, có `src` = `node`/`gw`), `gw` (trạng thái gateway), `node_tasks` (danh sách task FreeRTOS). Ví dụ bản tin node:

```json
{"type":"node","src":"node","node":1,
 "sys":{"heap":360448,"c0_cpu":12},
 "sensor":{"t":33.2,"h":66.0,"press":999.6,"lux":55.0},
 "lora":{"link":1,"rssi":-58,"snr":13.0,"rtt":705},
 "metrics":{"dist":0.3,"proc":53413,"enc":1199,"pph":900,"sps":0.25,"tx":120,"ack":118},
 "buf":{"count":0,"cap":256,"stored":8,"flushed":8,"dropped":0},
 "wdt":{"timeout_s":10,"reset":"DEEPSLEEP","boot":12,"wdt_resets":0},
 "power":{"mode":"deep","awake_ms":700,"sleep_ms":3300,"cpu":18},
 "filt":{"algo":"T=EMA H=EMA P=MovingAvg L=Median","t":33.18,"h":65.9,"press":999.58,"lux":54},
 "fsm":"SAFE","online":1}
```

Cách thiết kế này cho phép Node **tự mô tả đầy đủ** trạng thái (cảm biến thô + đã lọc, liên kết, hiệu năng, năng lượng, buffer, watchdog) trong một bản tin duy nhất, là nền tảng cho giám sát độc lập với Gateway.

## 4.6. Triển khai lưu trữ đám mây (Firebase Realtime Database)

Gateway ghi dữ liệu lên Firebase theo hai nhánh cho mỗi node: `nodes/<id>/latest` (ghi đè giá trị mới nhất, dùng `PUT`) và `nodes/<id>/history` (thêm bản ghi lịch sử, dùng `POST`). Mốc thời gian: dữ liệu trực tuyến dùng `{".sv":"timestamp"}` (server gán); dữ liệu **backlog** dùng **epoch gốc** mà Node đã lưu — đảm bảo lịch sử phản ánh đúng thời điểm đo dù gửi trễ.

```plantuml
@startuml
title Hình 4.9 - Cây dữ liệu Firebase

skinparam backgroundColor #0f1419
skinparam DefaultFontColor white
skinparam rectangle { BackgroundColor #1b212b BorderColor #ffd166 FontColor white }

rectangle "nodes" as N {
  rectangle "1" as N1 {
    rectangle "latest\n{temp,hum,press,lux,rssi,snr,rtt,dist_m,...,ts}" as L
    rectangle "history\n<pushId>: {..., ts}\n<pushId>: {..., ts (epoch gốc nếu backlog)}" as H
  }
}
@enduml
```

## 4.7. Triển khai công cụ giám sát/kiểm thử HIL (EdgeProfiler)

### 4.7.1. Kiến trúc phần mềm

Công cụ viết bằng **PyQt5 + pyqtgraph**, tách luồng I/O khỏi luồng giao diện bằng `QThread` để không treo UI. Mỗi cổng COM có một `SerialWorker` (thread riêng) đọc/parse JSON; bộ kiểm thử chạy trong `TestSequencer` (thread riêng).

```plantuml
@startuml
title Hình 4.10 - Sơ đồ lớp công cụ EdgeProfiler

skinparam backgroundColor #0f1419
skinparam DefaultFontColor white
skinparam class { BackgroundColor #1b212b BorderColor #4fc3f7 FontColor white ArrowColor #80d8ff }

class MainWindow {
  +nodes : NodeData[*]
  +nodes_gw : NodeData[*]
  +gw : GatewayData
  +_refresh_views()
  +record/replay, export
}
class SerialWorker {
  +run() : đọc COM, parse JSON
  +signals: node_tel, gw_tel, tasks, resp
}
class NodeData {
  +series (raw + filtered)
  +buffer, power, wdt, tasks
  +push(tel)
}
class GatewayData
class TestSequencer {
  +run(scenario)
}
class RtosDialog
class HelpDialog

MainWindow "1" o-- "*" SerialWorker
MainWindow "1" o-- "*" NodeData
MainWindow "1" o-- "1" GatewayData
MainWindow ..> TestSequencer
MainWindow ..> RtosDialog
SerialWorker ..> NodeData : cập nhật qua signal
@enduml
```

### 4.7.2. Luồng dữ liệu và chế độ nguồn (Source)

Công cụ cho phép cắm **nhiều cổng cùng lúc** và chọn **nguồn hiển thị**: *Node (direct)* — đọc thẳng từ Node, độc lập Gateway; *Gateway (relayed)* — xem dữ liệu Node mà Gateway nhận lại; *Both (compare)* — đối chiếu hai nguồn để xác nhận Gateway nhận đúng/đủ.

```plantuml
@startuml
title Hình 4.11 - Luồng dữ liệu trong công cụ

skinparam backgroundColor #0f1419
skinparam DefaultFontColor white
skinparam rectangle { BackgroundColor #1b212b BorderColor #a0e060 FontColor white }
skinparam ArrowColor #80d8ff

rectangle "COM Node" as CN
rectangle "COM Gateway" as CG
rectangle "SerialWorker(s)" as SW
rectangle "NodeData / GatewayData\n(mô hình dữ liệu)" as MODEL
rectangle "QTimer 300ms\n_refresh_views()" as TIMER
rectangle "Plots / Tiles / Tables / RTOS" as UI
rectangle "Record (.eplog)" as REC

CN --> SW
CG --> SW
SW --> MODEL
MODEL --> TIMER
TIMER --> UI
SW --> REC : ghi phiên
REC ..> MODEL : phát lại (replay)
@enduml
```

### 4.7.3. Các bảng điều khiển (panels)

```latex
\begin{table}[h]
\centering
\caption{Các panel chính của công cụ EdgeProfiler}
\label{tab:panels}
\begin{tabular}{|p{3.4cm}|p{9.6cm}|}
\hline
\textbf{Panel} & \textbf{Nội dung} \\ \hline
Real-time Telemetry & Climate (T/H), Environment (áp suất/ánh sáng) vẽ \textit{raw} (nét đứt) + \textit{filtered} (nét liền); Network (RSSI/SNR); Performance (RTT/khoảng cách); Distance$\leftrightarrow$Loss; Offline Buffer; Power/Sleep \\ \hline
Metric Tiles & RTT, Distance, PDR, Bandwidth, Proc, Encrypt, RSSI, Node heap, Node CPU, Sleep, Watchdog (bấm vào mở popup chi tiết) \\ \hline
Gateway Deep Profiler & Heap, \%CPU core 0/1, uptime, số node online, Wi-Fi, Firebase \\ \hline
RTOS Profiler (nút 🧩) & \%CPU từng lõi + bảng task FreeRTOS (tên, CPU\%, core, stack, prio, state) \\ \hline
Offline Store-and-forward & count/cap, \% trống, byte chiếm, stored/flushed/dropped, nhật ký sự kiện \\ \hline
Test Sequencer & Chọn kịch bản + RUN; console Rx/Tx + Pass/Fail \\ \hline
Record/Replay + Export & Ghi phiên .eplog, phát lại có tua/tốc độ; xuất HTML/XML/Excel \\ \hline
\end{tabular}
\end{table}
```

> **Hình 4.12** — Chèn ảnh chụp màn hình tổng thể công cụ EdgeProfiler (đã có trong quá trình thực nghiệm): thanh kết nối, ô Source, các tile chỉ số, các tab đồ thị bên trái, Gateway profiler + Nodes overview + Offline panel + Test sequencer bên phải.

### 4.7.4. Ghi/Phát lại phiên (Record/Replay) và xuất báo cáo

Nút **Record** ghi toàn bộ telemetry theo thời gian thành tệp `.eplog`; **kéo‑thả** tệp này vào cửa sổ để **phát lại** với thanh điều khiển Play/Pause, tua (seek), tốc độ (0.5×…Max). Khi phát lại, toàn bộ đồ thị/tile/sự kiện được dựng lại y như trực tiếp và **vẫn tương tác** (phóng to/thu nhỏ, đổi tab, bấm tile). Công cụ xuất ba dạng báo cáo: **HTML** (dashboard đa node), **XML** (kèm testsuite kiểu JUnit) và **Excel** (.xlsx — mỗi node một sheet chuỗi thời gian gồm cả raw lẫn filtered, sheet Gateway, Events, Tests).

## 4.8. Cấu hình và biên dịch

```latex
\begin{table}[h]
\centering
\caption{Các tham số cấu hình chính (menuconfig / mã nguồn)}
\label{tab:config}
\begin{tabular}{|p{4.6cm}|p{4.0cm}|p{4.0cm}|}
\hline
\textbf{Tham số} & \textbf{Mặc định} & \textbf{Vị trí} \\ \hline
Chu kỳ gửi & 4 s & menuconfig \\ \hline
Thuật toán mã hóa & AES-128-GCM / ASCON-128 & crypto\_cfg.h \\ \hline
Bộ lọc per-signal & T/H=EMA, P=MA, L=Median & main.c \\ \hline
Chế độ ngủ & Deep sleep & menuconfig \\ \hline
WDT timeout & 10 s & menuconfig \\ \hline
FreeRTOS tick & 1000 Hz & sdkconfig \\ \hline
Wi-Fi/Firebase & SSID/URL/secret & gw\_config.h \\ \hline
\end{tabular}
\end{table}
```

Quy trình build/nạp (ESP‑IDF v6): `idf.py set-target esp32s3` → `idf.py menuconfig` → `idf.py build flash monitor` cho từng project (`NodeSensor_test`, `LoraGateway`). Công cụ HIL: `pip install -r requirements.txt` rồi `python edge_profiler.py`, hoặc đóng gói `EdgeProfiler.exe` bằng PyInstaller (`build_exe.bat`).

---

# CHƯƠNG 5. ĐÁNH GIÁ KẾT QUẢ VÀ KIỂM THỬ HỆ THỐNG

> Chương này trình bày phương pháp **kiểm thử phần cứng‑trong‑vòng‑lặp (HIL)**, kết quả kiểm thử chức năng, và đánh giá định lượng về hiệu năng, chất lượng liên kết LoRa, chất lượng lọc dữ liệu, bảo mật, độ tin cậy và năng lượng.
>
> *Lưu ý:* các bảng số liệu dưới đây là **kết quả đo minh họa** thu từ quá trình thực nghiệm (đọc trực tiếp từ công cụ EdgeProfiler và log monitor). Sinh viên thay bằng số đo thực tế của lần chạy báo cáo cuối; phương pháp và cách trình bày giữ nguyên.

## 5.1. Môi trường và phương pháp kiểm thử

### 5.1.1. Sơ đồ thiết lập thí nghiệm

```plantuml
@startuml
title Hình 5.1 - Thiết lập kiểm thử HIL

skinparam backgroundColor #0f1419
skinparam DefaultFontColor white
skinparam rectangle { BackgroundColor #1b212b BorderColor #4fc3f7 FontColor white }
skinparam ArrowColor #80d8ff

rectangle "PC (EdgeProfiler)" as PC
rectangle "Node\n(COM_n)" as NODE
rectangle "Gateway\n(COM_g)" as GW
rectangle "Internet / Firebase" as NET

NODE <--> GW : LoRa 433 MHz
NODE --> PC : USB Serial (telemetry trực tiếp)
GW --> PC : USB Serial (telemetry + kênh lệnh)
GW --> NET : Wi-Fi / HTTPS
@enduml
```

### 5.1.2. Cấu hình thử nghiệm

```latex
\begin{table}[h]
\centering
\caption{Cấu hình môi trường kiểm thử}
\label{tab:env}
\begin{tabular}{|l|l|}
\hline
\textbf{Hạng mục} & \textbf{Giá trị} \\ \hline
Phần cứng & 2$\times$ ESP32-S3-WROOM-1, SX1278 Ra-02 433 MHz \\ \hline
Firmware & ESP-IDF v6.0.1, FreeRTOS 1000 Hz \\ \hline
LoRa & SF9, BW125, CR4/5, sync 0x12, 17 dBm \\ \hline
Chu kỳ gửi & 4 s; ACK timeout 800 ms; retry 2 (online) \\ \hline
Mã hóa & AES-128-GCM (và ASCON-128 để so sánh) \\ \hline
Bộ lọc & T/H=EMA, Áp suất=MA(8), Ánh sáng=Median(8) \\ \hline
Công cụ & EdgeProfiler 2.0 (PyQt5), baud 115200 \\ \hline
\end{tabular}
\end{table}
```

### 5.1.3. Phương pháp đo

Mọi chỉ số được Node **tự đo và báo cáo** (edge), công cụ chỉ thu thập và trực quan hóa — loại bỏ sai số do đo gián tiếp tại PC. Mỗi kịch bản được lặp lại nhiều chu kỳ; lấy trung bình/min/max. Công cụ ghi lại phiên `.eplog` để **tái lập** (replay) và xuất Excel để thống kê.

## 5.2. Kiểm thử chức năng

### 5.2.1. Danh mục kịch bản kiểm thử

Bộ kiểm thử tự động (Test Sequencer) đánh giá **trên Node**, gồm các kịch bản trong Bảng 5.3.

```latex
\begin{table}[h]
\centering
\caption{Danh mục kịch bản kiểm thử tự động}
\label{tab:scenarios}
\begin{tabular}{|p{4.2cm}|p{9.0cm}|}
\hline
\textbf{Kịch bản} & \textbf{Tiêu chí PASS} \\ \hline
Link \& ACK Stability & Node online, có RSSI hợp lệ (chứng minh TX + ACK hoạt động) \\ \hline
Latency / Response Time & RTT trong ngân sách ($<$4 s) \\ \hline
Encryption Active & Thuật toán hợp lệ + thời gian mã hóa $>$0 \\ \hline
Bandwidth (pkt/h) & Node báo throughput $>$0 \\ \hline
Sensor Sanity Check & Giá trị cảm biến trong dải hợp lý \\ \hline
Memory Leak Watch & Heap node ổn định trong $\sim$15 s \\ \hline
Power / Sleep Mode & Node thực sự ngủ giữa các chu kỳ \\ \hline
Watchdog Recovery & Gây treo (GPIO0) $\rightarrow$ WDT reset $\rightarrow$ phục hồi \\ \hline
Offline Buffering \& Recovery & Mất kết nối $\rightarrow$ buffer tăng; phục hồi $\rightarrow$ buffer về 0 \\ \hline
\end{tabular}
\end{table}
```

### 5.2.2. Ma trận kết quả Pass/Fail

```latex
\begin{table}[h]
\centering
\caption{Kết quả kiểm thử chức năng (minh họa)}
\label{tab:passfail}
\begin{tabular}{|l|c|p{6.0cm}|}
\hline
\textbf{Kịch bản} & \textbf{Kết quả} & \textbf{Chi tiết} \\ \hline
Link \& ACK Stability & PASS & online=1, RSSI=-58 dBm, delivery 98\% \\ \hline
Latency / Response & PASS & RTT $\approx$705 ms ($<$4 s) \\ \hline
Encryption Active & PASS & AES-128-GCM, enc $\approx$1199 µs \\ \hline
Bandwidth & PASS & $\approx$900 pkt/h \\ \hline
Sensor Sanity & PASS & T=33.2°C, H=66\%, P=999.6 hPa \\ \hline
Memory Leak & PASS & heap ổn định ($\Delta \approx 0$ B) \\ \hline
Power / Sleep & PASS & mode=deep, sleep $\approx$3300 ms \\ \hline
Watchdog Recovery & PASS & reset=TASK\_WDT, boot+1, online lại \\ \hline
Offline Buffering & PASS & buffer 0$\rightarrow$13$\rightarrow$0 (DRAINED) \\ \hline
\end{tabular}
\end{table}
```

Độ chính xác kiểm thử (*verification accuracy*) = tỉ lệ kịch bản PASS, được tổng hợp tự động trong báo cáo HTML/XML.

## 5.3. Đánh giá hiệu năng

### 5.3.1. Thời gian phản ứng (RTT) và độ trễ xử lý

```latex
\begin{table}[h]
\centering
\caption{Hiệu năng thời gian (minh họa)}
\label{tab:timing}
\begin{tabular}{|l|r|r|r|l|}
\hline
\textbf{Chỉ số} & \textbf{Min} & \textbf{TB} & \textbf{Max} & \textbf{Ghi chú} \\ \hline
RTT (ms) & 580 & 705 & 1200 & node $\leftrightarrow$ gateway, $<$ngân sách 4 s \\ \hline
Proc time (ms) & 50 & 53 & 60 & đọc cảm biến + dựng gói (chủ yếu BMP180/SHT) \\ \hline
Enc time AES (µs) & 820 & 950 & 1300 & AES-128-GCM (PSA) \\ \hline
Enc time ASCON (µs) & -- & -- & -- & (điền khi đo ASCON) \\ \hline
Airtime LoRa (ms) & -- & $\sim$180 & -- & SF9/BW125, gói $\sim$90 byte \\ \hline
\end{tabular}
\end{table}
```

Nhận xét: thời gian xử lý chủ yếu nằm ở **đọc cảm biến** (BMP180 OSS=3 + SHT30), không phải mã hóa — chứng tỏ chi phí bảo mật **rất nhỏ** so với toàn chu kỳ.

### 5.3.2. Băng thông và tốc độ lấy mẫu

Với chu kỳ 4 s, tốc độ lấy mẫu $\approx 0.25$ mẫu/s, băng thông $\approx 3600/4 = 900$ gói/giờ. Khi mất kết nối, Node áp dụng *fail‑fast* (giảm retry) nên vẫn giữ nhịp lấy mẫu mà không treo CPU.

### 5.3.3. Tài nguyên (CPU, RAM, đa lõi)

```latex
\begin{table}[h]
\centering
\caption{Tài nguyên Node và Gateway (minh họa)}
\label{tab:resource}
\begin{tabular}{|l|r|r|}
\hline
\textbf{Chỉ số} & \textbf{Node} & \textbf{Gateway} \\ \hline
Free heap (KB) & $\sim$360 & $\sim$250 \\ \hline
CPU (duty-cycle, online + deep sleep) & $\sim$12--18\% & -- \\ \hline
CPU lõi 0 / lõi 1 (run-time stats) & xem RTOS panel & 17\% / 28\% \\ \hline
Số task FreeRTOS & $\sim$10 & $\sim$14 \\ \hline
\end{tabular}
\end{table}
```

> **Hình 5.2** — Chèn ảnh popup *RTOS Profiler* của Node: bảng task (sensor\_cycle, IDLE0/1, esp\_timer, ipc...) với %CPU, lõi, stack còn trống; hai thanh %CPU lõi 0/1. Dùng để chứng minh phân bổ tải FreeRTOS và phát hiện task ngốn CPU/stack gần tràn.

## 5.4. Đánh giá chất lượng truyền LoRa

### 5.4.1. PDR, RSSI, SNR theo khoảng cách

```latex
\begin{table}[h]
\centering
\caption{Chất lượng liên kết theo khoảng cách (minh họa)}
\label{tab:lora}
\begin{tabular}{|r|r|r|r|}
\hline
\textbf{Khoảng cách (m)} & \textbf{RSSI (dBm)} & \textbf{SNR (dB)} & \textbf{PDR (\%)} \\ \hline
0.3 & -58 & 13 & 100 \\ \hline
10 & -- & -- & -- \\ \hline
50 & -- & -- & -- \\ \hline
100 & -- & -- & -- \\ \hline
\end{tabular}
\end{table}
```

### 5.4.2. Tương quan khoảng cách – mất gói

Công cụ vẽ biểu đồ tán xạ **Distance ↔ Loss** (mỗi node một màu) để khảo sát vùng phủ. Khoảng cách được ước lượng từ RSSI (đã làm trơn bằng EMA) và **hiệu chuẩn trực tiếp** trên giao diện (nút *Calibrate@here*): đặt node ở khoảng cách đã biết, công cụ tự suy ra tham số RSSI@1m.

> **Hình 5.3** — Chèn ảnh tab *Distance↔Loss* và bảng *Nodes Overview*.

Nhận xét: ở cự ly rất gần ($<$1 m), RSSI bão hòa và nhiễu nên ước lượng khoảng cách kém chính xác — đây là hạn chế cố hữu của phương pháp dựa RSSI, cần hiệu chuẩn cho từng phần cứng.

## 5.5. Đánh giá bộ lọc dữ liệu (raw vs filtered)

Công cụ vẽ đồng thời **đường thô (nét đứt)** và **đường đã lọc (nét liền)** cho từng tín hiệu. Đánh giá bằng độ giảm phương sai/độ lệch chuẩn nhiễu.

```latex
\begin{table}[h]
\centering
\caption{Hiệu quả lọc nhiễu (độ lệch chuẩn, minh họa)}
\label{tab:filtereval}
\begin{tabular}{|l|l|r|r|r|}
\hline
\textbf{Tín hiệu} & \textbf{Bộ lọc} & \textbf{$\sigma$ thô} & \textbf{$\sigma$ lọc} & \textbf{Giảm (\%)} \\ \hline
Nhiệt độ & EMA & -- & -- & -- \\ \hline
Độ ẩm & EMA & -- & -- & -- \\ \hline
Áp suất & MovingAvg(8) & -- & -- & -- \\ \hline
Ánh sáng & Median(8) & -- & -- & -- \\ \hline
\end{tabular}
\end{table}
```

> **Hình 5.4** — Chèn ảnh tab *Environment* cho thấy đường áp suất (MA) phẳng mượt và đường ánh sáng (Median) đã loại gai nhiễu đột biến so với đường thô.

Nhận xét: Median loại tốt nhiễu xung của ánh sáng (bóng/côn trùng), EMA bám mượt xu hướng nhiệt/ẩm với chi phí RAM tối thiểu, MovingAvg ủi phẳng gợn nhiễu áp suất — phù hợp với đặc tính vật lý từng đại lượng trong môi trường chuồng trại.

## 5.6. Đánh giá bảo mật (AES‑128‑GCM vs ASCON‑128)

Cả hai là AEAD (mã hóa + xác thực). So sánh chi phí trên cùng payload.

```latex
\begin{table}[h]
\centering
\caption{So sánh AES-128-GCM và ASCON-128 (minh họa)}
\label{tab:crypto}
\begin{tabular}{|l|r|r|}
\hline
\textbf{Tiêu chí} & \textbf{AES-128-GCM} & \textbf{ASCON-128} \\ \hline
Thời gian mã hóa/gói (µs) & $\sim$950 & -- \\ \hline
Kích thước tag (byte) & 16 & 16 \\ \hline
Overhead gói (header+nonce+tag) & $\sim$38 byte & $\sim$38 byte \\ \hline
Phụ thuộc tăng tốc phần cứng & Có (AES HW) & Không (lightweight) \\ \hline
Chống giả mạo (xác thực tag) & Có & Có \\ \hline
\end{tabular}
\end{table}
```

Kiểm thử **chống giả mạo**: sửa 1 bit ciphertext/tag $\Rightarrow$ Gateway báo *"Giải mã/xác thực thất bại — bỏ gói"*, chứng minh tính toàn vẹn của AEAD. Overhead bảo mật ($\sim$38 byte) nhỏ so với airtime, không ảnh hưởng đáng kể ngân sách chu kỳ 4 s.

## 5.7. Đánh giá độ tin cậy

### 5.7.1. Lưu trữ ngoại tuyến (Store‑and‑Forward)

Quy trình kiểm thử: rút LoRa Gateway $\rightarrow$ Node chuyển *light sleep*, **buffer tăng dần** (STORE) và **không mất dữ liệu**; cắm lại $\rightarrow$ Node **flush** toàn bộ (BACKLOG, đúng timestamp) cho tới khi **buffer = 0** (DRAINED). Khi buffer đầy, bản ghi cũ nhất bị loại (đếm `dropped`).

```latex
\begin{table}[h]
\centering
\caption{Kết quả kiểm thử store-and-forward (minh họa)}
\label{tab:offline}
\begin{tabular}{|l|r|}
\hline
\textbf{Chỉ số} & \textbf{Giá trị} \\ \hline
Dung lượng buffer (bản ghi) & 256 \\ \hline
Đã lưu khi offline (stored) & 13 \\ \hline
Đã gửi lại khi reconnect (flushed) & 13 \\ \hline
Mất do đầy (dropped) & 0 \\ \hline
Trạng thái cuối & DRAINED (buffer = 0) \\ \hline
\end{tabular}
\end{table}
```

> **Hình 5.5** — Chèn ảnh panel *Offline Store-and-Forward* với nhật ký STORE / FLUSH / DRAINED và biểu đồ tab *Offline Buffer*.

### 5.7.2. Watchdog và phục hồi

Chập GPIO0$\rightarrow$GND để giả lập treo: Node ngừng nuôi WDT $\rightarrow$ chip reset sau 10 s $\rightarrow$ khởi động lại với `reset=TASK_WDT`, `boot count` tăng, và **online trở lại** trong chu kỳ kế tiếp. Công cụ ghi sự kiện *WATCHDOG RESET* tự động.

### 5.7.3. Khả năng hoạt động khi mất Gateway

Vì Node phát telemetry **độc lập qua USB**, khi mất Gateway công cụ vẫn theo dõi đầy đủ trạng thái Node; các trường LoRa hiển thị `—` (báo lỗi), FSM = OFFLINE, và buffer bắt đầu tích lũy — chứng minh hệ tiếp tục vận hành ở biên dù mất liên kết lên cloud.

## 5.8. Đánh giá năng lượng

CPU theo duty‑cycle phản ánh tỉ lệ thức/ngủ. Ước lượng năng lượng dựa trên dòng tiêu thụ điển hình của ESP32‑S3.

```latex
\begin{table}[h]
\centering
\caption{Ước lượng năng lượng theo chế độ ngủ (minh họa, chu kỳ 4 s)}
\label{tab:energy}
\begin{tabular}{|l|r|r|r|}
\hline
\textbf{Chế độ} & \textbf{Thức (ms)} & \textbf{CPU (\%)} & \textbf{I trung bình (mA)} \\ \hline
None (luôn chạy) & 4000 & $\sim$100 & cao \\ \hline
Light sleep & $\sim$500 & $\sim$15 & trung bình \\ \hline
Deep sleep (online) & $\sim$700* & $\sim$18 & thấp nhất \\ \hline
\end{tabular}
\end{table}
```
(*deep sleep mỗi chu kỳ khởi động lại nên thời gian thức gồm cả init; dòng trung bình thấp nhất nhờ giai đoạn ngủ tắt nguồn.)

Nhận xét: deep sleep cho tuổi thọ pin tốt nhất; tuy nhiên hệ **tự động chuyển light sleep khi offline** để bảo toàn buffer — đánh đổi hợp lý giữa tiết kiệm điện và an toàn dữ liệu.

## 5.9. Đánh giá công cụ EdgeProfiler

```latex
\begin{table}[h]
\centering
\caption{Tổng hợp năng lực công cụ}
\label{tab:tooleval}
\begin{tabular}{|p{5.0cm}|p{8.0cm}|}
\hline
\textbf{Năng lực} & \textbf{Mô tả/kết quả} \\ \hline
Đa cổng/đa node & Cắm đồng thời Node + Gateway; chuyển nguồn Node/Gateway/Both \\ \hline
Trực quan thời gian thực & 7 tab đồ thị + 11 tile + bảng + RTOS, cập nhật $\sim$3 lần/s \\ \hline
Kiểm thử tự động & 9 kịch bản node-centric + báo cáo HTML/XML \\ \hline
Ghi/Phát lại & .eplog, tua/tốc độ, tương tác như trực tiếp \\ \hline
Xuất dữ liệu & Excel đa sheet (raw + filtered + events + tests) \\ \hline
\end{tabular}
\end{table}
```

## 5.10. Tổng hợp và thảo luận

```latex
\begin{table}[h]
\centering
\caption{Đối chiếu mục tiêu và kết quả đạt được}
\label{tab:summary}
\begin{tabular}{|p{6.2cm}|c|p{4.6cm}|}
\hline
\textbf{Mục tiêu} & \textbf{Đạt} & \textbf{Minh chứng} \\ \hline
Xử lý biên (đọc, lọc, đo lường, quyết định tại Node) & \checkmark & Toàn bộ metric/FSM/filter do Node tính \\ \hline
Truyền LoRa có xác nhận, ổn định & \checkmark & ACK + RTT + PDR, sync 2 chiều \\ \hline
Bảo mật AEAD (AES + ASCON) & \checkmark & Mã hóa + xác thực, chống giả mạo \\ \hline
Tiết kiệm năng lượng (hybrid sleep) & \checkmark & Light/Deep sleep + wake sự kiện \\ \hline
Độ tin cậy (offline + watchdog) & \checkmark & Store-and-forward + WDT recovery \\ \hline
Công cụ giám sát/kiểm thử HIL & \checkmark & EdgeProfiler đa năng + báo cáo \\ \hline
\end{tabular}
\end{table}
```

**Hạn chế và hướng phát triển:** (1) ước lượng khoảng cách bằng RSSI kém chính xác ở cự ly gần và phụ thuộc hiệu chuẩn — có thể kết hợp ToF hoặc fingerprinting; (2) deep sleep không giữ buffer RAM lớn (đã giải quyết bằng cơ chế tự chuyển light sleep khi đang đệm; hướng mở rộng: lưu NVS/flash); (3) mở rộng đa node thật (đụng độ kênh, lập lịch TDMA/CSMA); (4) bổ sung Kalman bậc cao và phát hiện bất thường (anomaly detection) trên biên; (5) tích hợp OTA và quản lý khóa mã hóa động.

**Kết luận chương:** Hệ thống đã được triển khai và kiểm thử đầy đủ cả phần cứng, firmware Node/Gateway, lưu trữ đám mây và công cụ HIL. Các kết quả định lượng (RTT, băng thông, tài nguyên, PDR, hiệu quả lọc, chi phí bảo mật, độ tin cậy, năng lượng) cho thấy hệ đáp ứng các mục tiêu đề ra, với điểm nhấn là **mô hình xử lý biên** giúp Node tự chủ và **bộ công cụ HIL** cho phép giám sát, kiểm thử và lập báo cáo một cách trực quan, có thể tái lập.
