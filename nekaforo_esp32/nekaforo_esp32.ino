// ═══════════════════════════════════════════════════════════════════════
//  NEKAFORO — nekaforo_esp32.ino
//  ESP32
//
//  Rôle :
//    1. Crée un réseau WiFi (Access Point) nommé "NEKAFORO"
//    2. Sert le dashboard HTML via HTTP sur http://192.168.4.1
//    3. Reçoit les status capteurs du Mega via Serial2 (UART)
//    4. Expose des routes REST pour le dashboard :
//         GET  /status  → renvoie le dernier status capteurs JSON
//         POST /pump    → transmet commande pompe au Mega
//         GET  /        → sert dashboard.html (depuis SPIFFS)
//
//  CONNEXIONS ESP32 :
//    Serial2 RX (GPIO16) ← TX1 Arduino Mega (broche 18)
//    Serial2 TX (GPIO17) → RX1 Arduino Mega (broche 19)
//    GND ESP32           ↔ GND Arduino Mega  (OBLIGATOIRE)
//
//  BIBLIOTHÈQUES NÉCESSAIRES (Arduino IDE Library Manager) :
//    - "ESP32 Arduino" (core espressif)
//    - "ESPAsyncWebServer" par lacamera
//    - "AsyncTCP" par dvarrel
//    (optionnel SPIFFS) : inclus dans le core ESP32
// ═══════════════════════════════════════════════════════════════════════

#include <Arduino.h>
#include <WiFi.h>
#include <AsyncTCP.h>
#include <ESPAsyncWebServer.h>
#include <SPIFFS.h>
#include <ArduinoJson.h>  // Installer via Library Manager : "ArduinoJson" by Benoit Blanchon

// ── CONFIG WiFi ACCESS POINT ──────────────────────────────────────────────
const char* AP_SSID     = "NEKAFORO";
const char* AP_PASSWORD = "nekaforo2026";  // Min 8 caractères. Laisser "" pour réseau ouvert.
const IPAddress AP_IP(192, 168, 4, 1);
const IPAddress AP_GATEWAY(192, 168, 4, 1);
const IPAddress AP_SUBNET(255, 255, 255, 0);

// ── SERVEUR HTTP ─────────────────────────────────────────────────────────
AsyncWebServer server(80);

// ── ÉTAT CAPTEURS (mis à jour depuis le Mega) ─────────────────────────────
struct SensorState {
  int   humidity[3]     = {-1, -1, -1};  // % humidité parcelles 1-3
  float water[3]        = {0, 0, 0};     // Litres consommés
  int   cuveLevel       = -1;             // % niveau cuve
  int   pumps[4]        = {0, 0, 0, 0};  // État pompes (0=off,1=on,2=auto)
  unsigned long lastUpdate = 0;           // millis() dernière réception
} sensorState;

// ── BUFFER SERIAL2 ───────────────────────────────────────────────────────
String megaBuffer = "";

// ── PARSING JSON DU MEGA ─────────────────────────────────────────────────
void parseMegaStatus(const String& json) {
  StaticJsonDocument<256> doc;
  DeserializationError err = deserializeJson(doc, json);
  if (err) {
    Serial.print("JSON parse error: ");
    Serial.println(err.c_str());
    return;
  }

  JsonArray hum   = doc["humidity"];
  JsonArray water = doc["water"];

  for (int i = 0; i < 3; i++) {
    if (!hum[i].isNull())   sensorState.humidity[i] = hum[i].as<int>();
    if (!water[i].isNull()) sensorState.water[i]    = water[i].as<float>();
  }
  if (!doc["cuve"].isNull())  sensorState.cuveLevel = doc["cuve"].as<int>();

  JsonArray pumps = doc["pumps"];
  for (int i = 0; i < 4; i++) {
    if (!pumps[i].isNull()) sensorState.pumps[i] = pumps[i].as<int>();
  }

  sensorState.lastUpdate = millis();
}

