# Hệ thống cảnh báo an toàn hóa chất (IoT 4 tầng – mô phỏng)

Đồ án môn Internet vạn vật – Trường ĐH Công Thương TP.HCM, Khoa CNTT.

- **Sinh viên:** Dương Huỳnh Gia Bảo (2033230026), Phạm Hoàng Nguyên (2033230203) – Lớp 14DHBM03
- **GVHD:** ThS. Võ Hoàng Hải

## Kiến trúc
| Tầng | Thành phần |
|---|---|
| 01 Device | ESP32 (Wokwi), cảm biến khí MQ-2, DHT22, LED, buzzer, relay (quạt hút) |
| 02 Network | Wi-Fi, MQTT qua TLS (HiveMQ Cloud, cổng 8883) |
| 03 Middleware | Node-RED: state machine 3 mức, watchdog, log, nhắc lại sự cố |
| 04 Application | Telegram Bot (cảnh báo + điều khiển), Dashboard web `/dashboard` |

## Cấu trúc thư mục
- `labhoachat.ino` – firmware ESP32 (đổi tên cho đúng file thật)
- `diagram.json` – mạch mô phỏng Wokwi
- `libraries.txt` – thư viện: DHT sensor library for ESPx, PubSubClient
- `wokwi.toml` – cấu hình Wokwi
- `nodered/flow_canhbao.json` – flow Node-RED (nếu có)

## Cách chạy mô phỏng
1. Cài VS Code + extension **Wokwi Simulator** và **Arduino CLI**.
2. Mở thư mục chứa `diagram.json`, biên dịch sketch (tạo thư mục `build/`).
3. Nhấn Play trong Wokwi. Kéo thanh **GAS (PPM)** của cảm biến để mô phỏng nồng độ khí.

## Cấu hình MQTT
Topic: `iot/labhoachat/data` (uplink, JSON), `iot/labhoachat/status`,
`iot/labhoachat/cmd/relay` (1/ON, 0/OFF), `iot/labhoachat/cmd/silence` (1).
Tài khoản broker không công khai trong repo (xem `MQTT_USER`, `MQTT_PASS` trong file `.ino`).

## Node-RED
Import `nodered/flow_canhbao.json`, đặt biến môi trường `CHAT_ID` của tab,
chọn broker HiveMQ Cloud và Telegram bot, Deploy. Dashboard: `http://127.0.0.1:1880/dashboard`.
