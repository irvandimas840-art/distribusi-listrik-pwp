#include <ModbusMaster.h>
#include <WiFi.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>

#define RX_PIN 17
#define TX_PIN 16

const char* ssid           = "PLTS";
const char* password       = "Plts@2025";
const char* mqtt_server    = "192.168.12.226";
const int   mqtt_port      = 1883;
const char* mqtt_topic     = "pwp-distribusilistrik";
const char* mqtt_client_id = "ESP32-PowerMeter";

const unsigned long INTERVAL = 1000; // Dinaikkan ke 1 detik agar ESP32 & RS485 tidak overload
unsigned long lastSend = 0;

ModbusMaster node;
WiFiClient   espClient;
PubSubClient mqtt(espClient);

// ================== KONVERSI FLOAT ==================
float convertToFloat(uint16_t reg1, uint16_t reg2) {
  union { uint32_t combined; float f; } data;
  data.combined = (uint32_t)reg1 << 16 | reg2;
  return data.f;
}

// ================== WIFI ==================
void setupWiFi() {
  WiFi.begin(ssid, password);
  Serial.print("Connecting WiFi");
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\nWiFi Connected! IP: " + WiFi.localIP().toString());
}

// ================== MQTT ==================
void reconnectMQTT() {
  while (!mqtt.connected()) {
    Serial.print("Connecting MQTT...");
    if (mqtt.connect(mqtt_client_id)) {
      Serial.println("Connected!");
    } else {
      Serial.printf("Gagal, rc=%d. Retry 5s...\n", mqtt.state());
      delay(5000);
    }
  }
}

// ================== SETUP ==================
void setup() {
  Serial.begin(115200);
  Serial2.begin(9600, SERIAL_8N1, RX_PIN, TX_PIN);
  node.begin(1, Serial2); 

  setupWiFi();

  mqtt.setServer(mqtt_server, mqtt_port);
  mqtt.setBufferSize(512);

  Serial.println("=== START MONITORING ===");
}

// ================== LOOP ==================
void loop() {
  if (!mqtt.connected()) reconnectMQTT();
  mqtt.loop();

  unsigned long now = millis();
  if (now - lastSend < INTERVAL) return; 
  lastSend = now;

  float V1=0, V2=0, V3=0;
  float V12=0, V23=0, V31=0;
  float I1=0, I2=0, I3=0;
  float kW=0, kVAR=0, pf=0;
  float kwh_total=0; 
  uint8_t result;

  // 1. Baca Tegangan LN (0x00)
  result = node.readInputRegisters(0x00, 6);
  if (result == node.ku8MBSuccess) {
    V1 = convertToFloat(node.getResponseBuffer(0), node.getResponseBuffer(1));
    V2 = convertToFloat(node.getResponseBuffer(2), node.getResponseBuffer(3));
    V3 = convertToFloat(node.getResponseBuffer(4), node.getResponseBuffer(5));
  }
  delay(50); // Memberikan nafas/jeda transmisi pada chip RS485

  // 2. Baca Tegangan LL (0x08)
  result = node.readInputRegisters(0x08, 6);
  if (result == node.ku8MBSuccess) {
    V12 = convertToFloat(node.getResponseBuffer(0), node.getResponseBuffer(1));
    V23 = convertToFloat(node.getResponseBuffer(2), node.getResponseBuffer(3));
    V31 = convertToFloat(node.getResponseBuffer(4), node.getResponseBuffer(5));
  }
  delay(50);

  // 3. Baca Arus (0x10)
  result = node.readInputRegisters(0x10, 6);
  if (result == node.ku8MBSuccess) {
    I1 = convertToFloat(node.getResponseBuffer(0), node.getResponseBuffer(1));
    I2 = convertToFloat(node.getResponseBuffer(2), node.getResponseBuffer(3));
    I3 = convertToFloat(node.getResponseBuffer(4), node.getResponseBuffer(5));
  }
  delay(50);

  // 4. Baca Total Active Power kW (0x2A)
  result = node.readInputRegisters(0x2A, 2);
  if (result == node.ku8MBSuccess) {
    kW = convertToFloat(node.getResponseBuffer(0), node.getResponseBuffer(1));
  }
  delay(50);

  // 5. Baca Total Reactive Power kVAR (0x2E)
  result = node.readInputRegisters(0x2E, 2);
  if (result == node.ku8MBSuccess) {
    kVAR = convertToFloat(node.getResponseBuffer(0), node.getResponseBuffer(1));
  }
  delay(50);

  // 6. Baca Total Power Factor PF (0x36)
  result = node.readInputRegisters(0x36, 2);
  if (result == node.ku8MBSuccess) {
    pf = convertToFloat(node.getResponseBuffer(0), node.getResponseBuffer(1));
  }
  delay(50);

  // 7. Baca Total Active Energy kWh (Alamat MFM383A resmi: 0x3C atau 60 desimal untuk Active Energy Total)
  // Catatan: Jika 0x3C masih 0, coba ganti alamatnya ke 0x4C (76) sesuai versi firmware hardware Anda.
  result = node.readInputRegisters(0x3C, 2);
  if (result == node.ku8MBSuccess) {
    kwh_total = convertToFloat(node.getResponseBuffer(0), node.getResponseBuffer(1));
  }

  // ================== KIRIM JSON via MQTT ==================
  JsonDocument doc;
  doc["v1n"]  = V1;   doc["v2n"]  = V2;   doc["v3n"]  = V3;
  doc["v12"]  = V12;  doc["v23"]  = V23;  doc["v31"]  = V31;
  doc["i1"]   = I1;   doc["i2"]   = I2;   doc["i3"]   = I3;
  doc["kw"]   = kW;
  doc["kvar"] = kVAR;
  doc["pf"]   = pf;
  doc["kwh"]  = kwh_total;

  char payload[512];
  serializeJson(doc, payload);

  mqtt.publish(mqtt_topic, payload);
  Serial.println("Published: " + String(payload));
}
