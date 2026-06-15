# CHƯƠNG 4. TRIỂN KHAI ĐỀ TÀI

> *Tài liệu chi tiết — Phần 1.* Hệ thống "Mạng cảm biến không dây tiết kiệm năng lượng dựa trên LoRa, xử lý tại biên (Edge Computing), có bảo mật và công cụ kiểm thử Hardware‑In‑the‑Loop (HIL)". Ba thành phần: **Node cảm biến** (ESP32‑S3 + SHT30 + BMP180 + BH1750 + LoRa SX1278), **Gateway** (ESP32‑S3 + LoRa + Wi‑Fi + Firebase) và **Công cụ EdgeProfiler** (PyQt5 + pyqtgraph).

## 4.1. Tổng quan kiến trúc hệ thống

### 4.1.1. Bối cảnh bài toán và triết lý thiết kế "edge‑first"

Đề tài đặt ra mục tiêu xây dựng một hệ thống giám sát môi trường (điển hình là môi trường chuồng trại chăn nuôi) sử dụng mạng cảm biến không dây tầm xa LoRa. Đặc thù của bối cảnh ứng dụng quyết định trực tiếp đến các lựa chọn kiến trúc. Thứ nhất, các điểm đo thường nằm rải rác, cách trạm trung tâm hàng chục đến hàng trăm mét, nơi không có sẵn Wi‑Fi hay nguồn điện lưới ổn định; vì vậy thiết bị đầu cuối (Node) phải hoạt động bằng pin và truyền vô tuyến tầm xa, công suất thấp. Thứ hai, dữ liệu môi trường (nhiệt độ, độ ẩm, áp suất, ánh sáng) thay đổi tương đối chậm nhưng lại chứa nhiều thành phần nhiễu — nhiễu điện tử của cảm biến, nhiễu đột biến do bóng che, côn trùng, gió lùa — nên cần được xử lý/lọc trước khi sử dụng. Thứ ba, do truyền qua môi trường vô tuyến mở, dữ liệu cần được bảo mật để chống nghe lén và giả mạo. Cuối cùng, vì là hệ vận hành thực địa, hệ thống phải có khả năng tự phục hồi khi treo, chịu được mất kết nối tạm thời mà không mất dữ liệu, và phải dễ kiểm thử, giám sát.

Từ các yêu cầu trên, triết lý thiết kế xuyên suốt của đề tài là **"edge‑first"** — đẩy tối đa phần xử lý về phía thiết bị biên (Node), thay vì gửi dữ liệu thô lên máy chủ rồi mới xử lý tập trung. Cách tiếp cận truyền thống "thu thập thô — gửi lên cloud — xử lý ở server" có ba nhược điểm trong bối cảnh này: (1) tiêu tốn băng thông và năng lượng vô tuyến để truyền dữ liệu chưa lọc; (2) hệ thống phụ thuộc hoàn toàn vào liên kết và máy chủ — mất mạng là mất dữ liệu, không còn khả năng ra quyết định tại chỗ; (3) độ trễ ra quyết định cao. Ngược lại, mô hình edge‑first đặt toàn bộ "trí tuệ" của hệ thống vào Node: Node tự đọc cảm biến, **tự lọc số liệu**, **tự mã hóa**, **tự đo lường chất lượng liên kết** (RSSI, SNR, RTT, ước lượng khoảng cách), **tự tính các chỉ số vận hành** (thông lượng, tỉ lệ giao gói, tải CPU), **tự quyết định trạng thái cảnh báo (FSM)**, **tự quản lý năng lượng** (ngủ sâu/ngủ nhẹ) và **tự lưu đệm dữ liệu khi mất kết nối**. Gateway trong mô hình này chỉ đóng vai trò *relay mỏng* — một cầu nối trung thực để chứng minh đường truyền LoRa hoạt động đúng và để đẩy dữ liệu lên đám mây, chứ không tham gia xử lý.

Hệ quả thực tế của triết lý edge‑first thể hiện rõ ở khả năng **giám sát Node độc lập với Gateway**. Vì Node tự mô tả đầy đủ trạng thái của chính nó (sẽ trình bày chi tiết ở mục 4.3.9), người vận hành chỉ cần cắm Node vào máy tính là theo dõi được toàn bộ hoạt động, bất kể Gateway đang ở đâu hay còn sống hay không. Đây là điểm khác biệt cốt lõi so với hệ tập trung: trong hệ tập trung, mất Gateway/server đồng nghĩa với "mù" toàn bộ; trong hệ edge‑first, Node vẫn tiếp tục đo, lọc, quyết định và lưu trữ tại chỗ, đồng thời vẫn báo cáo được.

Triết lý này cũng định hình cách đánh giá hệ thống ở Chương 5: mọi chỉ số hiệu năng (thời gian xử lý, mã hóa, RTT, tải CPU…) đều do **chính Node đo và báo cáo**, công cụ trên PC chỉ thu thập và trực quan hóa. Cách đo tại nguồn này loại bỏ sai số do đo gián tiếp (ví dụ đo độ trễ từ phía PC sẽ lẫn cả độ trễ USB, độ trễ hệ điều hành), cho số liệu phản ánh trung thực hành vi của firmware. Nói cách khác, kiến trúc edge‑first không chỉ là một lựa chọn kỹ thuật mà còn là một *phương pháp luận* xuyên suốt từ thiết kế, triển khai cho đến kiểm thử và đánh giá.

Bảng 4.1 đối chiếu mô hình tập trung truyền thống với mô hình edge‑first được áp dụng, làm rõ vì sao đề tài chọn hướng thứ hai.

```latex
\begin{table}[h]
\centering
\caption{So sánh mô hình tập trung và mô hình edge-first}
\label{tab:edge_vs_central}
\begin{tabular}{|p{3.6cm}|p{4.6cm}|p{4.6cm}|}
\hline
\textbf{Tiêu chí} & \textbf{Tập trung (server-side)} & \textbf{Edge-first (đề tài)} \\ \hline
Nơi xử lý & Máy chủ/cloud & Node (thiết bị biên) \\ \hline
Băng thông vô tuyến & Cao (gửi dữ liệu thô) & Thấp (gửi dữ liệu đã xử lý/đóng gói) \\ \hline
Khi mất kết nối & Mất dữ liệu, mất giám sát & Vẫn đo/lọc/quyết định + lưu đệm offline \\ \hline
Độ trễ ra quyết định & Cao & Thấp (quyết định tại chỗ) \\ \hline
Năng lượng & Tốn cho truyền dữ liệu thô & Tối ưu nhờ xử lý tại chỗ + ngủ sâu \\ \hline
Giám sát/kiểm thử & Phụ thuộc cloud & Cắm Node là theo dõi được \\ \hline
\end{tabular}
\end{table}
```

> **Hình 4.1** — *(Chèn ảnh)* Ảnh tổng quan vật lý hệ thống: Node gắn cảm biến + ăng‑ten LoRa đặt tại điểm đo, Gateway đặt gần PC, máy tính chạy công cụ EdgeProfiler. Chú thích rõ ba thành phần và hai loại liên kết (LoRa vô tuyến, USB serial).

### 4.1.2. Mô hình ba tầng và phân chia trách nhiệm

Trên nền triết lý edge‑first, hệ thống được tổ chức thành **ba tầng** rõ ràng về trách nhiệm: tầng biên (Edge), tầng trung gian (Relay/Gateway) và tầng ứng dụng (Cloud + Công cụ giám sát). Việc phân tầng không chỉ để dễ trình bày mà còn phản ánh đúng *ranh giới tin cậy* và *ranh giới tài nguyên* của hệ thống. Mỗi tầng có một tập trách nhiệm tối thiểu, không lấn sang tầng khác; nhờ đó hệ thống dễ mở rộng (thêm Node), dễ thay thế (đổi backend cloud) và dễ kiểm thử từng phần.

**Tầng biên (Node).** Đây là nơi tập trung gần như toàn bộ logic nghiệp vụ. Node đảm nhận: thu thập dữ liệu từ ba cảm biến qua hai bus I2C (tự dò địa chỉ để linh hoạt phần cứng); tiền xử lý và **lọc số liệu theo từng tín hiệu** bằng các bộ lọc phù hợp đặc tính vật lý; **đóng gói và mã hóa** payload bằng thuật toán AEAD (AES‑128‑GCM hoặc ASCON‑128) để vừa bảo mật vừa bảo toàn; phát gói qua LoRa và **chờ xác nhận (ACK)**; từ ACK, Node **đo độ trễ khứ hồi (RTT)**, **ước lượng khoảng cách** tới Gateway và **đồng bộ đồng hồ thời gian thực**; tính toán hàng loạt chỉ số vận hành (số gói gửi/thành công, PDR, thông lượng gói/giờ, tốc độ lấy mẫu, tải CPU theo duty‑cycle); **quyết định trạng thái cảnh báo** (SAFE/WARN/EMERGENCY) ngay tại chỗ; **quản lý năng lượng** bằng cơ chế hybrid light/deep sleep; **lưu đệm dữ liệu ngoại tuyến** khi mất kết nối và gửi lại khi phục hồi; **tự bảo vệ** bằng watchdog; và cuối cùng **tự phát telemetry** mô tả đầy đủ trạng thái của chính nó. Node được cấp tài nguyên hạn chế (vi điều khiển, pin) nên mọi thiết kế ở tầng này đều phải cân nhắc về RAM, thời gian thực thi và năng lượng — ví dụ trạng thái bộ lọc và các bộ đếm được lưu trong RTC memory để sống qua chu kỳ ngủ sâu.

