// Medidor de humedad de café (pergamino y verde) con sensor capacitivo + ESP32 + Mosquitto MQTT
// Conexión: VCC -> 3V3, GND -> GND, AOUT -> GPIO32 o GPIO34 (ambos son ADC1, compatibles con WiFi)

#include <WiFi.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>
#include <Preferences.h>

// ==========================================
// CONFIGURACIÓN WIFI Y MOSQUITTO
// ==========================================
const char* ssid          = "InternetDelPropietario";          // Tu red WiFi
const char* password      = "PaswordInternetDelPropietario";       // Tu contraseña WiFi


const char* mqtt_broker = "lrcwy-34-73-225-95.run.pinggy-free.link";
const int mqtt_port = 38911;
//const char* mqtt_broker   = "test.mosquitto.org"; // O pon la IP local de tu PC/Raspberry con Mosquitto (ej: "192.168.1.50")
//const int   mqtt_port     = 1883;
const char* mqtt_user     = "";                   // Dejar vacío para test.mosquitto.org (llenar si tu Mosquitto tiene clave)
const char* mqtt_pass     = "";

// Tópicos MQTT (cambia "cafe_12345" por un identificador único para que no se cruce con otros)
const char* topic_datos   = "cafe_12345/medidor/datos";    // El ESP32 publica aquí el JSON
const char* topic_cmd     = "cafe_12345/medidor/comando";  // El ESP32 escucha tus comandos aquí

// ==========================================
// CONFIGURACIÓN DEL MEDIDOR DE CAFÉ
// ==========================================
const int SENSOR_PIN = 32;                 // Cambia a 34 si conectaste AOUT al GPIO 34
const int SAMPLES = 64;                    // lecturas por medición (se usa la media recortada)
const int MAXP = 8;                        // puntos máximos de calibración por tipo de café
const unsigned long INTERVAL = 2000;       // Intervalo de lectura y envío MQTT (2 segundos)

struct Pt  { int raw; float pct; };
struct Cal { int n; Pt p[MAXP]; };

Preferences prefs;
Cal cal[2];                                // 0 = pergamino, 1 = verde
int cur = 0;
int lastRaw = 0;
unsigned long lastRead = 0;
unsigned long lastMqttTry = 0;

WiFiClient espClient;
PubSubClient mqtt_client(espClient);

// ==========================================
// FUNCIONES DE LECTURA Y CALIBRACIÓN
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
  if (c.n >= MAXP) { Serial.println("ERR:FULL"); return; }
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

void printStatus() {
  Serial.print("TYPE:"); Serial.println(cur == 0 ? "PERG" : "VERDE");
  Serial.print("CAL:");
  for (int i = 0; i < cal[cur].n; i++) {
    Serial.print(cal[cur].p[i].raw); Serial.print("=");
    Serial.print(cal[cur].p[i].pct, 1); Serial.print(";");
  }
  Serial.println();
}

void handleCommand(String cmd) {
  cmd.trim();
  if (cmd == "TYPE:PERG")       { cur = 0; prefs.putInt("type", cur); }
  else if (cmd == "TYPE:VERDE") { cur = 1; prefs.putInt("type", cur); }
  else if (cmd.startsWith("ADD:")) {
    float p = cmd.substring(4).toFloat();
    if (p >= 1 && p <= 40) addPoint(p); else Serial.println("ERR:PCT");
  }
  else if (cmd.startsWith("DEL:")) delPoint(cmd.substring(4).toInt());
  else if (cmd == "CLEAR")         { cal[cur].n = 0; saveCal(cur); }
  printStatus();
}

// ==========================================
// FUNCIONES WIFI Y MOSQUITTO MQTT
// ==========================================
void connectToWiFi() {
  WiFi.begin(ssid, password);
  Serial.print("Conectando a WiFi");
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\nWiFi Conectado. IP: " + WiFi.localIP().toString());
}

void mqttCallback(char* topic, byte* payload, unsigned int length) {
  String cmd = "";
  for (unsigned int i = 0; i < length; i++) {
    cmd += (char)payload[i];
  }
  Serial.println("Comando recibido por Mosquitto: " + cmd);
  handleCommand(cmd); // Ejecuta el mismo comando como si viniera del puerto Serie
}

void reconnectMQTT() {
  String client_id = "esp32-cafe-" + String(WiFi.macAddress());
  Serial.print("Conectando a Mosquitto...");
  
  bool conectado = false;
  if (String(mqtt_user) == "") {
    conectado = mqtt_client.connect(client_id.c_str());
  } else {
    conectado = mqtt_client.connect(client_id.c_str(), mqtt_user, mqtt_pass);
  }

  if (conectado) {
    Serial.println(" ¡Conectado!");
    mqtt_client.subscribe(topic_cmd);
  } else {
    Serial.print(" Fallo, rc=");
    Serial.print(mqtt_client.state());
    Serial.println(" (reintento en 5s)");
  }
}

// ==========================================
// SETUP Y LOOP PRINCIPAL
// ==========================================
void setup() {
  Serial.begin(115200);
  Serial.setTimeout(50);
  analogReadResolution(12);
  analogSetPinAttenuation(SENSOR_PIN, ADC_11db);
  
  prefs.begin("cafe", false);
  cur = prefs.getInt("type", 0) == 1 ? 1 : 0;
  for (int t = 0; t < 2; t++) {
    if (prefs.getBytes(t == 0 ? "c0" : "c1", &cal[t], sizeof(Cal)) != sizeof(Cal)
        || cal[t].n < 0 || cal[t].n > MAXP) cal[t].n = 0;
  }
  lastRaw = readRaw();

  connectToWiFi();
  mqtt_client.setServer(mqtt_broker, mqtt_port);
  mqtt_client.setCallback(mqttCallback);
}

void loop() {
  // Mantener conexión Mosquitto sin bloquear el programa
  if (WiFi.status() == WL_CONNECTED) {
    if (!mqtt_client.connected()) {
      if (millis() - lastMqttTry >= 5000) {
        lastMqttTry = millis();
        reconnectMQTT();
      }
    } else {
      mqtt_client.loop();
    }
  }

  // Leer comandos por cable USB (Monitor Serie)
  if (Serial.available()) {
    String cmd = Serial.readStringUntil('\n');
    handleCommand(cmd);
  }

  // Medir y publicar cada INTERVAL ms
  if (millis() - lastRead >= INTERVAL) {
    lastRead = millis();
    lastRaw = readRaw();
    float h = 0.0;
    int st = humidity(cal[cur], lastRaw, h);
    String estadoStr = (st == 0) ? "OK" : (st == 1 ? "NA" : st == 2 ? "BAD" : st == 3 ? "LOW" : "HIGH");

    // Salida por Monitor Serie
    Serial.print("RAW:"); Serial.println(lastRaw);
    Serial.print("HUM:");
    if (st == 0) Serial.println(h, 1);
    else Serial.println(estadoStr);
    printStatus();

    // Publicar JSON hacia Mosquitto
    if (mqtt_client.connected()) {
      StaticJsonDocument<200> doc;
      doc["tipo"]    = (cur == 0) ? "PERG" : "VERDE";
      doc["raw"]     = lastRaw;
      doc["estado"]  = estadoStr;
      if (st == 0) {
        doc["humedad"] = serialized(String(h, 1)); // Envía 1 decimal limpio (ej. 11.4)
      } else {
        doc["humedad"] = nullptr;
      }

      char buffer[200];
      serializeJson(doc, buffer);
      mqtt_client.publish(topic_datos, buffer);
    }
  }
}
