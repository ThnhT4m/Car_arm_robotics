#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>
#include <Wire.h>
#include <Adafruit_PWMServoDriver.h>

/* ================= WIFI ================= */
#define WIFI_NAME     "DuongCheese"
#define WIFI_PASSWORD "dchi1234@"

/* ================= MQTT ================= */
const char* mqtt_server = "e03e50c703dd4f4087e72faade63e485.s1.eu.hivemq.cloud";
const int   mqtt_port   = 8883;
const char* mqtt_user   = "Arm222";
const char* mqtt_pass   = "Abc@1234";
const char* topic_sub   = "arm1/gesture_last";

/* ================= I2C ================= */
#define SDA_PIN 21
#define SCL_PIN 22

/* ================= PCA9685 ================= */
Adafruit_PWMServoDriver pwm(0x40);

/* ================= SERVO CHANNEL ================= */
#define SERVO_NANG  0   // nâng / hạ cần
#define SERVO_HA    1
#define SERVO_CLAW  2
#define SERVO_BASE  3

#define SERVO_MIN 150
#define SERVO_MAX 600

/* ===== SERVO ANGLES (THEO TEST THỰC TẾ) ===== */
// CÀNG
#define CLAW_OPEN_ANGLE    0
#define CLAW_CLOSE_ANGLE  80

// XOAY ĐẾ
#define BASE_RIGHT_ANGLE   0
#define BASE_LEFT_ANGLE   90
#define BASE_MID_ANGLE    45

// NÂNG / HẠ CẦN (KÊNH 0)
#define ARM_UP_ANGLE       0
#define ARM_DOWN_ANGLE   145

/* ================= MOTOR L298 ================= */
#define IN1_PHAI 33
#define IN2_PHAI 32
#define IN3_TRAI 25
#define IN4_TRAI 27

/* ================= MQTT ================= */
WiFiClientSecure espClient;
PubSubClient client(espClient);

/* ================= STATE ================= */
String currentGesture = "";
String lastGesture = "";

bool actionRunning = false;
unsigned long actionStart = 0;
unsigned long actionDuration = 0;

/* ================= SERVO CORE ================= */
void setServo(uint8_t ch, int angle) {
  angle = constrain(angle, 0, 180);
  int pulse = map(angle, 0, 180, SERVO_MIN, SERVO_MAX);
  pwm.setPWM(ch, 0, pulse);
}

/* ================= MOTOR ================= */
void car_stop() {
  digitalWrite(IN1_PHAI, LOW);
  digitalWrite(IN2_PHAI, LOW);
  digitalWrite(IN3_TRAI, LOW);
  digitalWrite(IN4_TRAI, LOW);
}

void car_forward() {
  digitalWrite(IN1_PHAI, LOW);
  digitalWrite(IN2_PHAI, HIGH);
  digitalWrite(IN3_TRAI, LOW);
  digitalWrite(IN4_TRAI, HIGH);
}

void car_backward() {
  digitalWrite(IN1_PHAI, HIGH);
  digitalWrite(IN2_PHAI, LOW);
  digitalWrite(IN3_TRAI, HIGH);
  digitalWrite(IN4_TRAI, LOW);
}

void car_left() {
  digitalWrite(IN1_PHAI, LOW);
  digitalWrite(IN2_PHAI, HIGH);
  digitalWrite(IN3_TRAI, LOW);
  digitalWrite(IN4_TRAI, LOW);
}

void car_right() {
  digitalWrite(IN1_PHAI, LOW);
  digitalWrite(IN2_PHAI, LOW);
  digitalWrite(IN3_TRAI, LOW);
  digitalWrite(IN4_TRAI, HIGH);
}

/* ================= FSM ================= */
void startAction(unsigned long duration) {
  actionRunning = true;
  actionStart = millis();
  actionDuration = duration;
}

void updateFSM() {
  if (!actionRunning) return;

  if (millis() - actionStart >= actionDuration) {
    car_stop();
    actionRunning = false;
    Serial.println("ACTION END");
  }
}

/* ================= GESTURE LOGIC ================= */
void processGesture() {
  if (actionRunning) return;
  if (currentGesture == "" || currentGesture == lastGesture) return;

  lastGesture = currentGesture;
  Serial.println("PROCESS: " + currentGesture);

  // ✋ open_hand → chạy tới + mở càng
  if (currentGesture == "open_hand") {
    car_forward();
    setServo(SERVO_CLAW, CLAW_OPEN_ANGLE);
    startAction(700);
  }

  // ✊ fist → đóng càng
  else if (currentGesture == "fist") {
    setServo(SERVO_CLAW, CLAW_CLOSE_ANGLE);
  }

  // 👈 point_left → chạy trái + xoay cần trái
  else if (currentGesture == "point_left") {
    car_left();
    setServo(SERVO_BASE, BASE_LEFT_ANGLE);
    startAction(700);
  }

  // 👉 point_right → chạy phải + xoay cần phải
  else if (currentGesture == "point_right") {
    car_right();
    setServo(SERVO_BASE, BASE_RIGHT_ANGLE);
    startAction(700);
  }

  // 👇 open_hand_palm_down → chạy lùi
  else if (currentGesture == "open_hand_palm_down") {
    car_backward();
    startAction(700);
  }

  // // 🤘 rock_gesture → NÂNG CẦN LÊN
  // else if (currentGesture == "rock_gesture") {
  //   setServo(SERVO_NANG, ARM_UP_ANGLE);
  // }

  // // 🖖 vulcan_salute → HẠ CẦN XUỐNG
  // else if (currentGesture == "vulcan_salute") {
  //   setServo(SERVO_NANG, ARM_DOWN_ANGLE);
  // }
}

/* ================= MQTT ================= */
void callback(char* topic, byte* payload, unsigned int length) {
  StaticJsonDocument<64> doc;
  if (deserializeJson(doc, payload, length)) return;

  const char* g = doc["gesture"];
  if (!g) return;

  currentGesture = String(g);
  Serial.println("Gesture recv: " + currentGesture);
}

void reconnectMQTT() {
  while (!client.connected()) {
    if (client.connect("ESP32_ARM", mqtt_user, mqtt_pass)) {
      client.subscribe(topic_sub);
      Serial.println("MQTT connected");
    } else {
      delay(2000);
    }
  }
}

/* ================= SETUP ================= */
void setup() {
  Serial.begin(115200);

  pinMode(IN1_PHAI, OUTPUT);
  pinMode(IN2_PHAI, OUTPUT);
  pinMode(IN3_TRAI, OUTPUT);
  pinMode(IN4_TRAI, OUTPUT);
  car_stop();

  Wire.begin(SDA_PIN, SCL_PIN);
  Wire.setClock(100000);

  pwm.begin();
  pwm.setPWMFreq(50);

  // 🔒 trạng thái an toàn ban đầu
  setServo(SERVO_CLAW, CLAW_CLOSE_ANGLE);
  setServo(SERVO_BASE, BASE_MID_ANGLE);
  setServo(SERVO_NANG, ARM_UP_ANGLE);

  WiFi.begin(WIFI_NAME, WIFI_PASSWORD);
  while (WiFi.status() != WL_CONNECTED) delay(500);
  Serial.println("WiFi OK");

  espClient.setInsecure();
  client.setServer(mqtt_server, mqtt_port);
  client.setCallback(callback);
}

/* ================= LOOP ================= */
void loop() {
  if (!client.connected()) reconnectMQTT();
  client.loop();

  processGesture();
  updateFSM();
}
