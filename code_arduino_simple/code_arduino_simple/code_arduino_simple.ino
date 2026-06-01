// ===== RELAIS =====
const int relaisPompe1 = 7;
const int relaisPompe2 = 8;
const int relaisPompe3 = 9;
const int relaisPompe4 = 10;

// ===== BOUTONS =====
const int bouton1 = 2;
const int bouton2 = 3;
const int bouton3 = 4;
const int bouton4 = 5;

// ===== CAPTEURS HUMIDITE =====
const int humidite1 = A0;
const int humidite2 = A1;
const int humidite3 = A2;
const int humidite4 = A3;

// ===== COMPTEURS DE PULSES =====
volatile long pulsesPompe1 = 0;
volatile long pulsesPompe2 = 0;
volatile long pulsesPompe3 = 0;

// ===== PINS FLOW SENSOR =====
const int capteurDebit1 = 18;
const int capteurDebit2 = 19;
const int capteurDebit3 = 20;

// ===== CALIBRATION =====
const float pulsesParLitre = 410.0;

// ===== ETATS =====
bool pompe1Active = false;
bool pompe2Active = false;
bool pompe3Active = false;
bool pompe4Active = false;

// ===== INTERRUPTIONS =====
void pulse1() { pulsesPompe1++; }
void pulse2() { pulsesPompe2++; }
void pulse3() { pulsesPompe3++; }

void setup() {

  Serial.begin(9600);

  pinMode(relaisPompe1, OUTPUT);
  pinMode(relaisPompe2, OUTPUT);
  pinMode(relaisPompe3, OUTPUT);
  pinMode(relaisPompe4, OUTPUT);

  pinMode(bouton1, INPUT_PULLUP);
  pinMode(bouton2, INPUT_PULLUP);
  pinMode(bouton3, INPUT_PULLUP);
  pinMode(bouton4, INPUT_PULLUP);

  pinMode(capteurDebit1, INPUT_PULLUP);
  pinMode(capteurDebit2, INPUT_PULLUP);
  pinMode(capteurDebit3, INPUT_PULLUP);

  attachInterrupt(digitalPinToInterrupt(capteurDebit1), pulse1, RISING);
  attachInterrupt(digitalPinToInterrupt(capteurDebit2), pulse2, RISING);
  attachInterrupt(digitalPinToInterrupt(capteurDebit3), pulse3, RISING);

  digitalWrite(relaisPompe1, LOW);
  digitalWrite(relaisPompe2, LOW);
  digitalWrite(relaisPompe3, LOW);
  digitalWrite(relaisPompe4, LOW);
}

void loop() {

  int hum1 = analogRead(humidite1);
  int hum2 = analogRead(humidite2);
  int hum3 = analogRead(humidite3);
  int hum4 = analogRead(humidite4);

  bool btn1 = digitalRead(bouton1) == LOW;
  bool btn2 = digitalRead(bouton2) == LOW;
  bool btn3 = digitalRead(bouton3) == LOW;
  bool btn4 = digitalRead(bouton4) == LOW;

  if (btn1 || hum1 < 500) demarrerPompe1();
  if (btn2 || hum2 < 500) demarrerPompe2();
  if (btn3 || hum3 < 500) demarrerPompe3();
  if (btn4 || hum4 < 500) digitalWrite(relaisPompe4, HIGH);
  else digitalWrite(relaisPompe4, LOW);

  controlerPompe1();
  controlerPompe2();
  controlerPompe3();

  delay(200);
}

// ===== POMPE 1 =====
void demarrerPompe1() {
  if (!pompe1Active) {
    pulsesPompe1 = 0;
    digitalWrite(relaisPompe1, HIGH);
    pompe1Active = true;
  }
}

void controlerPompe1() {
  float volume = pulsesPompe1 / pulsesParLitre;

  if (pompe1Active && volume >= 0.5) {
    digitalWrite(relaisPompe1, LOW);
    pompe1Active = false;
  }
}

// ===== POMPE 2 =====
void demarrerPompe2() {
  if (!pompe2Active) {
    pulsesPompe2 = 0;
    digitalWrite(relaisPompe2, HIGH);
    pompe2Active = true;
  }
}

void controlerPompe2() {
  float volume = pulsesPompe2 / pulsesParLitre;

  if (pompe2Active && volume >= 0.5) {
    digitalWrite(relaisPompe2, LOW);
    pompe2Active = false;
  }
}

// ===== POMPE 3 =====
void demarrerPompe3() {
  if (!pompe3Active) {
    pulsesPompe3 = 0;
    digitalWrite(relaisPompe3, HIGH);
    pompe3Active = true;
  }
}

void controlerPompe3() {
  float volume = pulsesPompe3 / pulsesParLitre;

  if (pompe3Active && volume >= 0.5) {
    digitalWrite(relaisPompe3, LOW);
    pompe3Active = false;
  }
}
