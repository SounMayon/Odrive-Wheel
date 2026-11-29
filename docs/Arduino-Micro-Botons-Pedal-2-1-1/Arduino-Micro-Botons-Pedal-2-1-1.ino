#include <Joystick.h>

// ============================================================================
// CONFIGURATION GÉNÉRALE
// ============================================================================
#define DEBUG 0
#define DEBUGBUT 0
#define DEBUGAXIS 0
#define DEBUGFORCE 0

// Modes FFB :
// 0 = FFB désactivé
// 1 = FFB USB HID actif (calcul des forces uniquement, sans sortie PWM)
// 2 = FFB USB HID + pilotage PWM des moteurs sur pédales
#define FFB_ENABLE 0

// Inversion optionnelle de polarité du FFB (0 = normal, 1 = signe inversé)
#define FFB_INVERT_THROTTLE 0
#define FFB_INVERT_BRAKE    0

// Masque d'activation des effets HID PID :
// Bits : FRICTION | INERTIA | DAMPER | SPRING | SAWTHUP | SAWTHDOWN | TRIANGLE | SINE | SQUARE | RAMP | CONSTANT
#define FEATURES_ON 0b11111111110

// ============================================================================
// VALEURS MAXIMALES ADC (10 bits sur ATmega32U4) & CADENCE USB
// ============================================================================
#define MAX_THROTTLE 1023
#define MAX_BRAKE    1023

// Période de rafraîchissement USB HID : 1000 µs = 1 ms = 1 kHz
#define USB_REPORT_INTERVAL_US 1000UL

// ============================================================================
// CONFIGURATION DU FILTRE NUMÉRIQUE DES PÉDALES
// ============================================================================
// 0 = aucun filtre (brut)
// 1 = filtre IIR passe-bas du 1er ordre
// 2 = moyenne glissante sur FILTER_SIZE échantillons
#define FILTER_MODE  1
#define FILTER_ALPHA 0.1f  // Coefficient alpha dans ]0.0f, 1.0f] (à fs = 1 kHz, fc ≈ 17.7 Hz)

#if FILTER_MODE == 1
static_assert(FILTER_ALPHA > 0.0f && FILTER_ALPHA <= 1.0f,
              "FILTER_ALPHA doit etre strictement superieur a 0.0f et inferieur ou egal a 1.0f");
#endif

// ============================================================================
// BROCHAGE MATÉRIEL (ARDUINO MICRO / ATMEGA32U4)
// ============================================================================
const int SCK_Pin      = 14; // Horloge série vers les 3 registres HEF4021B (CP)
const int nCS_Pin      = 15; // Sélection / chargement parallèle HEF4021B (P/S : HIGH = load, LOW = shift)
const int MISO_Pin     = 16; // Sortie série du dernier registre HEF4021B (Q8)
const int Throttle_Pin = A0; // Potentiomètre / capteur pédale accélérateur
const int Brake_Pin    = A1; // Potentiomètre / capteur pédale frein

#if FFB_ENABLE > 0
const uint8_t Motor_Throttle_Pin = 9;  // Sortie PWM moteur FFB accélérateur (Timer1)
const uint8_t Motor_Brake_Pin    = 10; // Sortie PWM moteur FFB frein (Timer1)
#endif

// ============================================================================
// INITIALISATION DU PÉRIPHÉRIQUE USB JOYSTICK
// ============================================================================
// 11 boutons + 1 Hat Switch + FFB conditionnel + 2 axes (Throttle & Brake)
Joystick_ Joystick(
  JOYSTICK_DEFAULT_REPORT_ID, JOYSTICK_TYPE_JOYSTICK,
  11, 1,
  FFB_ENABLE, FFB_ENABLE, false, false, false, false,
  false, true, false, true, false
);

// ============================================================================
// VARIABLES GLOBALES
// ============================================================================
int throttle = 0;
int brake    = 0;