**Tầng trung gian (Gateway).** Gateway được thiết kế *mỏng một cách có chủ đích*. Trách nhiệm của nó gói gọn trong ba việc: (1) thu gói LoRa, **giải mã và xác thực** (nếu sai tag thì loại bỏ); (2) **gửi ACK** ngay lập tức, kèm RSSI/SNR mà Gateway đo được (uplink) và mốc thời gian Unix (lấy từ đồng bộ SNTP) để Node hiệu chỉnh đồng hồ; (3) **chuyển tiếp nguyên vẹn** các giá trị mà Node đã tính ra hai hướng — lên Firebase qua Wi‑Fi/HTTPS và ra máy tính qua USB serial. Việc giữ Gateway mỏng có hai mục đích: thứ nhất, chứng minh rằng "trí tuệ" thực sự nằm ở Node (Gateway không tính lại bất cứ chỉ số nào); thứ hai, làm cho Gateway đóng vai trò một *nhân chứng độc lập* — bằng cách so sánh dữ liệu Node tự báo (qua USB của Node) với dữ liệu Gateway nhận lại được, ta xác nhận đường truyền LoRa và quá trình mã hóa/giải mã hoạt động chính xác. Gateway cũng cung cấp một kênh lệnh phục vụ kiểm thử (mô phỏng lỗi) và một bộ profiler cho chính nó (heap, CPU hai lõi, Wi‑Fi, trạng thái Firebase).

**Tầng ứng dụng (Cloud + Công cụ).** Tầng này gồm cơ sở dữ liệu thời gian thực Firebase (lưu giá trị mới nhất và lịch sử theo từng node) và công cụ EdgeProfiler trên PC (giám sát đa cổng/đa node, kiểm thử tự động HIL, ghi/phát lại phiên, xuất báo cáo). Đáng chú ý, tầng ứng dụng *không bắt buộc* cho hoạt động cốt lõi của hệ: Node vẫn đo, lọc, quyết định và lưu đệm dù tầng này vắng mặt; tầng ứng dụng chỉ làm cho dữ liệu *hữu dụng hơn* (lưu trữ lâu dài, trực quan hóa, kiểm thử).

```plantuml
@startuml
title Hình 4.2 - Mô hình ba tầng và phân chia trách nhiệm
skinparam backgroundColor #0f1419
skinparam DefaultFontColor white
skinparam rectangle { BackgroundColor #1b212b BorderColor #4fc3f7 FontColor white }
skinparam ArrowColor #80d8ff

package "TẦNG BIÊN (EDGE)" {
  rectangle "NODE\n- Thu thập + auto-probe I2C\n- Lọc per-signal (EMA/MA/Median)\n- Mã hóa AEAD (AES/ASCON)\n- ACK: RTT, khoảng cách, sync giờ\n- Chỉ số vận hành + FSM\n- Hybrid light/deep sleep\n- Store-and-forward + Watchdog\n- Tự phát telemetry" as NODE
}
package "TẦNG TRUNG GIAN (RELAY)" {
  rectangle "GATEWAY (mỏng)\n- Giải mã + xác thực\n- ACK (RSSI/SNR + epoch)\n- Forward -> Firebase + USB\n- Kênh lệnh kiểm thử\n- Profiler riêng" as GW
}
package "TẦNG ỨNG DỤNG" {
  rectangle "Firebase RTDB" as FB
  rectangle "EdgeProfiler (HIL)" as TOOL
}

NODE -down-> GW : LoRa (gói mã hóa)
GW -up-> NODE : ACK
GW -down-> FB : HTTPS REST
GW -right-> TOOL : USB JSON
NODE -right-> TOOL : USB JSON (độc lập GW)
@enduml
```

Bảng 4.2 liệt kê trách nhiệm tối thiểu của mỗi tầng và lý do của ranh giới đó.

```latex
\begin{table}[h]
\centering
\caption{Phân chia trách nhiệm theo tầng}
\label{tab:responsibility}
\begin{tabular}{|p{2.4cm}|p{6.4cm}|p{4.0cm}|}
\hline
\textbf{Tầng} & \textbf{Trách nhiệm} & \textbf{Ranh giới/Lý do} \\ \hline
Biên (Node) & Toàn bộ xử lý: lọc, mã hóa, đo lường, FSM, năng lượng, lưu đệm & Tài nguyên hạn chế nhưng tự chủ hoàn toàn \\ \hline
Trung gian (Gateway) & Giải mã, ACK, forward, kênh lệnh & Mỏng có chủ đích; nhân chứng độc lập \\ \hline
Ứng dụng (Cloud/Tool) & Lưu trữ, trực quan hóa, kiểm thử, báo cáo & Không bắt buộc cho hoạt động cốt lõi \\ \hline
\end{tabular}
\end{table}
```

> **Hình 4.3** — *(Chèn ảnh)* Ảnh chụp ba cửa sổ song song: monitor của Node (log đọc cảm biến/ngủ), monitor của Gateway (log nhận/ACK/Firebase), và giao diện EdgeProfiler — minh họa trực quan ba tầng đang vận hành đồng thời.

### 4.1.3. Luồng dữ liệu tổng thể và các giao diện kết nối

Hiểu rõ luồng dữ liệu và các giao diện là chìa khóa để nắm bắt cách ba tầng phối hợp. Trong hệ thống, dữ liệu chảy theo **hai trục chính** và đi qua **bốn loại giao diện** khác nhau, mỗi loại có đặc tính kỹ thuật riêng (băng thông, độ trễ, độ tin cậy, bảo mật).

**Trục thứ nhất — trục nghiệp vụ (uplink LoRa).** Đây là con đường dữ liệu cảm biến đi từ Node lên Gateway rồi lên cloud. Mỗi chu kỳ (~4 giây), Node tạo một *payload ứng dụng* chứa các giá trị cảm biến (cả thô lẫn đã lọc về mặt logic — thực tế gói LoRa mang giá trị thô để tiết kiệm, còn giá trị lọc được phát qua USB), kèm các chỉ số đo lường và trạng thái. Payload này được mã hóa AEAD thành một *khung tin trên đường truyền* gồm header cleartext (magic, version, thuật toán, node_id, độ dài, nonce), phần ciphertext và tag xác thực 16 byte. Khung được phát qua LoRa ở 433 MHz, SF9, BW125. Gateway thu, giải mã, xác thực tag, và nếu hợp lệ thì đẩy lên Firebase theo hai nhánh `latest`/`history`. Trục này có băng thông thấp (LoRa SF9 chỉ vài kbps) nên mọi byte đều quý — đó là lý do payload được đóng gói nhị phân chặt chẽ thay vì gửi JSON thô qua LoRa.

**Trục thứ hai — trục xác nhận và đồng bộ (downlink ACK).** Ngay sau khi Gateway nhận và xác thực gói, nó gửi lại một gói ACK ngắn (không mã hóa nhưng có CRC8) mang ba thông tin then chốt: RSSI/SNR mà Gateway đo được trên đường lên (giúp Node có thêm dữ liệu đánh giá liên kết hai chiều), trạng thái xử lý, và mốc thời gian Unix hiện tại. Node dùng thời điểm nhận ACK để tính RTT; dùng RSSI của chính gói ACK (mà bộ thu của Node đo được) để ước lượng khoảng cách; và dùng epoch trong ACK để đồng bộ đồng hồ — nhờ đó các bản ghi lưu đệm khi mất kết nối vẫn có timestamp thực. Trục downlink này biến một liên kết "một chiều gửi đi" thành một *bắt tay hai chiều*, là cơ sở cho cả độ tin cậy (biết gói có tới hay không để quyết định lưu đệm) lẫn phép đo chất lượng liên kết.

**Trục thứ ba — trục giám sát (USB serial).** Song song với trục LoRa, cả Node và Gateway đều phát telemetry dạng JSON một dòng qua cổng USB serial về máy tính. Đây là kênh *quan trắc*, hoàn toàn tách biệt với kênh nghiệp vụ. Điểm tinh tế của thiết kế: Node phát telemetry của *chính nó* qua USB của *chính nó* — nghĩa là để giám sát Node, người dùng cắm thẳng Node vào PC, không cần Gateway. Telemetry của Node và của Gateway được phân biệt bằng trường `type` và `src`, cho phép công cụ định tuyến đúng và thậm chí *đối chiếu* hai nguồn. Kênh USB có băng thông cao (115200 bps) và độ trễ thấp, phù hợp cho dữ liệu giám sát phong phú mà không ảnh hưởng tới kênh LoRa eo hẹp.

**Trục thứ tư — trục cloud (HTTPS).** Gateway đẩy dữ liệu lên Firebase Realtime Database qua HTTPS REST. Trục này yêu cầu Wi‑Fi và Internet, có độ trễ và độ tin cậy phụ thuộc hạ tầng mạng; vì vậy nó được làm "bền" bằng cách tắt power‑save Wi‑Fi, ép DNS công cộng và thử lại nhiều lần khi lỗi kết nối. Quan trọng: trục cloud nằm *sau* trục LoRa và không nằm trên đường tới hạn của hệ — nếu Firebase lỗi, dữ liệu vẫn được Node lưu đệm và Gateway vẫn forward ra USB.

```plantuml
@startuml
title Hình 4.4 - Luồng dữ liệu tổng thể qua bốn giao diện
skinparam backgroundColor #0f1419
skinparam DefaultFontColor white
skinparam sequence { ArrowColor #80d8ff LifeLineBorderColor #4fc3f7 ParticipantBackgroundColor #1b212b ParticipantFontColor white }

participant "Cảm biến" as S
participant "Node" as N
participant "Gateway" as G
participant "Firebase" as F
participant "EdgeProfiler" as T

S -> N : I2C (T/H/P/Lux)
N -> N : Lọc + đóng gói + mã hóa
N -> G : (1) Uplink LoRa (mã hóa)
G -> N : (2) ACK (RSSI/SNR + epoch)
N -> T : (3) USB telemetry (trực tiếp)
G -> T : (3) USB telemetry (relay)
G -> F : (4) HTTPS PUT/POST
@enduml
```

Bảng 4.3 tổng hợp đặc tính bốn giao diện, giúp người đọc định lượng ràng buộc kỹ thuật của từng đường dữ liệu.

