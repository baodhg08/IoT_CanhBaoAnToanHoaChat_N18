#include "DHTesp.h"
#include <WiFi.h>
#include <PubSubClient.h>
#include <WiFiClientSecure.h>
#include <string.h>

// ---- Wi-Fi mô phỏng của Wokwi ----
const char* WIFI_SSID = "Wokwi-GUEST";
const char* WIFI_PASS = "";
const int WIFI_CHANNEL = 6;

// ---- CẤU HÌNH MQTT BẢO MẬT (HiveMQ Cloud, TLS) ----
const char* MQTT_BROKER = "487ff5f4be0944f28e675bef938208c7.s1.eu.hivemq.cloud";
const int MQTT_PORT = 8883;
const char* MQTT_CLIENT_ID = "ESP32_BaoNguyen_Wokwi_20260925_01";
const char* MQTT_USER = "sv_nhom18";
const char* MQTT_PASS = "matkhau123";

// ---- Topic ----
const char* TOPIC_DATA        = "iot/labhoachat/data";
const char* TOPIC_STATUS      = "iot/labhoachat/status";
const char* TOPIC_CMD_SILENCE = "iot/labhoachat/cmd/silence";
const char* TOPIC_CMD_RELAY   = "iot/labhoachat/cmd/relay";

// ---- KHAI BÁO CHÂN CẮM ----
const int DHT_PIN = 14;
const int GAS_PIN = 34;      // AOUT của cảm biến khí MQ-2 (ADC1, chỉ đọc)
const int LED_PIN = 33;
const int LED_BLUE_PIN = 26;
const int BUZZER_PIN = 25;
const int RELAY_PIN = 27;

const float TEMP_THRESHOLD = 35.0;

// Ngưỡng NGUY HIỂM theo giá trị ADC (0-4095) của cảm biến khí.
// Hiệu chỉnh: đo giá trị ADC tại mức ppm mong muốn rồi điền vào đây.
// Giá trị này được gửi kèm lên MQTT (trường "thr") để Node-RED tự suy ra ngưỡng CHÚ Ý.
const int GAS_THRESHOLD = 2000;
const int GAS_SAMPLES = 8;   // lấy trung bình 8 mẫu để giảm nhiễu

DHTesp dhtSensor;
WiFiClientSecure espClient;
PubSubClient mqttClient(espClient);

bool silenced = false;
bool manualRelay = false;

unsigned long lastSensorRead = 0;
unsigned long lastMQTTReconnect = 0;
const unsigned long READ_INTERVAL = 2000;
bool mqttDisconnectReported = false;
bool mqttHasConnected = false;
bool mqttConnectAttempted = false;

int readGas() {
  long sum = 0;
  for (int i = 0; i < GAS_SAMPLES; i++) {
    sum += analogRead(GAS_PIN);
    delay(2);
  }
  return (int)(sum / GAS_SAMPLES);
}

void mqttCallback(char* topic, byte* payload, unsigned int length) {
  char message[32];
  const unsigned int messageLength = min(length, (unsigned int)(sizeof(message) - 1));
  memcpy(message, payload, messageLength);
  message[messageLength] = '\0';

  // Cắt khoảng trắng / ký tự xuống dòng ở cuối chuỗi (tương đương trim)
  for (int i = messageLength - 1; i >= 0; i--) {
    if (message[i] == '\r' || message[i] == '\n' || message[i] == ' ') {
      message[i] = '\0';
    } else {
      break;
    }
  }

  Serial.print("MQTT nhận lệnh [");
  Serial.print(topic);
  Serial.print("]: ");
  Serial.println(message);

  if (strcmp(topic, TOPIC_CMD_SILENCE) == 0 && strcmp(message, "1") == 0) {
    silenced = true;
    noTone(BUZZER_PIN);   // tắt còi ngay, không chờ vòng đọc cảm biến kế tiếp
    Serial.println("Đã tắt còi tạm thời qua MQTT.");
  }

  if (strcmp(topic, TOPIC_CMD_RELAY) == 0) {
    // Quy ước: 1/ON = bật relay, 0/OFF = tắt relay
    if (strcmp(message, "1") == 0 || strcmp(message, "ON") == 0) {
      manualRelay = true;
    } else if (strcmp(message, "0") == 0 || strcmp(message, "OFF") == 0) {
      manualRelay = false;
    } else {
      Serial.println("Lệnh relay không hợp lệ. Dùng 1/ON hoặc 0/OFF.");
      return;
    }
    Serial.println(manualRelay ? "Bật Relay thủ công." : "Tắt Relay thủ công.");
  }
}

void connectWiFi() {
  Serial.println("Đang kết nối Wi-Fi...");
  WiFi.begin(WIFI_SSID, WIFI_PASS, WIFI_CHANNEL);
  unsigned long startedAt = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - startedAt < 15000) {
    delay(500);
    Serial.print(".");
  }
  if (WiFi.status() == WL_CONNECTED) {
    Serial.print("\nWi-Fi đã kết nối, IP: ");
    Serial.println(WiFi.localIP());
  } else {
    Serial.println("\nWi-Fi kết nối thất bại.");
  }
}