uint8_t  wheelIdByte = 0;  // 1er octet du train de 24 bits (ID volant sur le 1er HEF4021)
uint16_t boutonMask  = 0;  // Masque 15 bits des boutons/hat (1 = pressé, 0 = relâché)
int      HatAngle    = -1; // Angle du Hat Switch en degrés (-1 = neutre)

unsigned long lastReportMicros = 0; // Horodatage du dernier envoi USB 1 kHz

#if FILTER_MODE == 1
float throttleFiltered = 0.0f;
float brakeFiltered    = 0.0f;
#elif FILTER_MODE == 2
#define FILTER_SIZE 10
int  throttleReadings[FILTER_SIZE] = { 0 };
int  brakeReadings[FILTER_SIZE]    = { 0 };
int  throttleIndex = 0;
int  brakeIndex    = 0;
long throttleTotal = 0;
long brakeTotal    = 0;
#endif

#if FFB_ENABLE > 0
int32_t      forces[2] = { 0, 0 }; // forces[0] = Throttle (axe X), forces[1] = Brake (axe Y)
EffectParams myEffectParams[2];
Gains        myGains[2];
#endif

// ============================================================================
// INITIALISATION DES FILTRES D'AXES
// ============================================================================
#if FILTER_MODE > 0
void initFilter() {
#if FILTER_MODE == 2
  throttleTotal = 0;
  brakeTotal    = 0;
  for (int i = 0; i < FILTER_SIZE; i++) {
    int valT = analogRead(Throttle_Pin);
    int valB = analogRead(Brake_Pin);
    throttleReadings[i] = valT;
    throttleTotal      += valT;
    brakeReadings[i]    = valB;
    brakeTotal         += valB;
  }
#elif FILTER_MODE == 1
  // Précharge le filtre IIR avec la valeur réelle au démarrage pour éviter une rampe depuis 0
  throttleFiltered = (float)analogRead(Throttle_Pin);
  brakeFiltered    = (float)analogRead(Brake_Pin);
#endif
}
#endif

// ============================================================================
// LECTURE ET FILTRAGE DES AXES (THROTTLE & BRAKE)
// ============================================================================
void updateAxes() {
  int rawT = analogRead(Throttle_Pin);
  int rawB = analogRead(Brake_Pin);

#if FILTER_MODE == 0
  throttle = rawT;
  brake    = rawB;

#elif FILTER_MODE == 1
  // Filtre IIR du 1er ordre : y[n] = y[n-1] + alpha * (x[n] - y[n-1])
  // Une seule multiplication flottante par axe et arrondi au plus proche (+ 0.5f)
  // afin de pouvoir atteindre exactement MAX_THROTTLE / MAX_BRAKE (1023).
  throttleFiltered += FILTER_ALPHA * ((float)rawT - throttleFiltered);
  brakeFiltered    += FILTER_ALPHA * ((float)rawB - brakeFiltered);

  throttle = constrain((int)(throttleFiltered + 0.5f), 0, MAX_THROTTLE);
  brake    = constrain((int)(brakeFiltered + 0.5f), 0, MAX_BRAKE);

#elif FILTER_MODE == 2
  throttleTotal -= throttleReadings[throttleIndex];
  throttleReadings[throttleIndex] = rawT;
  throttleTotal += rawT;

  brakeTotal -= brakeReadings[brakeIndex];
  brakeReadings[brakeIndex] = rawB;
  brakeTotal += rawB;

  throttleIndex = (throttleIndex + 1) % FILTER_SIZE;
  brakeIndex    = (brakeIndex + 1) % FILTER_SIZE;

  throttle = (int)(throttleTotal / FILTER_SIZE);
  brake    = (int)(brakeTotal / FILTER_SIZE);
#endif

  Joystick.setThrottle(map(throttle, 0, MAX_THROTTLE, -32767, 32767));
  Joystick.setBrake(map(brake, 0, MAX_BRAKE, -32767, 32767));
}

