// Medidor de humedad de café (Pergamino y Verde) -> Solo MQTT Mosquitto
// Conexión: VCC -> 3V3, GND -> GND, AOUT -> GPIO32 o GPIO34, BUZZER -> GPIO33

#include <WiFi.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>
#include <Preferences.h>

// ==========================================
// CONFIGURACIÓN WIFI Y MOSQUITTO
// ==========================================
const char* ssid          = "InternetDelPropietario";
const char* password      = "PaswordInternetDelPropietario";

const char* mqtt_broker   = "kcweb-34-26-188-108.run.pinggy-free.link";
const int   mqtt_port     = 35439;
;
const char* mqtt_user     = "";
const char* mqtt_pass     = "";

const char* topic_datos   = "cafe_12345/medidor/datos";
const char* topic_cmd     = "cafe_12345/medidor/comando";

// ==========================================
// CONFIGURACIÓN DEL MEDIDOR DE CAFÉ Y BUZZER
// ==========================================
const int SENSOR_PIN = 32; // Cambia a 34 si conectaste AOUT al GPIO 34
const int BUZZER_PIN = 25; // Pin del Buzzer (positivo + al GPIO 33, negativo - a GND)
const int SAMPLES = 64;
const int MAXP = 8;
const unsigned long INTERVAL = 2000;

// Rango de humedad objetivo (10% a 12% para almacenamiento óptimo)
const float HUM_OBJETIVO_MIN = 10.0;
const float HUM_OBJETIVO_MAX = 12.0;

struct Pt  { int raw; float pct; };
struct Cal { int n; Pt p[MAXP]; };

Preferences prefs;
Cal cal[2]; // 0 = pergamino, 1 = verde
int cur = 0;
int lastRaw = 0;
float lastHum = 0.0;
int lastState = 1;
unsigned long lastRead = 0;
unsigned long lastMqttTry = 0;

WiFiClient espClient;
PubSubClient mqtt_client(espClient);

// ==========================================
// FUNCIÓN DE CONTROL DEL BUZZER (3.3V FIJOS EN GPIO 33)
// ==========================================
void pitar(int veces, int duracionMs) {
  for (int i = 0; i < veces; i++) {
    digitalWrite(BUZZER_PIN, HIGH); // 3.3V continuos
    delay(duracionMs);
    digitalWrite(BUZZER_PIN, LOW);  // 0V
    if (i < veces - 1) delay(300);
  }
}

// ==========================================
// LECTURA Y CALIBRACIÓN
// ==========================================
int readRaw() {
  int v[SAMPLES];
  for (int i = 0; i < SAMPLES; i++) { v[i] = analogRead(SENSOR_PIN); delayMicroseconds(300); }
  for (int i = 1; i < SAMPLES; i++) {
    int k = v[i], j = i - 1;
    while (j >= 0 && v[j] > k) { v[j + 1] = v[j]; j--; }
    v[j + 1] = k;
  }
  long sum = 0;
  for (int i = SAMPLES / 4; i < SAMPLES * 3 / 4; i++) sum += v[i];
  return sum / (SAMPLES / 2);
}

void saveCal(int t) { prefs.putBytes(t == 0 ? "c0" : "c1", &cal[t], sizeof(Cal)); }

void sortCal(Cal &c) {
  for (int i = 1; i < c.n; i++) {
    Pt k = c.p[i]; int j = i - 1;
    while (j >= 0 && c.p[j].raw > k.raw) { c.p[j + 1] = c.p[j]; j--; }
    c.p[j + 1] = k;
  }
}

int humidity(const Cal &c, int raw, float &out) {
  if (c.n < 2) return 1;
  for (int i = 0; i < c.n - 1; i++)
    if (c.p[i + 1].pct > c.p[i].pct) return 2;
  int span = c.p[c.n - 1].raw - c.p[0].raw;
  int margin = max(50, span / 10);
  if (raw < c.p[0].raw - margin) return 3;
  if (raw > c.p[c.n - 1].raw + margin) return 4;
  int i = 0;
  while (i < c.n - 2 && raw > c.p[i + 1].raw) i++;
  Pt a = c.p[i], b = c.p[i + 1];
  float h = a.pct + (raw - a.raw) * (b.pct - a.pct) / (float)(b.raw - a.raw);
  out = constrain(h, 0.0f, 40.0f);
  return 0;
}

void addPoint(float pct) {
  Cal &c = cal[cur];
  for (int i = 0; i < c.n; i++) {
    if (abs(c.p[i].raw - lastRaw) <= 5) { c.p[i].pct = pct; saveCal(cur); return; }
  }
  if (c.n >= MAXP) return;
  c.p[c.n++] = { lastRaw, pct };
  sortCal(c);
  saveCal(cur);
}

void delPoint(int idx) {
  Cal &c = cal[cur];
  if (idx < 1 || idx > c.n) return;
  for (int i = idx - 1; i < c.n - 1; i++) c.p[i] = c.p[i + 1];
  c.n--;
  saveCal(cur);
}

