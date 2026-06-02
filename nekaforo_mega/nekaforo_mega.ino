// ═══════════════════════════════════════════════════════════════════════
//  NEKAFORO — nekaforo_mega.ino
//  Arduino Mega 2560
//
//  Rôle : Lire capteurs + contrôler relais + communiquer avec ESP32
//         via Serial1 (UART) en JSON
//
//  BROCHES :
//    Capteurs humidité capacitifs  → A0, A1, A2
//    Flow sensors                  → D2, D3, D18  (interruptions)
//    Capteur ultrason HC-SR04      → TRIG=D22, ECHO=D23
//    Relais 4 canaux               → D24, D25, D26, D27
//                                    Relais 1 = Pompe Parcelle 1
//                                    Relais 2 = Pompe Parcelle 2
//                                    Relais 3 = Pompe Parcelle 3
//                                    Relais 4 = Pompe remplissage Cuve
//    Serial1 (TX1=D18,RX1=D19)    → ESP32 (RX2, TX2)
//    Serial  (USB)                 → Debug
// ═══════════════════════════════════════════════════════════════════════

#include <Arduino.h>

// ── CONFIGURATION CAPTEURS HUMIDITÉ ─────────────────────────────────────
// Valeurs de calibration mesurées par l'utilisateur :
// Capteur 1 : airValue=545, wetValue=370
// Capteur 2 : airValue=370, wetValue=90
// Capteur 3 : airValue=535, wetValue=325
const int AIR_VALUES[3] = {545, 370, 535};
const int WET_VALUES[3] = {370,  90, 325};

const int HUMIDITY_PINS[3] = {A0, A1, A2};

// ── CONFIGURATION FLOW SENSORS ────────────────────────────────────────────
// Pulses par litre mesurés par l'utilisateur :
// Flow 1: 491 pulses/L  |  Flow 2: 445 pulses/L  |  Flow 3: 446 pulses/L
const float PULSES_PER_LITER[3] = {491.0, 445.0, 446.0};

const int FLOW_PINS[3] = {2, 3, 7}; // Pins d'interruption Mega : INT4, INT5, INT3

volatile unsigned long flowPulseCount[3] = {0, 0, 0};
float waterConsumed[3] = {0.0, 0.0, 0.0}; // Litres totaux

// ISR pour chaque flow sensor
//IRAM_ATTR
void  flow0ISR() { flowPulseCount[0]++; }
void  flow1ISR() { flowPulseCount[1]++; }
void  flow2ISR() { flowPulseCount[2]++; }

// ── CONFIGURATION ULTRASON HC-SR04 (CUVE) ────────────────────────────────
#define TRIG_PIN  22
#define ECHO_PIN  23


// Distance en cm quand la cuve est VIDE (capteur au fond vide)
const float CUVE_EMPTY_CM = 30.0;
// Distance en cm quand la cuve est PLEINE (capteur proche de l'eau)
const float CUVE_FULL_CM  = 3.0;

float readCuveLevelPercent() {
  digitalWrite(TRIG_PIN, LOW);
  delayMicroseconds(2);
  digitalWrite(TRIG_PIN, HIGH);
  delayMicroseconds(10);
  digitalWrite(TRIG_PIN, LOW);

  long duration = pulseIn(ECHO_PIN, HIGH, 30000); // timeout 30ms
  if (duration == 0) return -1; // Erreur lecture

  float distanceCm = duration * 0.034 / 2.0;

  // Conversion distance → % remplissage
  // Plus la distance est faible = plus la cuve est pleine
  float level = (CUVE_EMPTY_CM - distanceCm) / (CUVE_EMPTY_CM - CUVE_FULL_CM) * 100.0;
  level = constrain(level, 0.0, 100.0);
  return level;
}

// ── CONFIGURATION RELAIS ──────────────────────────────────────────────────
// Module relais 4 canaux : actif à l'état BAS (LOW = pompe ON)
const int RELAY_PINS[4] = {24, 25, 26, 27};

// État des pompes : 0=OFF  1=ON  2=AUTO
int pumpState[4] = {0, 0, 0, 0};

void setPump(int idx, bool on) {
  // Relais actif bas : LOW = pompe allumée
  digitalWrite(RELAY_PINS[idx], on ? LOW : HIGH);
}

// ── LECTURE HUMIDITÉ ──────────────────────────────────────────────────────
int readHumidityPercent(int idx) {
  int raw = analogRead(HUMIDITY_PINS[idx]);
  // Map : airValue → 0%,  wetValue → 100%
  int pct = map(raw, AIR_VALUES[idx], WET_VALUES[idx], 0, 100);
  return constrain(pct, 0, 100);
}

// ── COMMUNICATION SÉRIE AVEC ESP32 ───────────────────────────────────────
// Protocole :
//   Mega → ESP32  (toutes les 2s) : JSON status
//   ESP32 → Mega  (sur commande)  : JSON commande pompe