```latex
\begin{table}[h]
\centering
\caption{Đặc tính các giao diện kết nối}
\label{tab:interfaces}
\begin{tabular}{|p{2.6cm}|p{2.6cm}|p{2.4cm}|p{4.4cm}|}
\hline
\textbf{Giao diện} & \textbf{Băng thông} & \textbf{Bảo mật} & \textbf{Vai trò} \\ \hline
Uplink LoRa & Thấp ($\sim$kbps) & AEAD (mã hóa+xác thực) & Truyền dữ liệu nghiệp vụ tầm xa \\ \hline
Downlink ACK & Thấp & CRC8 & Xác nhận + đồng bộ giờ + đo liên kết \\ \hline
USB serial & Cao (115200) & Nội bộ (PC) & Giám sát/kiểm thử, độc lập \\ \hline
HTTPS/Firebase & Trung bình & TLS & Lưu trữ đám mây \\ \hline
\end{tabular}
\end{table}
```

> **Hình 4.5** — *(Chèn ảnh)* Sơ đồ bố trí thực nghiệm có chú thích bốn giao diện (LoRa uplink, ACK downlink, USB×2, HTTPS), kèm ảnh thực tế các dây cáp/ăng‑ten để minh họa.

---

## 4.2. Triển khai phần cứng

### 4.2.1. Lựa chọn vi điều khiển trung tâm ESP32‑S3

Trái tim của cả Node lẫn Gateway là vi điều khiển ESP32‑S3‑WROOM‑1 của Espressif. Việc dùng *cùng một dòng chip* cho hai vai trò khác nhau là một quyết định thiết kế có chủ đích: nó giảm chi phí học tập, thống nhất chuỗi công cụ (ESP‑IDF v6.0.1), cho phép tái sử dụng phần lớn mã nguồn lớp thấp (driver LoRa, lớp mã hóa, lớp telemetry) và đơn giản hóa việc bảo trì. Tuy dùng chung phần cứng, cấu hình firmware lại tối ưu theo từng vai trò — Node nghiêng về tiết kiệm năng lượng, Gateway nghiêng về thông lượng và kết nối mạng.

ESP32‑S3 được lựa chọn dựa trên một số đặc tính phù hợp đặc biệt với bài toán edge‑first. Thứ nhất, đây là vi điều khiển **hai lõi Xtensa LX7** chạy đến 240 MHz, cho phép tách biệt rõ ràng các tác vụ: lõi giao thức/vô tuyến có thể chạy song song với lõi xử lý ứng dụng, tận dụng tốt FreeRTOS đối xứng (SMP). Khả năng đa lõi này rất quan trọng cho phần *profiler FreeRTOS theo lõi* được trình bày ở mục 4.3.9 — ta thực sự quan sát được tải của từng lõi, điều không thể làm trên vi điều khiển đơn lõi. Thứ hai, ESP32‑S3 có **bộ tăng tốc mã hóa phần cứng** và hỗ trợ thư viện PSA Crypto/mbedTLS trong ESP‑IDF v6, giúp AES‑128‑GCM chạy nhanh, tiêu tốn ít chu kỳ CPU và năng lượng — nền tảng cho yêu cầu "mã hóa nhưng vẫn nằm trong ngân sách 3–4 giây". Thứ ba, chip hỗ trợ đầy đủ các **chế độ tiết kiệm năng lượng** (modem sleep, light sleep, deep sleep) cùng vùng nhớ **RTC RAM giữ được dữ liệu qua deep sleep** — đây là nền tảng kỹ thuật cho cơ chế hybrid sleep và cho việc bảo toàn trạng thái (bộ đếm, bộ lọc, một phần buffer) qua các lần chip reset. Thứ tư, ESP32‑S3 tích hợp **USB‑Serial/JTAG gốc**, cho phép phát telemetry và nạp firmware qua một cáp USB duy nhất, rất tiện cho kịch bản "cắm Node là theo dõi".

Về tài nguyên bộ nhớ, ESP32‑S3‑WROOM‑1 cung cấp 512 KB SRAM nội cùng flash ngoài (thường 8 MB ở module dùng trong đề tài). Dung lượng SRAM này dư dả cho: ngăn xếp của nhiều tác vụ FreeRTOS, các bộ đệm cảm biến và bộ lọc, ring buffer ngoại tuyến 256 bản ghi, các bộ đệm mã hóa, và stack mạng (lwIP) ở phía Gateway. Trong thực nghiệm (Chương 5), heap rảnh quan sát được vào khoảng 360 KB ở Node và 250 KB ở Gateway — Gateway thấp hơn vì phải nuôi stack Wi‑Fi/TLS — cho thấy còn nhiều dư địa, hệ thống không bị áp lực bộ nhớ và do đó ổn định lâu dài.

Một điểm cần lưu ý khi triển khai là **cấu hình tần số tick của FreeRTOS**. Trong quá trình phát triển, tick mặc định 100 Hz từng gây ra lỗi nghiêm trọng: hàm `vTaskDelay(pdMS_TO_TICKS(5))` bị làm tròn xuống 0 tick (vì 5 ms < 1 chu kỳ tick 10 ms), khiến vòng chờ phát LoRa quay tròn liên tục, đẩy CPU lên 100% và gây timeout truyền. Giải pháp là nâng `CONFIG_FREERTOS_HZ` lên **1000 Hz** (chu kỳ tick 1 ms) để các trễ mức mili‑giây hoạt động đúng, đồng thời tái cấu trúc vòng chờ phát dùng `esp_timer` (đếm thời gian tuyệt đối bằng micro‑giây) thay vì dựa thuần vào tick. Bài học này minh họa rõ ràng đặc thù lập trình hệ thống nhúng thời gian thực: một tham số kernel tưởng chừng vô hại lại tác động trực tiếp đến hành vi vô tuyến và tiêu thụ năng lượng.

Bảng 4.4 tóm tắt các thông số then chốt của ESP32‑S3 và lý do liên quan đến đề tài.

```latex
\begin{table}[h]
\centering
\caption{Đặc tính ESP32-S3 liên quan đến đề tài}
\label{tab:esp32s3}
\begin{tabular}{|p{3.4cm}|p{4.0cm}|p{5.2cm}|}
\hline
\textbf{Đặc tính} & \textbf{Thông số} & \textbf{Ý nghĩa với đề tài} \\ \hline
Lõi xử lý & 2x Xtensa LX7, 240 MHz & Profiler theo lõi; tách tác vụ vô tuyến/ứng dụng \\ \hline
SRAM & 512 KB & Đủ cho RTOS + buffer offline + TLS (GW) \\ \hline
RTC RAM & Giữ qua deep sleep & Lưu bộ đếm/bộ lọc qua reset \\ \hline
Mã hóa & Tăng tốc AES phần cứng & AES-128-GCM nhanh, ít tốn năng lượng \\ \hline
Tiết kiệm điện & light/deep sleep & Hybrid sleep cho Node chạy pin \\ \hline
USB-Serial/JTAG & Tích hợp & Nạp + telemetry qua 1 cáp \\ \hline
FreeRTOS tick & Đặt 1000 Hz & Trễ ms chính xác; tránh CPU 100\% \\ \hline
\end{tabular}
\end{table}
```

> **Hình 4.6** — *(Chèn ảnh)* Ảnh cận cảnh board ESP32‑S3‑WROOM‑1 dùng trong đề tài, đánh dấu chip, ăng‑ten PCB Wi‑Fi, cổng USB‑C và các hàng chân GPIO được sử dụng.

### 4.2.2. Cụm cảm biến và kiến trúc hai bus I2C

Node thu thập bốn đại lượng môi trường từ ba cảm biến số, tất cả giao tiếp qua I2C: **SHT30** đo nhiệt độ và độ ẩm (địa chỉ 0x44), **BMP180** đo áp suất khí quyển và nhiệt độ tham chiếu (địa chỉ 0x77, mã chip 0x55), và **BH1750** đo cường độ ánh sáng (địa chỉ 0x23). Lựa chọn ba cảm biến này dựa trên tiêu chí: độ chính xác phù hợp giám sát môi trường chuồng trại, mức tiêu thụ thấp, giao tiếp I2C đơn giản, và giá thành hợp lý cho một hệ thống nhiều điểm đo. Đáng chú ý, trong quá trình phát triển, cảm biến áp suất ban đầu là BMP280 đã được thay bằng **BMP180** theo yêu cầu — BMP180 tuy là thế hệ cũ hơn nhưng có thư viện hiệu chỉnh ổn định và quy trình đọc bù nhiệt rõ ràng, phù hợp cho mục tiêu học thuật minh bạch của đồ án.

Điểm kiến trúc đáng kể nhất ở khối cảm biến là việc sử dụng **hai bus I2C độc lập** thay vì gộp tất cả lên một bus. ESP32‑S3 có hai bộ điều khiển I2C phần cứng, và đề tài tận dụng cả hai. Có ba lý do: (1) **Tránh xung đột địa chỉ và giảm tải bus** — khi nhiều cảm biến cùng treo trên một bus, điện dung dây tăng, tốc độ phải hạ và rủi ro nhiễu chéo cao hơn; tách bus giúp mỗi nhánh ngắn, sạch, ổn định ở tốc độ tiêu chuẩn. (2) **Cô lập lỗi** — nếu một cảm biến kéo bus (giữ SDA ở mức thấp do treo), chỉ nhánh đó bị ảnh hưởng, các cảm biến trên bus còn lại vẫn hoạt động, tăng độ chịu lỗi tổng thể. (3) **Linh hoạt bố trí phần cứng** — cho phép đặt cảm biến ánh sáng (cần hướng ra ngoài, nơi có sáng) tách khỏi cụm nhiệt‑ẩm‑áp suất (đặt trong vỏ bảo vệ).

Để phần cứng linh hoạt và mã nguồn bền vững, firmware triển khai cơ chế **auto‑probe (tự dò) địa chỉ I2C**. Khi khởi động, Node quét cả hai bus, thử "ping" các địa chỉ đã biết của từng cảm biến và đọc thanh ghi nhận dạng (ví dụ đọc mã chip 0x55 của BMP180) để xác nhận đúng thiết bị. Nhờ vậy, nếu người dùng đổi cảm biến từ bus này sang bus kia, hoặc một cảm biến tạm thời vắng mặt, firmware vẫn khởi động được và báo cáo chính xác cảm biến nào hiện diện thay vì treo cứng. Các địa chỉ phát hiện được cũng được ghi ra log để hỗ trợ chẩn đoán phần cứng — một yêu cầu cụ thể được đặt ra trong quá trình phát triển ("log các địa chỉ I2C").