// ============================================================================
// LECTURE DES 3 REGISTRES À DÉCALAGE HEF4021B & MISE À JOUR DES BOUTONS
// ============================================================================
void updateButtons() {
  // 1. Chargement parallèle des 3 registres HEF4021B en cascade (24 entrées)
  digitalWrite(SCK_Pin, LOW);
  digitalWrite(nCS_Pin, HIGH);
  delayMicroseconds(5);
  digitalWrite(nCS_Pin, LOW); // Bascule en mode décalage série

  // 2. Lecture complète des 3 octets en LSB-first :
  // - raw0 : 1er registre (octet d'identification du volant, bits 23..16)
  // - raw1 : 2e registre (boutons bits 0..7)
  // - raw2 : 3e registre (boutons bits 8..14 + bit 15 non câblé)
  uint8_t raw0 = shiftIn(MISO_Pin, SCK_Pin, LSBFIRST);
  uint8_t raw1 = shiftIn(MISO_Pin, SCK_Pin, LSBFIRST);
  uint8_t raw2 = shiftIn(MISO_Pin, SCK_Pin, LSBFIRST);

  // Remet la broche P/S au repos (état HIGH)
  digitalWrite(nCS_Pin, HIGH);

  wheelIdByte = raw0;

  // 3. Assemblage du mot de 16 bits et inversion de polarité :
  // Les entrées ont des résistances de tirage (0 physique = pressé, 1 physique = relâché).
  // Après (^ 0xFFFFU) & 0x7FFFU : 1 = pressé, 0 = relâché sur les 15 bits actifs (0..14).
  boutonMask = ((((uint16_t)raw2 << 8) | raw1) ^ 0xFFFFU) & 0x7FFFU;

  // 4. Extraction des 4 directions du Hat Switch (bits 9, 11, 12, 13)
  bool Down  = (boutonMask >> 9)  & 0x1;
  bool Right = (boutonMask >> 11) & 0x1;
  bool Left  = (boutonMask >> 12) & 0x1;
  bool Up    = (boutonMask >> 13) & 0x1;

  if (boutonMask != 0) {
    // Au moins un bouton ou une direction du Hat Switch est actif
    for (int i = 0, j = 0; i < 15 && j < 11; i++) {
      // Ignore les 4 bits réservés au Hat Switch
      if (i == 9 || i == 11 || i == 12 || i == 13) continue;
      Joystick.setButton(j++, (boutonMask >> i) & 0x1);
    }

    // Calcul de l'angle du Hat Switch (en degrés)
    if      (Up && !Left && !Right && !Down) HatAngle = 0;
    else if (Up && Right && !Left && !Down)  HatAngle = 45;
    else if (Right && !Up && !Left && !Down) HatAngle = 90;
    else if (Down && Right && !Up && !Left)  HatAngle = 135;
    else if (Down && !Left && !Right && !Up) HatAngle = 180;
    else if (Down && Left && !Up && !Right)  HatAngle = 225;
    else if (Left && !Up && !Down && !Right) HatAngle = 270;
    else if (Up && Left && !Right && !Down)  HatAngle = 315;
    else                                     HatAngle = -1;

    Joystick.setHatSwitch(0, HatAngle);
  } else {
    // Aucun bouton ni direction pressé : remise à zéro complète
    for (int i = 0; i < 11; i++) {
      Joystick.setButton(i, 0);
    }
    HatAngle = -1;
    Joystick.setHatSwitch(0, HatAngle);
  }
}

// ============================================================================
// FONCTIONS RETOUR DE FORCE (FFB / USB PID)
// ============================================================================
#if FFB_ENABLE > 0