String buildStatusJSON() {
  // Lire tous les capteurs
  int hum[3];
  for (int i = 0; i < 3; i++) hum[i] = readHumidityPercent(i);

  // Calculer eau consommée depuis les pulses
  for (int i = 0; i < 3; i++) {
    unsigned long pulses;
    noInterrupts();
    pulses = flowPulseCount[i];
    interrupts();
    waterConsumed[i] = pulses / PULSES_PER_LITER[i];
  }

  float cuveLevel = readCuveLevelPercent();

  String json = "{";
  json += "\"humidity\":[" + String(hum[0]) + "," + String(hum[1]) + "," + String(hum[2]) + "],";
  json += "\"water\":["    + String(waterConsumed[0], 2) + "," + String(waterConsumed[1], 2) + "," + String(waterConsumed[2], 2) + "],";
  json += "\"cuve\":"      + (cuveLevel < 0 ? String(-1) : String((int)cuveLevel)) + ",";
  json += "\"pumps\":["    + String(pumpState[0]) + "," + String(pumpState[1]) + "," + String(pumpState[2]) + "," + String(pumpState[3]) + "]";
  json += "}";
  return json;
}

// Parsing commande reçue de l'ESP32
// Format : {"pump":0,"cmd":"on"}  ou  {"pump":2,"cmd":"off"}
void parseCommand(String cmd) {
  // Extraction simple sans bibliothèque JSON
  int pumpIdx = -1;
  String action = "";

  int pumpPos = cmd.indexOf("\"pump\":");
  if (pumpPos >= 0) {
    pumpIdx = cmd.substring(pumpPos + 7).toInt();
  }
  int cmdPos = cmd.indexOf("\"cmd\":\"");
  if (cmdPos >= 0) {
    int start = cmdPos + 7;
    int end   = cmd.indexOf("\"", start);
    action    = cmd.substring(start, end);
  }

  if (pumpIdx < 0 || pumpIdx > 3) return;

  if (action == "on") {
    pumpState[pumpIdx] = 1;
    setPump(pumpIdx, true);
    Serial.println("CMD: Pompe " + String(pumpIdx) + " ON");
  } else if (action == "off") {
    pumpState[pumpIdx] = 0;
    setPump(pumpIdx, false);
    Serial.println("CMD: Pompe " + String(pumpIdx) + " OFF");
  } else if (action == "auto") {
    pumpState[pumpIdx] = 2;
    setPump(pumpIdx, true); // En mode auto, la pompe démarre, c'est l'ESP32 qui l'arrêtera
    Serial.println("CMD: Pompe " + String(pumpIdx) + " AUTO");
  }
}

// ── SETUP ─────────────────────────────────────────────────────────────────
void setup() {
  Serial.begin(115200);   // Debug USB
  Serial1.begin(115200);  // Communication avec ESP32

  // Pins relais
  for (int i = 0; i < 4; i++) {
    pinMode(RELAY_PINS[i], OUTPUT);
    digitalWrite(RELAY_PINS[i], HIGH); // HIGH = pompe éteinte (relais actif bas)
    pumpState[i] = 0;
  }

  // Pins ultrason
  pinMode(TRIG_PIN, OUTPUT);
  pinMode(ECHO_PIN, INPUT);

  // Pins flow sensors avec pull-up
  for (int i = 0; i < 3; i++) {
    pinMode(FLOW_PINS[i], INPUT_PULLUP);
  }

  // Attachement des interruptions
  attachInterrupt(digitalPinToInterrupt(FLOW_PINS[0]), flow0ISR, RISING);
  attachInterrupt(digitalPinToInterrupt(FLOW_PINS[1]), flow1ISR, RISING);
  attachInterrupt(digitalPinToInterrupt(FLOW_PINS[2]), flow2ISR, RISING);

  Serial.println("NEKAFORO Mega — Pret");
}

// ── LOOP ──────────────────────────────────────────────────────────────────
unsigned long lastSend = 0;
const unsigned long SEND_INTERVAL = 2000; // Envoyer status toutes les 2s

String incomingBuffer = "";

void loop() {
  // 1. Envoyer status à l'ESP32 toutes les 2s
  unsigned long now = millis();
  if (now - lastSend >= SEND_INTERVAL) {
    lastSend = now;
    String status = buildStatusJSON();
    Serial1.println(status);
    Serial.println("TX: " + status); // Debug
  }

  // 2. Lire commandes venant de l'ESP32
  while (Serial1.available()) {
    char c = Serial1.read();
    if (c == '\n') {
      incomingBuffer.trim();
      if (incomingBuffer.length() > 0) {
        Serial.println("RX: " + incomingBuffer);
        parseCommand(incomingBuffer);
      }
      incomingBuffer = "";
    } else {
      incomingBuffer += c;
    }
  }
}