Driver BMP180 cũng là nơi từng phát sinh một lỗi đáng nhớ và bài học kỹ thuật. Ban đầu, các hệ số hiệu chỉnh (AC1…MD, gồm 11 giá trị 16‑bit nằm trong EEPROM của cảm biến) được đọc bằng nhiều giao dịch I2C riêng lẻ, dẫn đến đọc lệch/lỗi và cho ra nhiệt độ rác (ví dụ 197 °C). Giải pháp là đọc **một mạch (burst) 22 byte liên tục** toàn bộ vùng hiệu chỉnh trong một giao dịch, sau đó tách thành 11 hệ số. Cách này vừa nhanh hơn vừa đảm bảo tính nhất quán của dữ liệu hiệu chỉnh, loại bỏ hoàn toàn lỗi đọc rác. Quy trình tính áp suất của BMP180 sau đó tuân thủ đúng thuật toán bù nhiệt của nhà sản xuất (tính B5 từ nhiệt độ thô, rồi mới bù cho áp suất), bảo đảm số đo chính xác.

```plantuml
@startuml
title Hình 4.7 - Kiến trúc hai bus I2C và cụm cảm biến
skinparam backgroundColor #0f1419
skinparam DefaultFontColor white
skinparam rectangle { BackgroundColor #1b212b BorderColor #4fc3f7 FontColor white }

rectangle "ESP32-S3" as MCU {
  rectangle "I2C0" as B0
  rectangle "I2C1" as B1
}
rectangle "SHT30\n0x44\n(Nhiệt/Ẩm)" as SHT
rectangle "BMP180\n0x77 (chip 0x55)\n(Áp suất)" as BMP
rectangle "BH1750\n0x23\n(Ánh sáng)" as BH

B0 --> SHT
B0 --> BMP
B1 --> BH

note bottom of MCU
Auto-probe khi khởi động:
quét địa chỉ + đọc chip ID
=> báo cáo cảm biến hiện diện
end note
@enduml
```

Bảng 4.5 liệt kê chi tiết cụm cảm biến.

```latex
\begin{table}[h]
\centering
\caption{Cụm cảm biến của Node}
\label{tab:sensors}
\begin{tabular}{|p{2.4cm}|p{2.0cm}|p{1.6cm}|p{2.0cm}|p{3.4cm}|}
\hline
\textbf{Cảm biến} & \textbf{Đại lượng} & \textbf{Địa chỉ} & \textbf{Bus} & \textbf{Ghi chú} \\ \hline
SHT30 & Nhiệt độ, độ ẩm & 0x44 & I2C0 & Độ chính xác cao \\ \hline
BMP180 & Áp suất, nhiệt độ & 0x77 & I2C0 & Đọc burst 22B; chip ID 0x55 \\ \hline
BH1750 & Ánh sáng (lux) & 0x23 & I2C1 & Hướng ra ngoài \\ \hline
\end{tabular}
\end{table}
```

> **Hình 4.8** — *(Chèn ảnh)* Ảnh thực tế ba cảm biến nối với ESP32‑S3 trên breadboard, chú thích rõ hai nhánh I2C bằng hai màu dây khác nhau. Kèm ảnh chụp log khởi động hiển thị các địa chỉ I2C dò được.

### 4.2.3. Mô‑đun LoRa SX1278 và cấu hình lớp vật lý

Liên kết vô tuyến tầm xa giữa Node và Gateway được hiện thực bằng mô‑đun **LoRa Ra‑02 (chip Semtech SX1278)** hoạt động ở băng tần 433 MHz. SX1278 giao tiếp với ESP32‑S3 qua SPI cùng vài chân điều khiển (RESET, DIO0). LoRa (Long Range) là kỹ thuật điều chế trải phổ chirp (CSS) cho phép truyền tin ở khoảng cách hàng trăm mét đến vài km với công suất thấp, đánh đổi bằng tốc độ dữ liệu thấp — đúng đặc tính cần cho mạng cảm biến môi trường phân tán. Driver SX1278 trong đề tài (`sx127x.c/.h`) được viết tối giản, hỗ trợ payload tối đa 128 byte, phát/thu ở chế độ explicit header, và quan trọng là dùng **`esp_timer` để áp đặt timeout phát theo thời gian tuyệt đối** thay vì đếm vòng lặp — sửa lỗi treo CPU đã nêu ở 4.2.1.

Các tham số lớp vật lý LoRa được lựa chọn để cân bằng giữa *tầm xa*, *tốc độ* và *thời gian trên không (airtime)* sao cho toàn bộ chu kỳ gửi‑nhận‑ACK gói gọn trong ngân sách 3–4 giây. Cụ thể: **Tần số 433 MHz** (băng ISM phổ biến, phù hợp ăng‑ten nhỏ); **Spreading Factor SF9** — đây là điểm cân bằng: SF cao hơn (10–12) cho tầm xa hơn nhưng airtime dài, có thể vượt ngân sách thời gian và tăng tiêu thụ năng lượng; SF thấp hơn (7–8) nhanh hơn nhưng kém nhạy. SF9 cho tầm vài trăm mét trong khi airtime của một gói cỡ vài chục byte vẫn dưới ~200 ms, để lại dư địa cho ACK và xử lý. **Băng thông BW125 kHz**, **Coding Rate 4/5** (thêm 25% dư thừa sửa lỗi, chống nhiễu mà không quá tốn airtime), **Sync word 0x12** (mạng riêng, phân biệt với mạng LoRaWAN dùng 0x34), và **công suất phát 17 dBm**. Các tham số này *phải đồng nhất* giữa Node và Gateway, nếu không hai bên không thể "nghe" thấy nhau — đó là lý do chúng được đặt thành hằng số cấu hình ở cả hai dự án (qua Kconfig).

Cấu hình LoRa được tham số hóa trong `Kconfig.projbuild` để dễ điều chỉnh mà không sửa mã: `LORA_FREQ_HZ` (mặc định 433000000), `LORA_SF` (mặc định 9, dải 7–12 kèm chú thích về đánh đổi airtime), và `LORA_TX_POWER_DBM` (mặc định 17). Việc đưa các tham số nhạy cảm này ra Kconfig phản ánh nguyên tắc thiết kế "cấu hình tách khỏi mã": người dùng có thể thử nghiệm các điểm hoạt động khác nhau (ví dụ hạ SF để đo ảnh hưởng tới PDR và airtime trong Chương 5) chỉ bằng `menuconfig`, không cần đụng vào logic.

Một khía cạnh quan trọng của thiết kế vô tuyến là vai trò của **chân DIO0**. SX1278 phát tín hiệu ngắt trên DIO0 khi hoàn tất phát (TxDone) hoặc khi nhận được gói (RxDone). Node tận dụng DIO0 theo hai cách: trong lúc hoạt động, DIO0 báo TxDone/RxDone để firmware biết thời điểm chính xác gói được phát đi và ACK về (phục vụ đo RTT chính xác); trong lúc ngủ, DIO0 được cấu hình làm **nguồn đánh thức** (wake source) — cho phép Node ngủ và chỉ thức khi có sự kiện vô tuyến, là cơ sở cho cơ chế hybrid sleep "thức bằng timer HOẶC sự kiện". Chân này được khai báo trong `board_pins.h` là `PIN_WAKE_EVENT` (DIO0/GPIO15).

```latex
\begin{table}[h]
\centering
\caption{Tham số lớp vật lý LoRa (đồng nhất Node--Gateway)}
\label{tab:lora_phy}
\begin{tabular}{|p{3.6cm}|p{2.8cm}|p{6.0cm}|}
\hline
\textbf{Tham số} & \textbf{Giá trị} & \textbf{Lý do} \\ \hline
Tần số & 433 MHz & Băng ISM, ăng-ten nhỏ \\ \hline
Spreading Factor & SF9 & Cân bằng tầm xa và airtime ($<$200 ms/gói) \\ \hline
Bandwidth & 125 kHz & Tiêu chuẩn, cân bằng tốc độ/độ nhạy \\ \hline
Coding Rate & 4/5 & Sửa lỗi 25\% mà ít tốn airtime \\ \hline
Sync word & 0x12 & Mạng riêng (khác LoRaWAN 0x34) \\ \hline
TX power & 17 dBm & Tầm xa, trong giới hạn cho phép \\ \hline
Payload tối đa & 128 byte & Đủ cho gói mã hóa + tag \\ \hline
\end{tabular}
\end{table}
```

```plantuml
@startuml
title Hình 4.9 - Kết nối SX1278 với ESP32-S3
skinparam backgroundColor #0f1419
skinparam DefaultFontColor white
skinparam rectangle { BackgroundColor #1b212b BorderColor #4fc3f7 FontColor white }
rectangle "ESP32-S3" as MCU
rectangle "SX1278 (Ra-02)\n433 MHz" as LORA
MCU -right-> LORA : SPI (SCK/MOSI/MISO/NSS)
MCU -right-> LORA : RESET
LORA -left-> MCU : DIO0 (TxDone/RxDone + Wake)
LORA --> () "Ăng-ten 433 MHz" : RF
@enduml
```

> **Hình 4.10** — *(Chèn ảnh)* Ảnh mô‑đun Ra‑02 gắn ăng‑ten lò xo/SMA, nối với ESP32‑S3; đánh dấu các chân SPI, RESET, DIO0. Kèm ảnh oscilloscope/log đo airtime một gói (nếu có) để minh họa.

### 4.2.4. Nguồn, chỉ thị LED và các chân điều khiển phụ trợ

Ngoài khối xử lý, cảm biến và vô tuyến, phần cứng còn bao gồm hệ thống nguồn, chỉ thị trạng thái và các chân điều khiển phụ trợ — những thành phần tuy nhỏ nhưng thiết yếu cho vận hành thực địa và đặc biệt cho việc *kiểm thử*. Phần này trình bày các lựa chọn đó cùng vai trò của chúng trong bức tranh tổng thể.