void loadEffectParams(int idx, int axisValue, int maxVal) {
  if ((FEATURES_ON >> 7) & 0x1) {
    myEffectParams[idx].springMaxPosition = maxVal;
    myEffectParams[idx].springPosition    = axisValue;
  }
  if ((FEATURES_ON >> 8) & 0x1) {
    myEffectParams[idx].damperMaxVelocity = maxVal;
    myEffectParams[idx].damperVelocity    = axisValue;
  }
  if ((FEATURES_ON >> 9) & 0x1) {
    myEffectParams[idx].inertiaMaxAcceleration = maxVal;
    myEffectParams[idx].inertiaAcceleration    = axisValue;
  }
  if ((FEATURES_ON >> 10) & 0x1) {
    myEffectParams[idx].frictionMaxPositionChange = maxVal;
    myEffectParams[idx].frictionPositionChange    = axisValue;
  }
}

void FFB_init() {
  for (int i = 0; i < 2; i++) {
    myGains[i].totalGain = FORCE_FEEDBACK_MAXGAIN;
    if (!((FEATURES_ON >> 0)  & 0x1)) myGains[i].constantGain     = 0;
    if (!((FEATURES_ON >> 1)  & 0x1)) myGains[i].rampGain         = 0;
    if (!((FEATURES_ON >> 2)  & 0x1)) myGains[i].squareGain       = 0;
    if (!((FEATURES_ON >> 3)  & 0x1)) myGains[i].sineGain         = 0;
    if (!((FEATURES_ON >> 4)  & 0x1)) myGains[i].triangleGain     = 0;
    if (!((FEATURES_ON >> 5)  & 0x1)) myGains[i].sawtoothdownGain = 0;
    if (!((FEATURES_ON >> 6)  & 0x1)) myGains[i].sawtoothupGain   = 0;
    if (!((FEATURES_ON >> 7)  & 0x1)) myGains[i].springGain       = 0;
    if (!((FEATURES_ON >> 8)  & 0x1)) myGains[i].damperGain       = 0;
    if (!((FEATURES_ON >> 9)  & 0x1)) myGains[i].inertiaGain      = 0;
    if (!((FEATURES_ON >> 10) & 0x1)) myGains[i].frictionGain     = 0;
  }

  Joystick.setGains(myGains);
  Joystick.setXAxisRange(-512, 512);
  Joystick.setYAxisRange(-512, 512);

  // Configuration Timer3 en mode CTC à 5 kHz (16 MHz / 8 / (399 + 1) = 5000 Hz)
  // pour interroger régulièrement les paquets USB PID entrants
  cli();
  TCCR3A = 0;
  TCCR3B = 0;
  TCNT3  = 0;
  OCR3A  = 399;
  TCCR3B |= (1 << WGM32) | (1 << CS31);
  TIMSK3 |= (1 << OCIE3A);
  sei();
}

void updateForces() {
  // Position des axes virtuels utilisés par le moteur d'effets FFB
  Joystick.setXAxis((int)((throttle * 1.28f) / 2.0f));
  Joystick.setYAxis((int)((brake * 1.11f) / 2.0f));

  // Index 0 = Accélérateur (Throttle), Index 1 = Frein (Brake)
  loadEffectParams(0, throttle, MAX_THROTTLE);
  loadEffectParams(1, brake, MAX_BRAKE);

  Joystick.setEffectParams(myEffectParams);
  Joystick.getForce(forces);

  // Application de l'inversion de polarité par canal si configurée
#if FFB_INVERT_THROTTLE
  forces[0] = -forces[0];
#endif
#if FFB_INVERT_BRAKE
  forces[1] = -forces[1];
#endif

#if FFB_ENABLE > 1
  // forces[0] -> Accélérateur, forces[1] -> Frein
  uint8_t pwmThrottle = (uint8_t)constrain(abs(forces[0]), 0, 255);
  uint8_t pwmBrake    = (uint8_t)constrain(abs(forces[1]), 0, 255);

  analogWrite(Motor_Throttle_Pin, pwmThrottle);
  analogWrite(Motor_Brake_Pin, pwmBrake);
#endif
}