// ── CONSTRUCTION RÉPONSE /status ─────────────────────────────────────────
String buildStatusResponse() {
  StaticJsonDocument<256> doc;

  JsonArray hum = doc.createNestedArray("humidity");
  hum.add(sensorState.humidity[0]);
  hum.add(sensorState.humidity[1]);
  hum.add(sensorState.humidity[2]);

  JsonArray water = doc.createNestedArray("water");
  water.add(serialized(String(sensorState.water[0], 2)));
  water.add(serialized(String(sensorState.water[1], 2)));
  water.add(serialized(String(sensorState.water[2], 2)));

  doc["cuve"] = sensorState.cuveLevel;

  JsonArray pumps = doc.createNestedArray("pumps");
  pumps.add(sensorState.pumps[0]);
  pumps.add(sensorState.pumps[1]);
  pumps.add(sensorState.pumps[2]);
  pumps.add(sensorState.pumps[3]);

  // Âge des données en ms (utile pour debug)
  doc["age"] = (millis() - sensorState.lastUpdate);

  String out;
  serializeJson(doc, out);
  return out;
}

// ── SETUP ─────────────────────────────────────────────────────────────────
void setup() {
  Serial.begin(115200);   // Debug USB
  Serial2.begin(115200, SERIAL_8N1, 16, 17); // RX=GPIO16, TX=GPIO17

  // ── SPIFFS (fichiers dashboard) ──────────────────────────────────────
  // Upload les fichiers dashboard.html, dashboard.css, dashboard.js, logo.png
  // via Outils → "ESP32 Sketch Data Upload" (plugin Arduino IDE)
  if (!SPIFFS.begin(true)) {
    Serial.println("SPIFFS mount failed — le dashboard ne sera pas servi depuis la memoire.");
  } else {
    Serial.println("SPIFFS OK");
  }

  // ── ACCESS POINT ─────────────────────────────────────────────────────
  WiFi.mode(WIFI_AP);
  WiFi.softAPConfig(AP_IP, AP_GATEWAY, AP_SUBNET);
  bool apStarted = WiFi.softAP(AP_SSID, AP_PASSWORD);

  if (apStarted) {
    Serial.println("Access Point demarre !");
    Serial.print("SSID     : "); Serial.println(AP_SSID);
    Serial.print("Password : "); Serial.println(AP_PASSWORD);
    Serial.print("IP       : "); Serial.println(WiFi.softAPIP());
  } else {
    Serial.println("ERREUR : impossible de demarrer l'Access Point");
  }

  // ── ROUTES HTTP ──────────────────────────────────────────────────────

  // Route principale → sert dashboard.html
  
  server.on("/", HTTP_GET, [](AsyncWebServerRequest* req) {
    if (SPIFFS.exists("/dashboard.html")) {
      req->send(SPIFFS, "/dashboard.html", "text/html");
    } else {
      req->send(200, "text/html",
        "<h2>NEKAFORO</h2><p>Fichiers dashboard non trouves dans SPIFFS."
        " Uploadez les fichiers avec l'outil ESP32 Data Upload.</p>");
    }
  });

  // Servir CSS
  server.on("/dashboard.css", HTTP_GET, [](AsyncWebServerRequest* req) {
    req->send(SPIFFS, "/dashboard.css", "text/css");
  });

  // Servir JS
  server.on("/dashboard.js", HTTP_GET, [](AsyncWebServerRequest* req) {
    req->send(SPIFFS, "/dashboard.js", "application/javascript");
  });

  
  server.on("/chart.umd.min.js", HTTP_GET, [](AsyncWebServerRequest* req) {
    req->send(SPIFFS, "/chart.umd.min.js", "application/javascript");
});&

  // Servir logo
  server.on("/logo.png", HTTP_GET, [](AsyncWebServerRequest* req) {
    req->send(SPIFFS, "/logo.png", "image/png");
  });

  // Route /status → données capteurs
  server.on("/status", HTTP_GET, [](AsyncWebServerRequest* req) {
    AsyncWebServerResponse* response =
      req->beginResponse(200, "application/json", buildStatusResponse());
    // Headers CORS pour permettre accès depuis navigateur PC (si dashboard local)
    response->addHeader("Access-Control-Allow-Origin", "*");
    response->addHeader("Cache-Control", "no-cache");
    req->send(response);
  });

  // Route /pump → commande pompe (POST JSON)
  server.on("/pump", HTTP_POST,
    [](AsyncWebServerRequest* req) {},   // Handler vide requis par ESPAsyncWebServer
    NULL,
    [](AsyncWebServerRequest* req, uint8_t* data, size_t len, size_t index, size_t total) {
      // Lire body
      String body = "";
      for (size_t i = 0; i < len; i++) body += (char)data[i];

      Serial.print("POST /pump : "); Serial.println(body);

      // Valider JSON
      StaticJsonDocument<128> doc;
      if (deserializeJson(doc, body) == DeserializationError::Ok) {
        int pumpIdx  = doc["pump"] | -1;
        const char* cmd = doc["cmd"] | "";

        if (pumpIdx >= 0 && pumpIdx <= 3 && strlen(cmd) > 0) {
          // Transmettre commande au Mega
          String megaCmd = "{\"pump\":" + String(pumpIdx) + ",\"cmd\":\"" + String(cmd) + "\"}";
          Serial2.println(megaCmd);
          Serial.println("→ Mega : " + megaCmd);

          // Mettre à jour état local
          if      (strcmp(cmd, "on")   == 0) sensorState.pumps[pumpIdx] = 1;
          else if (strcmp(cmd, "off")  == 0) sensorState.pumps[pumpIdx] = 0;
          else if (strcmp(cmd, "auto") == 0) sensorState.pumps[pumpIdx] = 2;

          AsyncWebServerResponse* response =
            req->beginResponse(200, "application/json", "{\"ok\":true}");
          response->addHeader("Access-Control-Allow-Origin", "*");
          req->send(response);
        } else {
          req->send(400, "application/json", "{\"error\":\"parametres invalides\"}");
        }
      } else {
        req->send(400, "application/json", "{\"error\":\"JSON invalide\"}");
      }
    }
  );

  // Répondre aux pré-requêtes CORS (OPTIONS)
  server.on("/pump", HTTP_OPTIONS, [](AsyncWebServerRequest* req) {
    AsyncWebServerResponse* response = req->beginResponse(200);
    response->addHeader("Access-Control-Allow-Origin", "*");
    response->addHeader("Access-Control-Allow-Methods", "POST, GET, OPTIONS");
    response->addHeader("Access-Control-Allow-Headers", "Content-Type");
    req->send(response);
  });

  // 404
  server.onNotFound([](AsyncWebServerRequest* req) {
    req->send(404, "text/plain", "Not found");
  });

  server.begin();
  Serial.println("Serveur HTTP demarre sur http://192.168.4.1");
}

// ── LOOP ──────────────────────────────────────────────────────────────────
void loop() {
  // Lire données venant du Mega via Serial2
  while (Serial2.available()) {
    char c = Serial2.read();
    if (c == '\n') {
      megaBuffer.trim();
      if (megaBuffer.length() > 5) { // Ignorer les lignes trop courtes
        Serial.print("RX Mega : "); Serial.println(megaBuffer);
        parseMegaStatus(megaBuffer);
      }
      megaBuffer = "";
    } else if (c != '\r') {
      megaBuffer += c;
    }
  }

  // Watchdog : si aucune donnée depuis 10s → signaler dans debug
  if (sensorState.lastUpdate > 0 && (millis() - sensorState.lastUpdate) > 10000) {
    static unsigned long lastWarn = 0;
    if (millis() - lastWarn > 10000) {
      Serial.println("AVERT : Pas de données du Mega depuis 10s !");
      lastWarn = millis();
    }
  }

  delay(10);
}