**Hệ thống nguồn.** Node được thiết kế để chạy bằng pin, do đó nguồn phải vừa ổn định vừa tương thích với các chế độ ngủ. ESP32‑S3 và các cảm biến/LoRa hoạt động ở 3.3 V; nguồn pin (ví dụ pin Li‑ion 3.7 V hoặc nguồn USB 5 V khi thử nghiệm) được đưa qua mạch ổn áp tuyến tính/LDO xuống 3.3 V. Điểm cốt lõi liên quan đến tiết kiệm năng lượng là: trong chế độ deep sleep, dòng tiêu thụ của ESP32‑S3 giảm xuống mức micro‑ampe, nhưng *dòng tổng của Node* còn phụ thuộc vào các thành phần ngoại vi và mạch nguồn. Vì vậy, thiết kế tối ưu năng lượng không chỉ nằm ở firmware (cho chip ngủ) mà còn ở phần cứng (chọn LDO dòng nghỉ thấp, ngắt nguồn ngoại vi không cần thiết khi ngủ). Trong phạm vi đồ án, trọng tâm tối ưu nằm ở phía firmware (duty‑cycle hoạt động/ngủ), và phép đo năng lượng ở Chương 5 được tiếp cận gián tiếp thông qua **chu kỳ làm việc (duty‑cycle)** — tỉ lệ thời gian thức trên tổng thời gian — do chính Node tính và báo cáo (`s_cpu_pct = awake/(awake+sleep)`), thay vì đo dòng trực tiếp. Cách tiếp cận này phù hợp với triết lý edge‑first (Node tự đo) và cho một chỉ số đại diện tốt cho mức tiêu thụ tương đối giữa các chế độ ngủ.

**Chỉ thị LED trạng thái.** Một LED trạng thái (thường là LED on‑board hoặc LED ngoài nối qua một GPIO) được dùng để phản hồi trực quan tức thời tại hiện trường — ví dụ nháy khi gửi gói thành công, sáng/tắt theo trạng thái kết nối, hoặc báo lỗi. Trong bối cảnh không phải lúc nào cũng có máy tính cắm vào, chỉ thị LED là kênh phản hồi rẻ và hữu ích để kỹ thuật viên hiện trường biết thiết bị "còn sống" và đang ở trạng thái nào. LED cũng hữu ích khi quan sát nhịp chu kỳ: nếu LED nháy đều mỗi ~4 giây, người quan sát biết vòng lặp chính đang chạy bình thường; nếu LED đứng yên bất thường, có thể vòng lặp đã treo (và watchdog sẽ xử lý — xem 4.3.8).

**Chân kích hoạt kiểm thử watchdog (PIN_WDT_TEST = GPIO0).** Đây là một chi tiết thiết kế phục vụ riêng cho kiểm thử và thể hiện tư duy "thiết kế để kiểm chứng được". Để chứng minh cơ chế watchdog thực sự hoạt động, firmware cần một cách *cố ý gây treo* vòng lặp chính một cách an toàn và lặp lại được. Đề tài dành GPIO0 cho việc này: khi người kiểm thử nối GPIO0 xuống GND, firmware (`wdt_test_check`) sẽ chủ động đi vào một vòng lặp bận vô hạn, mô phỏng tình huống treo; nếu watchdog đúng, chip sẽ tự reset sau timeout (mặc định 10 giây, cấu hình qua `NODE_WDT_TIMEOUT_S`). Sau reset, bộ đếm số lần watchdog can thiệp (`s_wdt_resets`, lưu trong RTC RAM) tăng lên và được báo cáo trong telemetry — cung cấp bằng chứng định lượng cho Chương 5. Việc dành hẳn một chân vật lý cho kịch bản lỗi cho thấy hệ thống được thiết kế *để kiểm chứng*, không chỉ để chạy.

**Chân đánh thức sự kiện (PIN_WAKE_EVENT = DIO0/GPIO15).** Như đã nêu ở 4.2.3, DIO0 của LoRa vừa báo sự kiện vô tuyến vừa là nguồn đánh thức khi ngủ. Ở chế độ light sleep, ngắt GPIO này đánh thức RTOS; ở chế độ deep sleep, nó được cấu hình qua cơ chế `ext1` của ESP32‑S3 để khởi động lại chip. Sự song hành "thức bằng timer HOẶC bằng sự kiện DIO0" cho phép Node vừa duy trì nhịp đo định kỳ vừa phản ứng kịp thời với hoạt động vô tuyến, tối ưu cả năng lượng lẫn độ trễ.

Bảng 4.6 tổng hợp bản đồ chân (pin‑map) chính của Node, gom các thông tin rải rác ở 4.2.2–4.2.4 thành một bảng tra cứu thống nhất.

```latex
\begin{table}[h]
\centering
\caption{Bản đồ chân chính của Node}
\label{tab:pinmap}
\begin{tabular}{|p{3.4cm}|p{2.4cm}|p{6.4cm}|}
\hline
\textbf{Chức năng} & \textbf{Chân} & \textbf{Ghi chú} \\ \hline
I2C0 (SDA/SCL) & GPIO cấu hình & SHT30 + BMP180 \\ \hline
I2C1 (SDA/SCL) & GPIO cấu hình & BH1750 \\ \hline
LoRa SPI & SCK/MOSI/MISO/NSS & Giao tiếp SX1278 \\ \hline
LoRa RESET & GPIO cấu hình & Khởi tạo mô-đun \\ \hline
DIO0 / Wake & GPIO15 (PIN\_WAKE\_EVENT) & TxDone/RxDone + đánh thức ngủ \\ \hline
WDT test & GPIO0 (PIN\_WDT\_TEST) & Nối GND để gây treo kiểm thử \\ \hline
LED trạng thái & GPIO cấu hình & Phản hồi trực quan tại hiện trường \\ \hline
\end{tabular}
\end{table}
```

> **Hình 4.11** — *(Chèn ảnh)* Sơ đồ đấu nối tổng thể của Node (vẽ trên Fritzing/KiCad hoặc ảnh thực tế), chú thích đầy đủ nguồn 3.3 V, LED, hai chân điều khiển GPIO0 và DIO0. Kèm một ảnh minh họa thao tác nối GPIO0 → GND khi kiểm thử watchdog.

---

## 4.3. Triển khai firmware Node — trái tim của hệ thống edge

### 4.3.1. Kiến trúc tác vụ FreeRTOS và vòng đời một chu kỳ

Firmware Node được xây dựng trên hệ điều hành thời gian thực FreeRTOS (đi kèm ESP‑IDF), tổ chức theo mô hình **đa tác vụ (multitasking)** thay vì một vòng lặp `while(1)` đơn khối. Cách tổ chức này phản ánh đúng bản chất của một thiết bị edge phải làm nhiều việc có nhịp độ khác nhau: đọc cảm biến định kỳ, xử lý vô tuyến theo sự kiện, phát telemetry, theo dõi sức khỏe hệ thống. Việc tách thành các tác vụ độc lập, mỗi tác vụ có một độ ưu tiên và một ngăn xếp riêng, giúp mã nguồn rõ ràng, dễ suy luận về thời gian thực và tận dụng được hai lõi của ESP32‑S3. Quan trọng hơn, kiến trúc đa tác vụ là điều kiện cần để triển khai watchdog ở mức tác vụ (`esp_task_wdt`) và để bộ profiler FreeRTOS quan sát được phân bổ thời gian CPU giữa các tác vụ và giữa hai lõi (mục 4.3.9).

Tác vụ trung tâm là **`sensor_cycle_task`** — nơi hiện thực toàn bộ vòng đời nghiệp vụ của một chu kỳ đo. Mỗi chu kỳ (mặc định `CONFIG_NODE_SEND_INTERVAL_S = 4` giây) diễn ra tuần tự qua các bước: (1) **đánh thức** và ghi nhận lý do reset/wake (từ timer hay từ sự kiện DIO0); (2) **đọc ba cảm biến** qua I2C; (3) **đưa từng tín hiệu qua bộ lọc** tương ứng để có giá trị "sạch"; (4) **tính các chỉ số dẫn xuất** và cập nhật **máy trạng thái cảnh báo** (FSM) tại chỗ; (5) **đóng gói payload và mã hóa** AEAD; (6) **phát gói LoRa và chờ ACK** với cơ chế thử lại có điều kiện; (7) nếu có ACK, **đo RTT, ước lượng khoảng cách, đồng bộ giờ**; nếu không, **đẩy bản ghi vào buffer ngoại tuyến**; (8) **phát telemetry** mô tả toàn bộ trạng thái qua USB; (9) **đưa Node vào ngủ** (light/deep tùy điều kiện) cho đến chu kỳ kế tiếp. Việc gói toàn bộ nghiệp vụ trong một tác vụ tuần tự (thay vì rải rác qua nhiều tác vụ) là một lựa chọn có chủ đích: nó làm cho dòng thời gian của một chu kỳ *xác định và dễ kiểm chứng* — đúng tinh thần một hệ nhúng thời gian thực có ngân sách 3–4 giây phải tôn trọng.

Bên cạnh tác vụ chính, firmware còn có các tác vụ/dịch vụ phụ trợ chạy nền: tác vụ phát telemetry và thống kê RTOS (gọi `rtos_stats_emit_json`), các bộ đếm và bộ định thời (`esp_timer`) phục vụ đo thời gian, và dịch vụ watchdog giám sát tác vụ chính. Sự phân tách giữa "tác vụ nghiệp vụ" và "tác vụ quan trắc" rất quan trọng: nó bảo đảm việc đo lường/báo cáo không can thiệp vào dòng nghiệp vụ, đồng thời cho phép quan trắc tiếp tục ngay cả khi nghiệp vụ gặp trục trặc.