void publishStatus() {
  if (!mqtt_client.connected()) return;
  StaticJsonDocument<512> doc;
  String estadoStr = (lastState == 0) ? "OK" : (lastState == 1 ? "NA" : lastState == 2 ? "BAD" : lastState == 3 ? "LOW" : "HIGH");
  
  doc["tipo"]   = (cur == 0) ? "PERG" : "VERDE";
  doc["raw"]    = lastRaw;
  doc["estado"] = estadoStr;
  
  if (lastState == 0) doc["humedad"] = serialized(String(lastHum, 1));
  else doc["humedad"] = nullptr;

  JsonArray arr = doc.createNestedArray("cal");
  for (int i = 0; i < cal[cur].n; i++) {
    JsonObject pt = arr.createNestedObject();
    pt["raw"] = cal[cur].p[i].raw;
    pt["pct"] = serialized(String(cal[cur].p[i].pct, 1));
  }

  String output;
  serializeJson(doc, output);
  mqtt_client.publish(topic_datos, output.c_str());
}

void handleCommand(String cmd) {
  cmd.trim();
  if (cmd == "TYPE:PERG")       { cur = 0; prefs.putInt("type", cur); }
  else if (cmd == "TYPE:VERDE") { cur = 1; prefs.putInt("type", cur); }
  else if (cmd.startsWith("ADD:")) {
    float p = cmd.substring(4).toFloat();
    if (p >= 1 && p <= 40) addPoint(p);
  }
  else if (cmd.startsWith("DEL:")) delPoint(cmd.substring(4).toInt());
  else if (cmd == "CLEAR")         { cal[cur].n = 0; saveCal(cur); }
  
  lastState = humidity(cal[cur], lastRaw, lastHum);
  publishStatus();
}

// ==========================================
// CONEXIÓN WIFI Y MOSQUITTO
// ==========================================


void connectToWiFi() {
  WiFi.begin(ssid, password);
  Serial.print("Conectando a WiFi");
  while (WiFi.status() != WL_CONNECTED) { delay(500); Serial.print("."); }
  Serial.println("\nWiFi Conectado. IP: " + WiFi.localIP().toString());
}

void mqttCallback(char* topic, byte* payload, unsigned int length) {
  String cmd = "";
  for (unsigned int i = 0; i < length; i++) cmd += (char)payload[i];
  Serial.println("Comando MQTT recibido: " + cmd);
  handleCommand(cmd);
}

void reconnectMQTT() {
  String client_id = "esp32-cafe-" + String(WiFi.macAddress());
  Serial.print("Conectando a Mosquitto...");
  bool ok = (String(mqtt_user) == "") ? mqtt_client.connect(client_id.c_str()) 
                                      : mqtt_client.connect(client_id.c_str(), mqtt_user, mqtt_pass);
  if (ok) {
    Serial.println(" ¡Conectado!");
    pitar(1, 2500); // 3.3V fijos durante 2.5 segundos al conectarse a Mosquitto
    mqtt_client.subscribe(topic_cmd);
    publishStatus();
  } else {
    Serial.print(" Fallo rc="); Serial.println(mqtt_client.state());
  }
}


void setup() {
  Serial.begin(115200);
  pinMode(BUZZER_PIN, OUTPUT);
  digitalWrite(BUZZER_PIN, LOW);

  pitar(1, 2500); // 3.3V fijos durante 2.5 segundos al encender el ESP32

  analogReadResolution(12);
  analogSetPinAttenuation(SENSOR_PIN, ADC_11db);
  
  prefs.begin("cafe", false);
  cur = prefs.getInt("type", 0) == 1 ? 1 : 0;
  for (int t = 0; t < 2; t++) {
    if (prefs.getBytes(t == 0 ? "c0" : "c1", &cal[t], sizeof(Cal)) != sizeof(Cal)
        || cal[t].n < 0 || cal[t].n > MAXP) cal[t].n = 0;
  }
  lastRaw = readRaw();
  lastState = humidity(cal[cur], lastRaw, lastHum);

  connectToWiFi();
  mqtt_client.setBufferSize(512);
  mqtt_client.setSocketTimeout(2);
  mqtt_client.setServer(mqtt_broker, mqtt_port);
  mqtt_client.setCallback(mqttCallback);
}

void loop() {
  if (WiFi.status() == WL_CONNECTED) {
    if (!mqtt_client.connected()) {
      if (millis() - lastMqttTry >= 5000) { lastMqttTry = millis(); reconnectMQTT(); }
    } else {
      mqtt_client.loop();
    }
  }

  if (Serial.available()) handleCommand(Serial.readStringUntil('\n'));

  if (millis() - lastRead >= INTERVAL) {
    lastRead = millis();
    lastRaw = readRaw();
    lastState = humidity(cal[cur], lastRaw, lastHum);
    Serial.printf("RAW: %d | HUM: %.1f\n", lastRaw, lastHum);
    publishStatus();

    // 3.3V fijos durante 2.5 segundos cuando llega a la humedad objetivo (10% - 12%)
    if (lastState == 0 && lastHum >= HUM_OBJETIVO_MIN && lastHum <= HUM_OBJETIVO_MAX) {
      pitar(1, 2500);
    }
  }
}