// Interruption de réception des rapports USB PID
ISR(TIMER3_COMPA_vect) {
  Joystick.getUSBPID();
}

#endif // FFB_ENABLE > 0

// ============================================================================
// FONCTION DE DÉBOGAGE SÉRIE
// ============================================================================
#if DEBUG
const char* nomsBoutons[15] = {
  "Croix", "Rond", "Carre", "Start", "R1",
  "Triangle", "R2", "Select", "PS", "Bas",
  "L1", "Droite", "Gauche", "Haut", "L2"
};

void debug() {
#if DEBUGBUT
  Serial.print(F("ID: 0x"));
  Serial.print(wheelIdByte, HEX);
  Serial.print(F(" | boutonMask: "));
  char bufHex[5];
  snprintf(bufHex, sizeof(bufHex), "%04X", boutonMask);
  Serial.print(bufHex);

  for (int i = 0; i < 15; i++) {
    Serial.print(F(" | "));
    Serial.print(nomsBoutons[i]);
    Serial.print(F(" ["));
    Serial.print(((boutonMask >> i) & 0x1) ? 'X' : ' ');
    Serial.print(']');
  }
  Serial.print(F(" | Hat: "));
  Serial.println(HatAngle);
#endif

#if DEBUGAXIS
  static int lastT = -1, lastB = -1;
  if (throttle != lastT || brake != lastB) {
    lastT = throttle;
    lastB = brake;
    Serial.print(F("Axis T="));
    Serial.print(throttle);
    Serial.print(F(" B="));
    Serial.println(brake);
  }
#endif

#if DEBUGFORCE && FFB_ENABLE > 0
  if (forces[0] || forces[1]) {
    Serial.print(F("FFB: T="));
    Serial.print(forces[0]);
    Serial.print(F(" B="));
    Serial.println(forces[1]);
  }
#endif
}
#endif // DEBUG

// ============================================================================
// SETUP
// ============================================================================
void setup() {
  pinMode(SCK_Pin, OUTPUT);
  pinMode(nCS_Pin, OUTPUT);
  pinMode(MISO_Pin, INPUT);
  pinMode(Throttle_Pin, INPUT);
  pinMode(Brake_Pin, INPUT);

  digitalWrite(SCK_Pin, LOW);
  digitalWrite(nCS_Pin, HIGH);

#if FFB_ENABLE > 0
  pinMode(Motor_Throttle_Pin, OUTPUT);
  pinMode(Motor_Brake_Pin, OUTPUT);
  analogWrite(Motor_Throttle_Pin, 0);
  analogWrite(Motor_Brake_Pin, 0);
#endif

  Joystick.setThrottleRange(-32767, 32767);
  Joystick.setBrakeRange(-32767, 32767);

#if FILTER_MODE > 0
  initFilter();
#endif

#if DEBUG
  Serial.begin(115200);
#endif

  // autoSendState = false : l'envoi HID est piloté précisément à 1 kHz dans loop()
  Joystick.begin(false);

#if FFB_ENABLE > 0
  FFB_init();
#endif

  lastReportMicros = micros();
}

// ============================================================================
// BOUCLE PRINCIPALE CADENCÉE À 1 KHZ (1000 µS)
// ============================================================================
void loop() {
  unsigned long now = micros();

  // Soustraction non signée insensible au débordement de micros() (~70 min)
  if ((unsigned long)(now - lastReportMicros) >= USB_REPORT_INTERVAL_US) {
    lastReportMicros += USB_REPORT_INTERVAL_US;

    // Garde-fou : évite un rattrapage en rafale si une tâche (ex. Serial) a retardé le cycle
    if ((unsigned long)(now - lastReportMicros) >= USB_REPORT_INTERVAL_US) {
      lastReportMicros = now;
    }

    updateAxes();
    updateButtons();
    Joystick.sendState();

#if FFB_ENABLE > 0
    updateForces();
#endif

#if DEBUG
    debug();
#endif
  }
}