Một khía cạnh cốt lõi của vòng đời chu kỳ là cách xử lý **trạng thái bền vững qua các lần ngủ/reset**. Vì Node có thể đi vào deep sleep (làm chip reset hoàn toàn), các biến trạng thái quan trọng được khai báo với thuộc tính `RTC_DATA_ATTR` để nằm trong vùng RTC RAM không bị xóa khi deep sleep: bộ đếm số lần khởi động (`s_boot_count`), số lần watchdog reset (`s_wdt_resets`), tổng số gói gửi và số ACK (`s_tx_total`, `s_ack_total`), chuỗi mất kết nối liên tiếp (`s_offline_streak`), số thứ tự gói (`s_seq`), mốc thời gian cơ sở để tái dựng đồng hồ (`s_epoch_base`), và trạng thái các bộ lọc (`s_filt_*`). Nhờ đó, dù chip reset mỗi chu kỳ ở chế độ deep sleep, Node vẫn "nhớ" được mình đã gửi bao nhiêu gói, bộ lọc đang ở đâu, đồng hồ là mấy giờ — duy trì tính liên tục về logic bất chấp gián đoạn về phần cứng. Đây là một kỹ thuật then chốt để dung hòa hai mục tiêu mâu thuẫn: tiết kiệm năng lượng tối đa (deep sleep) và duy trì trạng thái nghiệp vụ liên tục.

```plantuml
@startuml
title Hình 4.12 - Vòng đời một chu kỳ của sensor_cycle_task
skinparam backgroundColor #0f1419
skinparam DefaultFontColor white
skinparam activity { BackgroundColor #1b212b BorderColor #4fc3f7 FontColor white DiamondBackgroundColor #243140 }
start
:Đánh thức (timer/DIO0);
:Ghi nhận lý do reset/wake;
:Đọc SHT30, BMP180, BH1750 (I2C);
:Lọc per-signal (EMA/MA/Median);
:Tính chỉ số + cập nhật FSM;
:Đóng gói + mã hóa AEAD;
:Phát LoRa + chờ ACK;
if (Có ACK?) then (có)
  :Đo RTT, khoảng cách, sync giờ;
  :Cập nhật tx/ack, PDR;
else (không)
  :Đẩy bản ghi vào buffer offline;
  :Tăng offline_streak;
endif
:Phát telemetry (USB JSON);
if (Online & buffer rỗng?) then (đúng)
  :Deep sleep;
else (sai)
  :Light sleep (giữ RAM);
endif
stop
@enduml
```

Bảng 4.7 liệt kê các tác vụ chính và đặc tính của chúng.

```latex
\begin{table}[h]
\centering
\caption{Các tác vụ FreeRTOS chính trên Node}
\label{tab:tasks}
\begin{tabular}{|p{3.6cm}|p{5.2cm}|p{3.6cm}|}
\hline
\textbf{Tác vụ} & \textbf{Vai trò} & \textbf{Đặc tính} \\ \hline
sensor\_cycle\_task & Toàn bộ nghiệp vụ một chu kỳ & Ưu tiên cao, có watchdog \\ \hline
Telemetry/RTOS stats & Phát JSON trạng thái + thống kê lõi & Nền, không chặn nghiệp vụ \\ \hline
IDLE0 / IDLE1 & Tác vụ rảnh của hai lõi & Dùng để suy ra tải CPU \\ \hline
Timer service (esp\_timer) & Đo thời gian us, timeout phát & Phục vụ RTT, TX timeout \\ \hline
\end{tabular}
\end{table}
```

> **Hình 4.13** — *(Chèn ảnh)* Ảnh chụp log monitor của Node trong một chu kỳ, đánh dấu rõ các bước (đọc cảm biến → lọc → gửi → ACK → telemetry → ngủ) để đối chiếu với lưu đồ Hình 4.12.

### 4.3.2. Thu thập dữ liệu cảm biến và lớp driver

Bước đầu tiên trong mỗi chu kỳ là thu thập dữ liệu thô từ ba cảm biến. Tuy nghe đơn giản, đây là khâu đòi hỏi sự cẩn trọng cao vì nó là *nguồn sự thật* của toàn hệ — mọi xử lý, lọc, quyết định, cảnh báo phía sau đều kế thừa chất lượng của số đo gốc. Một số đọc sai (như sự cố 197 °C của BMP180) sẽ lan truyền qua bộ lọc, làm sai FSM và đẩy dữ liệu rác lên cloud. Vì vậy lớp driver được thiết kế để vừa chính xác, vừa chịu lỗi, vừa minh bạch (báo cáo rõ cảm biến nào hiện diện/lỗi).

**Driver SHT30** (`sht3x`) đọc nhiệt độ và độ ẩm qua I2C ở địa chỉ 0x44. Quy trình gồm gửi lệnh đo (single‑shot, độ lặp cao), chờ thời gian chuyển đổi, đọc 6 byte kết quả (2 byte nhiệt độ + CRC, 2 byte độ ẩm + CRC), kiểm tra CRC để loại số đo hỏng, rồi chuyển đổi giá trị thô sang đơn vị vật lý theo công thức của nhà sản xuất. Việc kiểm CRC ngay tại driver là tầng phòng thủ đầu tiên chống dữ liệu hỏng do nhiễu bus.

**Driver BMP180** (`bmp180`) phức tạp hơn vì BMP180 cần bù nhiệt để tính áp suất. Như đã nêu ở 4.2.2, 11 hệ số hiệu chỉnh được đọc một mạch 22 byte khi khởi tạo và lưu lại. Mỗi lần đo: driver đọc nhiệt độ thô (UT), tính biến trung gian B5, từ đó ra nhiệt độ thực; rồi đọc áp suất thô (UP) ở chế độ oversampling chọn trước và áp dụng chuỗi công thức bù (B6, X1, X2, X3, B3, B4, B7…) để ra áp suất tuyệt đối tính bằng Pa. Việc xác nhận chip ID = 0x55 khi khởi tạo bảo đảm firmware không nhầm BMP180 với thiết bị khác trên cùng địa chỉ.

**Driver BH1750** (`bh1750`) đọc cường độ ánh sáng ở địa chỉ 0x23. Driver gửi lệnh chọn chế độ đo (ví dụ continuous high‑resolution mode), chờ thời gian tích phân, đọc 2 byte và chia cho hệ số (1.2) để ra giá trị lux. Ánh sáng là tín hiệu có dải động lớn và nhiều đột biến (bóng che, vật thể đi qua), điều này sẽ ảnh hưởng đến lựa chọn bộ lọc median ở mục 4.3.3.

Trên cả ba driver là lớp **điều phối thu thập** trong `sensor_cycle_task`. Lớp này thực hiện auto‑probe khi khởi động (xác định cảm biến nào trên bus nào), và ở mỗi chu kỳ, gọi đọc từng cảm biến với cơ chế xử lý lỗi mềm: nếu một cảm biến đọc lỗi, firmware không treo mà đánh dấu giá trị đó không hợp lệ, vẫn tiếp tục chu kỳ với các cảm biến còn lại, và báo trạng thái lỗi trong telemetry. Triết lý "lỗi mềm" này quan trọng cho vận hành thực địa: một cảm biến hỏng không được phép làm sập toàn bộ Node.

Một chi tiết tinh tế là **thứ tự và thời điểm đọc**. Vì các cảm biến nằm trên hai bus, firmware có thể đọc tuần tự nhưng vẫn nhanh (mỗi giao dịch I2C chỉ vài ms). Tổng thời gian đọc ba cảm biến nằm trong khoảng vài chục ms — không đáng kể so với ngân sách chu kỳ 4 giây, nhưng vẫn được tính vào "thời gian thức" để phản ánh đúng duty‑cycle. Thời điểm đọc được đặt ngay sau khi thức và trước khi phát, để dữ liệu gửi đi là mới nhất.

```latex
\begin{table}[h]
\centering
\caption{Quy trình đọc và đặc tính ba cảm biến}
\label{tab:sensor_read}
\begin{tabular}{|p{2.2cm}|p{5.0cm}|p{4.6cm}|}
\hline
\textbf{Cảm biến} & \textbf{Quy trình đọc} & \textbf{Phòng thủ lỗi} \\ \hline
SHT30 & Lệnh đo $\to$ chờ $\to$ đọc 6B (T+CRC, H+CRC) & Kiểm CRC mỗi đại lượng \\ \hline
BMP180 & Đọc UT$\to$B5$\to$T; đọc UP$\to$bù$\to$P & Xác nhận chip ID 0x55 \\ \hline
BH1750 & Lệnh mode $\to$ chờ tích phân $\to$ đọc 2B /1.2 & Kiểm dải giá trị hợp lệ \\ \hline
\end{tabular}
\end{table}
```

> **Hình 4.14** — *(Chèn ảnh)* Ảnh chụp log đọc cảm biến với giá trị thô và đã chuyển đổi; kèm ảnh minh họa khi rút một cảm biến ra để thể hiện cơ chế "lỗi mềm" (giá trị báo invalid, Node vẫn chạy).

### 4.3.3. Bộ lọc dữ liệu theo từng tín hiệu (per‑signal filtering)

Một trong những đóng góp nổi bật nhất của firmware Node — và là minh chứng rõ nét cho triết lý edge‑first — là **hệ thống lọc dữ liệu được chọn riêng cho từng tín hiệu**. Thay vì áp một bộ lọc chung cho mọi đại lượng (cách làm phổ biến nhưng kém tối ưu), đề tài phân tích đặc tính vật lý của từng tín hiệu và gán cho mỗi tín hiệu một bộ lọc phù hợp. Kiến trúc lọc được module hóa trong `filters.c/.h` với các kiểu `FILTER_NONE`, `FILTER_MA` (trung bình trượt), `FILTER_EMA` (trung bình mũ), `FILTER_MEDIAN` (trung vị) và `FILTER_KALMAN` (Kalman 1D), cùng giao diện thống nhất `filter_init`, `filter_apply`, `filter_name`. Cửa sổ mặc định `FILTER_WIN = 8` cho các bộ lọc cần lịch sử.