void reconnectMQTT() {
  if (!mqttConnectAttempted || millis() - lastMQTTReconnect > 5000) {
    mqttConnectAttempted = true;
    lastMQTTReconnect = millis();
    Serial.println("Đang thử kết nối MQTT Broker...");
    IPAddress brokerAddress;
    if (!WiFi.hostByName(MQTT_BROKER, brokerAddress)) {
      Serial.println("Không phân giải được DNS broker.");
      return;
    }
    Serial.print("Broker IP: ");
    Serial.println(brokerAddress);

    // Kết nối kèm Username/Password và Last Will: nếu ESP32 rớt đột ngột, broker tự đăng "offline" lên topic status
    if (mqttClient.connect(MQTT_CLIENT_ID, MQTT_USER, MQTT_PASS, TOPIC_STATUS, 0, true, "offline")) {
      mqttHasConnected = true;
      mqttDisconnectReported = false;
      Serial.println("Kết nối MQTT thành công (Đã xác thực)!");
      bool subscribed = mqttClient.subscribe(TOPIC_CMD_SILENCE);
      subscribed = mqttClient.subscribe(TOPIC_CMD_RELAY) && subscribed;
      Serial.println(subscribed ? "Đã đăng ký topic điều khiển." : "Đăng ký topic điều khiển thất bại.");
      mqttClient.publish(TOPIC_STATUS, "online", true);
    } else {
      if (mqttHasConnected) {
        Serial.print("Lỗi MQTT sau khi đã kết nối, mã lỗi: ");
      } else {
        Serial.print("Chưa kết nối MQTT, mã lỗi: ");
      }
      Serial.println(mqttClient.state());
      Serial.println("Mã -4: timeout; -3: mất kết nối; -2: kết nối thất bại; 4: sai tài khoản; 5: không được cấp quyền.");
    }
  }
}

void setup() {
  Serial.begin(115200);
  dhtSensor.setup(DHT_PIN, DHTesp::DHT22);

  analogSetPinAttenuation(GAS_PIN, ADC_11db);   // đo được tới ~3.3V
  pinMode(GAS_PIN, INPUT);
  pinMode(LED_PIN, OUTPUT);
  pinMode(LED_BLUE_PIN, OUTPUT);
  pinMode(BUZZER_PIN, OUTPUT);
  pinMode(RELAY_PIN, OUTPUT);

  connectWiFi();
  espClient.setInsecure();
  espClient.setHandshakeTimeout(30);
  espClient.setTimeout(15000);
  mqttClient.setServer(MQTT_BROKER, MQTT_PORT);
  mqttClient.setCallback(mqttCallback);
  mqttClient.setBufferSize(1024);
  mqttClient.setKeepAlive(15);
  mqttClient.setSocketTimeout(15);
  reconnectMQTT();
}

void loop() {
  if (WiFi.status() != WL_CONNECTED) {
    if (mqttClient.connected()) {
      mqttClient.disconnect();
    }
    connectWiFi();
  }

  if (WiFi.status() == WL_CONNECTED && !mqttClient.connected()) {
    if (!mqttDisconnectReported) {
      Serial.print("MQTT đã mất kết nối, mã lỗi: ");
      Serial.println(mqttClient.state());
      mqttDisconnectReported = true;
    }
    reconnectMQTT();
  } else {
    mqttDisconnectReported = false;
  }
  mqttClient.loop();

  if (millis() - lastSensorRead >= READ_INTERVAL) {
    lastSensorRead = millis();

    TempAndHumidity data = dhtSensor.getTempAndHumidity();
    int gasValue = readGas();

    // Lỗi DHT22 không được làm tê liệt cảnh báo khí: vẫn giám sát khí và điều khiển thiết bị
    bool tempOk = !isnan(data.temperature);
    float temp = tempOk ? data.temperature : 0.0;

    if (tempOk) {
      Serial.print("Nhiệt độ: ");
      Serial.print(temp, 1);
      Serial.print("°C | Khí Gas: ");
      Serial.println(gasValue);
    } else {
      Serial.print("Lỗi đọc DHT22 (vẫn giám sát khí) | Khí Gas: ");
      Serial.println(gasValue);
    }

    bool alarmActive = (gasValue > GAS_THRESHOLD) || (tempOk && temp > TEMP_THRESHOLD);
    if (!alarmActive) silenced = false;

    // Chỉ gửi khi có đủ dữ liệu; thiếu dữ liệu -> Node-RED sẽ báo "mất dữ liệu / lỗi cảm biến" sau 15 giây
    if (mqttClient.connected() && tempOk) {
      String payload = "{\"temp\":" + String(temp, 1) + ",\"gas\":" + String(gasValue) +
                       ",\"thr\":" + String(GAS_THRESHOLD) + ",\"alarm\":" + String(alarmActive ? "1" : "0") + "}";
      bool published = mqttClient.publish(TOPIC_DATA, payload.c_str(), true);
      Serial.println(published ? "Đã gửi dữ liệu MQTT." : "Gửi dữ liệu MQTT thất bại.");
    }

    // Ưu tiên an toàn: vượt ngưỡng thì quạt luôn bật; lệnh từ xa chỉ bật thêm
    bool relayOn = alarmActive || manualRelay;

    if (alarmActive) {
      digitalWrite(LED_PIN, HIGH);
      if (!silenced) {
        tone(BUZZER_PIN, 2000);
      } else {
        noTone(BUZZER_PIN);
      }
    } else {
      digitalWrite(LED_PIN, LOW);
      noTone(BUZZER_PIN);
    }

    digitalWrite(RELAY_PIN, relayOn ? HIGH : LOW);
    digitalWrite(LED_BLUE_PIN, relayOn ? HIGH : LOW);
  }
}