**Nhiệt độ và độ ẩm → EMA (Exponential Moving Average).** Nhiệt độ và độ ẩm trong môi trường chuồng trại biến thiên *chậm và liên tục* — chúng có quán tính nhiệt lớn, không nhảy đột ngột. Đặc tính nhiễu chủ yếu là nhiễu điện tử biên độ nhỏ, ngẫu nhiên quanh giá trị thực. EMA phù hợp lý tưởng vì nó làm mượt nhiễu nhỏ trong khi vẫn *bám nhanh* theo xu hướng thay đổi thật (nhờ trọng số mũ ưu tiên mẫu mới), lại chỉ cần lưu *một* giá trị trạng thái (rất tiết kiệm RAM, quan trọng với thiết bị nhúng). Công thức: $y_t = \alpha x_t + (1-\alpha) y_{t-1}$, với hệ số làm mượt $\alpha = 0{,}30$ được chọn để cân bằng giữa độ mượt và độ trễ đáp ứng. Giá trị $\alpha$ này đủ nhỏ để dập nhiễu nhưng đủ lớn để không "ì" trước biến đổi nhiệt thật (ví dụ khi mở cửa chuồng, nhiệt độ đổi nhanh).

**Áp suất → Moving Average (trung bình trượt, N = 8).** Áp suất khí quyển thay đổi *rất chậm* (theo thời tiết, theo giờ) và đặc biệt ổn định trong ngắn hạn. Loại nhiễu cần xử lý là nhiễu đo ngẫu nhiên đối xứng quanh giá trị thực. Trung bình trượt cửa sổ N=8 cho hiệu quả khử nhiễu Gaussian tốt nhất trong các bộ lọc tuyến tính đơn giản (giảm độ lệch chuẩn nhiễu theo hệ số $\sqrt{N}$), và vì áp suất không cần đáp ứng nhanh nên độ trễ của MA không phải vấn đề. Công thức: $y_t = \frac{1}{N}\sum_{i=0}^{N-1} x_{t-i}$. MA cho đường áp suất rất mượt, lý tưởng để phát hiện xu thế thời tiết.

**Ánh sáng → Median (trung vị, N = 8).** Ánh sáng là tín hiệu "khó tính" nhất: nó có *đột biến xung* (impulse/spike) do bóng người/vật đi qua, côn trùng bay sát cảm biến, hay ánh đèn nhấp nháy. Các bộ lọc tuyến tính (MA/EMA) xử lý đột biến rất kém — một spike lớn sẽ kéo lệch trung bình. Bộ lọc trung vị, ngược lại, *miễn nhiễm với đột biến*: nó sắp xếp N mẫu gần nhất và lấy giá trị giữa, nên một vài mẫu cực trị bị loại bỏ tự nhiên mà không kéo lệch kết quả. Đây chính xác là điều ta cần cho ánh sáng — giữ được mức nền thực trong khi bỏ qua các xung thoáng qua.

**Kalman 1D — dự phòng nâng cao.** Firmware còn hiện thực bộ lọc Kalman một chiều (tham số nhiễu quá trình $q = 0{,}01$, nhiễu đo $r = 4{,}0$) như một lựa chọn nâng cao, có thể gán cho bất kỳ tín hiệu nào khi cần ước lượng tối ưu theo nghĩa thống kê. Kalman dung hòa giữa mô hình (giá trị thay đổi chậm) và quan sát (số đo nhiễu) một cách thích nghi, nhưng tốn nhiều phép tính hơn nên không đặt làm mặc định cho mọi tín hiệu.

Điểm mấu chốt về kiến trúc: cấu hình per‑signal được khai báo ngay trong `main.c` (`NODE_FILTER_TEMP = FILTER_EMA`, `NODE_FILTER_HUM = FILTER_EMA`, `NODE_FILTER_PRESS = FILTER_MA`, `NODE_FILTER_LUX = FILTER_MEDIAN`), thay cho lựa chọn lọc toàn cục trước đây (đã gỡ khỏi Kconfig). Trạng thái mỗi bộ lọc nằm trong RTC RAM (`s_filt_*`) nên *liên tục qua deep sleep* — bộ lọc không bị "khởi động lại" mỗi chu kỳ, giữ được tính làm mượt theo thời gian thực. Cuối cùng, Node phát *cả giá trị thô lẫn giá trị đã lọc* trong telemetry để công cụ EdgeProfiler vẽ song song hai đường (raw đứt nét, filtered liền nét) — cho phép đánh giá trực quan hiệu quả lọc (Chương 5, mục 5.5).

```latex
\begin{table}[h]
\centering
\caption{Lựa chọn bộ lọc theo từng tín hiệu và lý do}
\label{tab:filters}
\begin{tabular}{|p{2.4cm}|p{2.6cm}|p{2.0cm}|p{4.6cm}|}
\hline
\textbf{Tín hiệu} & \textbf{Bộ lọc} & \textbf{Tham số} & \textbf{Lý do} \\ \hline
Nhiệt độ & EMA & $\alpha=0{,}30$ & Biến đổi chậm, nhiễu nhỏ; bám xu hướng, ít RAM \\ \hline
Độ ẩm & EMA & $\alpha=0{,}30$ & Tương tự nhiệt độ \\ \hline
Áp suất & Moving Average & $N=8$ & Rất ổn định; khử nhiễu Gaussian tối ưu \\ \hline
Ánh sáng & Median & $N=8$ & Nhiều đột biến xung; trung vị miễn nhiễm spike \\ \hline
(Dự phòng) & Kalman 1D & $q=0{,}01, r=4{,}0$ & Ước lượng tối ưu khi cần \\ \hline
\end{tabular}
\end{table}
```

```plantuml
@startuml
title Hình 4.15 - Luồng lọc per-signal
skinparam backgroundColor #0f1419
skinparam DefaultFontColor white
skinparam rectangle { BackgroundColor #1b212b BorderColor #4fc3f7 FontColor white }
rectangle "Nhiệt độ (thô)" as T
rectangle "Độ ẩm (thô)" as H
rectangle "Áp suất (thô)" as P
rectangle "Ánh sáng (thô)" as L
rectangle "EMA (α=0.30)" as E1
rectangle "EMA (α=0.30)" as E2
rectangle "Moving Avg (N=8)" as MA
rectangle "Median (N=8)" as MED
T --> E1
H --> E2
P --> MA
L --> MED
E1 --> (Telemetry: raw + filtered)
E2 --> (Telemetry: raw + filtered)
MA --> (Telemetry: raw + filtered)
MED --> (Telemetry: raw + filtered)
@enduml
```

> **Hình 4.16** — *(Chèn ảnh)* Ảnh chụp EdgeProfiler hiển thị đồng thời đường thô (đứt nét) và đường đã lọc (liền nét) cho ánh sáng, làm nổi bật cách median loại bỏ các xung đột biến.

### 4.3.4. Đóng gói dữ liệu và mã hóa AEAD (AES‑128‑GCM / ASCON‑128)

Sau khi có dữ liệu đã lọc và các chỉ số, Node đóng gói chúng thành một *payload ứng dụng* nhị phân (`app_payload_t` trong `packet.h/.c`) rồi **mã hóa có xác thực (AEAD)** trước khi phát qua LoRa. Bảo mật là một yêu cầu bắt buộc của đề tài vì dữ liệu truyền qua môi trường vô tuyến mở, dễ bị nghe lén hoặc giả mạo. Điểm đặc sắc là đề tài hiện thực **hai thuật toán AEAD có thể chọn lựa**: AES‑128‑GCM (chuẩn công nghiệp) và ASCON‑128 (chuẩn mật mã hạng nhẹ NIST), cho phép so sánh trực tiếp trong Chương 5.

**Cấu trúc khung tin trên đường truyền.** Một khung LoRa gồm ba phần: (1) **header cleartext** (`env_header_t`) chứa magic (nhận dạng giao thức), version, mã thuật toán (`algo`), node_id, độ dài payload, và **nonce 16 byte**; (2) **ciphertext** — payload đã mã hóa, cùng độ dài với plaintext; (3) **tag xác thực 16 byte**. Header để ở dạng cleartext vì Gateway cần đọc được node_id và thuật toán *trước khi* giải mã (để chọn đúng khóa/giải thuật); nhưng header vẫn được đưa vào quá trình xác thực dưới dạng **AAD (Associated Data)** — nghĩa là nó không được mã hóa nhưng *được bảo vệ toàn vẹn*: nếu kẻ tấn công sửa node_id hay algo, tag sẽ không khớp và Gateway loại bỏ gói. Đây chính là sức mạnh của AEAD: bảo mật (confidentiality) cho payload và bảo toàn (integrity/authenticity) cho cả payload lẫn metadata.

**AES‑128‑GCM.** AES‑128‑GCM là chế độ mã hóa xác thực được dùng rộng rãi (TLS, IPsec…). Trong ESP‑IDF v6, đề tài hiện thực qua **PSA Crypto API** (`psa/crypto.h`) — API mật mã thế hệ mới thay cho `mbedtls/gcm.h` cũ. Quy trình mã hóa (`aes_gcm_enc`): cấu hình thuộc tính khóa (loại AES, 128 bit, mục đích ENCRYPT, thuật toán GCM), import khóa, gọi `psa_aead_encrypt` với nonce, AAD (header) và plaintext; vì PSA trả về ciphertext và tag *gộp chung* trong một buffer, code cấp phát buffer tạm rồi tách 16 byte cuối làm tag, phần còn lại làm ciphertext. Giải mã (`aes_gcm_dec`) làm ngược lại: ghép ciphertext+tag vào buffer, gọi `psa_aead_decrypt` (việc xác thực tag diễn ra *tự động bên trong* — nếu sai, hàm trả lỗi và không xuất plaintext). Việc dùng AES được tăng tốc phần cứng trên ESP32‑S3 nên thời gian mã hóa rất nhỏ (đo được ~950 µs ở Chương 5).

**ASCON‑128.** ASCON là thuật toán thắng cuộc thi mật mã hạng nhẹ (Lightweight Cryptography) của NIST năm 2023, được thiết kế tối ưu cho thiết bị tài nguyên hạn chế: trạng thái nhỏ, dựa trên hoán vị (permutation‑based), không cần bảng tra lớn như AES, ít tốn RAM/flash. Đề tài hiện thực ASCON‑128 thuần phần mềm (`ascon.c/.h`) với giao diện `ascon128_encrypt/decrypt` đồng dạng với AES, nhận cùng tham số (key, nonce, AAD, plaintext/ciphertext, tag). Vì ASCON không có tăng tốc phần cứng trên ESP32‑S3, nó chạy hoàn toàn bằng phần mềm — đây là điểm thú vị để so sánh: AES có lợi thế phần cứng, ASCON có lợi thế thuật toán nhẹ. Chương 5 sẽ đối chiếu thời gian, mức tiêu thụ và kích thước để rút ra khuyến nghị.

**Lớp trừu tượng hóa chọn thuật toán.** Hai thuật toán được gói sau một giao diện chung `crypto_aead_encrypt(algo, key, nonce, aad, …)` / `crypto_aead_decrypt(...)`, định tuyến theo mã `algo` (CRYPTO_ALGO_AES / CRYPTO_ALGO_ASCON / CRYPTO_ALGO_NONE). Nhờ vậy, phần nghiệp vụ không cần biết chi tiết thuật toán — chỉ chọn `CRYPTO_ALGO` trong `crypto_cfg.h`. Mã thuật toán cũng được nhúng vào header gói nên Gateway tự động chọn đúng giải thuật khi giải mã, cho phép thậm chí *trộn* các node dùng thuật toán khác nhau trong cùng mạng. Khóa `CRYPTO_KEY` 128‑bit được chia sẻ trước (pre‑shared) giữa Node và Gateway.

```plantuml
@startuml
title Hình 4.17 - Cấu trúc khung tin mã hóa AEAD
skinparam backgroundColor #0f1419
skinparam DefaultFontColor white
skinparam rectangle { BackgroundColor #1b212b BorderColor #4fc3f7 FontColor white }
rectangle "HEADER (cleartext = AAD)\nmagic|ver|algo|node_id|plen|nonce[16]" as H #243140
rectangle "CIPHERTEXT\n(payload đã mã hóa)" as C
rectangle "TAG[16]\n(xác thực)" as T
H -right-> C
C -right-> T
note bottom of H
Header KHÔNG mã hóa nhưng
ĐƯỢC bảo vệ toàn vẹn qua AAD
end note
@enduml
```

```latex
\begin{table}[h]
\centering
\caption{So sánh hai thuật toán AEAD được triển khai}
\label{tab:aead}
\begin{tabular}{|p{2.6cm}|p{5.0cm}|p{4.4cm}|}
\hline
\textbf{Tiêu chí} & \textbf{AES-128-GCM} & \textbf{ASCON-128} \\ \hline
Chuẩn & NIST FIPS, phổ biến & NIST LWC 2023 (hạng nhẹ) \\ \hline
Triển khai & PSA Crypto (HW tăng tốc) & Phần mềm thuần \\ \hline
Tài nguyên & Cần engine AES & Trạng thái nhỏ, ít RAM/flash \\ \hline
Nonce/Tag & 16 B / 16 B & 16 B / 16 B \\ \hline
Ưu thế & Tốc độ nhờ phần cứng & Nhẹ, phù hợp IoT cực hạn \\ \hline
\end{tabular}
\end{table}
```

> **Hình 4.18** — *(Chèn ảnh)* Ảnh chụp log Node hiển thị tên thuật toán đang dùng và thời gian mã hóa (µs); kèm ảnh log Gateway giải mã thành công (tag hợp lệ) và một ví dụ gói bị sửa làm tag sai (bị loại bỏ).

### 4.3.5. Cơ chế ACK: đo RTT, ước lượng khoảng cách và đồng bộ thời gian

Sau khi phát gói mã hóa, Node *không* coi như đã xong mà **chờ một gói xác nhận (ACK)** từ Gateway. Cơ chế ACK biến liên kết LoRa một chiều thành một *bắt tay hai chiều*, và đây là nền tảng cho ba năng lực quan trọng: xác nhận độ tin cậy giao gói, đo lường chất lượng liên kết, và đồng bộ đồng hồ — tất cả đều do Node thực hiện, đúng tinh thần edge‑first.

**Cấu trúc và quy trình ACK.** Gói ACK (`ack_packet_t`) là một khung ngắn, không mã hóa nhưng có **CRC8** để chống lỗi bit, chứa: trạng thái xử lý của Gateway, **RSSI và SNR mà Gateway đo được trên đường lên** (`ul_rssi`, `ul_snr`), và **mốc thời gian Unix (epoch)** hiện tại của Gateway. Hàm `send_with_ack(..., int max_retries)` quản lý toàn bộ: phát gói, chuyển LoRa sang chế độ thu, chờ ACK trong `NODE_ACK_TIMEOUT_MS` (mặc định 800 ms). Nếu nhận được ACK hợp lệ (CRC đúng), chu kỳ thành công; nếu hết thời gian, Node thử lại tối đa `max_retries` lần. Tổng thời gian (gửi + chờ + vài lần thử) được giữ trong ngân sách 3–4 giây bằng cách chọn timeout nhỏ và số lần thử ít.

**Đo RTT (Round‑Trip Time).** Node ghi mốc thời gian (bằng `esp_timer`, độ phân giải µs) ngay trước khi phát và ngay khi nhận ACK (thời điểm DIO0 báo RxDone). Hiệu hai mốc là RTT — độ trễ khứ hồi gồm: airtime gói lên + thời gian Gateway xử lý/giải mã + airtime ACK xuống. RTT là chỉ số sức khỏe liên kết rất giàu thông tin: RTT tăng dần báo hiệu liên kết suy yếu hoặc Gateway quá tải. Thực nghiệm đo được RTT ~705 ms ở cự ly gần (Chương 5), phần lớn là airtime của hai gói ở SF9.

**Ước lượng khoảng cách từ RSSI.** Từ RSSI của gói ACK (mà bộ thu của Node đo được), Node ước lượng khoảng cách tới Gateway bằng **mô hình suy hao đường truyền log‑distance**: $RSSI = RSSI_{1m} - 10\,n\,\log_{10}(d)$, suy ra $d = 10^{(RSSI_{1m} - RSSI)/(10 n)}$, với $RSSI_{1m}$ là RSSI tham chiếu ở 1 m và $n$ là hệ số suy hao môi trường. Trong quá trình phát triển từng xảy ra lỗi "30 cm hiển thị 12.9 m" do dùng tham số mặc định không hiệu chỉnh; giải pháp là đưa phép tính khoảng cách lên *công cụ* với khả năng **hiệu chỉnh** ($RSSI_{1m}$ và $n$ chỉnh được, kèm nút "Calibrate@here" lấy mẫu tại chỗ) và **làm mượt RSSI bằng EMA** trước khi quy đổi. Việc tách phần hiệu chỉnh ra công cụ cho phép điều chỉnh theo môi trường thực mà không nạp lại firmware — một quyết định thực dụng.

**Đồng bộ thời gian thực qua ACK.** Node không có RTC chính xác và có thể reset liên tục (deep sleep), nên không tự biết thời gian thực. Giải pháp tinh tế: Gateway (có đồng bộ SNTP qua Internet) nhúng epoch hiện tại vào *mỗi* gói ACK. Khi nhận ACK, Node lấy epoch đó làm `s_epoch_base` và ghi lại mốc `esp_timer` tương ứng; sau này, thời gian thực tại bất kỳ thời điểm nào được tái dựng bằng `epoch_base + (now - timer_at_sync)`. Nhờ vậy, **các bản ghi lưu đệm khi mất kết nối vẫn có timestamp thực** (xem 4.3.7) — điều kiện tiên quyết để dữ liệu offline có giá trị khi gửi lại sau này. Vì `s_epoch_base` nằm trong RTC RAM, đồng hồ logic này sống sót qua deep sleep.

```plantuml
@startuml
title Hình 4.19 - Bắt tay ACK: RTT, khoảng cách, đồng bộ giờ
skinparam backgroundColor #0f1419
skinparam DefaultFontColor white
skinparam sequence { ArrowColor #80d8ff LifeLineBorderColor #4fc3f7 ParticipantBackgroundColor #1b212b ParticipantFontColor white }
participant Node
participant Gateway
Node -> Node : t0 = esp_timer (trước phát)
Node -> Gateway : Gói mã hóa (uplink)
Gateway -> Gateway : Giải mã + xác thực + đo RSSI/SNR
Gateway -> Node : ACK {ul_rssi, ul_snr, epoch}
Node -> Node : t1 = esp_timer (nhận ACK)
Node -> Node : RTT = t1 - t0
Node -> Node : d = 10^((RSSI1m - RSSI)/(10n))
Node -> Node : epoch_base = epoch (đồng bộ giờ)
@enduml
```

```latex
\begin{table}[h]
\centering
\caption{Thông tin khai thác từ cơ chế ACK}
\label{tab:ack}
\begin{tabular}{|p{3.0cm}|p{4.4cm}|p{4.6cm}|}
\hline
\textbf{Đại lượng} & \textbf{Nguồn} & \textbf{Công thức/Ý nghĩa} \\ \hline
RTT & esp\_timer trước/sau & $t_1-t_0$; sức khỏe liên kết \\ \hline
Khoảng cách & RSSI gói ACK & $d=10^{(RSSI_{1m}-RSSI)/(10n)}$ \\ \hline
RSSI/SNR uplink & Trường trong ACK & Chất lượng chiều lên (Gateway đo) \\ \hline
Đồng bộ giờ & epoch trong ACK & $epoch\_base$ (RTC RAM) cho timestamp offline \\ \hline
PDR & ack\_total/tx\_total & Tỉ lệ giao gói thành công \\ \hline
\end{tabular}
\end{table}
```

> **Hình 4.20** — *(Chèn ảnh)* Ảnh chụp EdgeProfiler hiển thị RTT, RSSI/SNR, khoảng cách ước lượng và nút Calibrate; kèm ảnh log thể hiện một lần đồng bộ epoch từ ACK.

---

*(Hết Phần 3a — mục 4.3.1–4.3.5. Phần 3b tiếp tục: 4.3.6 Quản lý năng lượng hybrid sleep, 4.3.7 Store‑and‑forward, 4.3.8 Watchdog, 4.3.9 Profiling FreeRTOS & self‑telemetry. Mỗi mục ≥800 từ.)*
