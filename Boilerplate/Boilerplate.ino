/**
 * @file Boilerplate.ino
 * @brief Capteur connecté du groupe C (sensor_c) : ESP32-C3 relié à la passerelle MPS du TP.
 *
 * @details Le capteur publie un compteur, la tension lue sur une broche analogique, la température et
 * l'humidité du DHT11, ainsi que l'état et la couleur de la LED RGB intégrée. Il reçoit la remise à zéro
 * du compteur, l'allumage et l'extinction de la LED (cmd_) et sa couleur (set_). Le contrat de chaque
 * subject (champs, types, unités, tailles) est décrit dans le README.md.
 */
#include <MPS.h>
#include "config.h"

// ---- Structures de payloads ----

/// Compteur de la mise en route, incrémenté à chaque période.
struct __attribute__((packed)) CounterPayload {
  uint32_t count;  ///< Nombre de périodes écoulées depuis le démarrage ou la dernière remise à zéro
};
static_assert(sizeof(CounterPayload) == 4, "CounterPayload = 4 octets");

/// Tension lue sur la broche analogique.
struct __attribute__((packed)) AnalogVoltagePayload {
  uint16_t voltageMilliVolts;  ///< Tension, en millivolts
};
static_assert(sizeof(AnalogVoltagePayload) == 2, "AnalogVoltagePayload = 2 octets");

/// Température et humidité mesurées par le DHT11.
struct __attribute__((packed)) ClimatePayload {
  int16_t temperatureCentiDegrees;  ///< Température, en centièmes de degré Celsius (signée)
  uint8_t humidityPercent;          ///< Humidité relative, en %
};
static_assert(sizeof(ClimatePayload) == 3, "ClimatePayload = 3 octets");

/// État d'allumage de la LED RGB.
struct __attribute__((packed)) LedStatePayload {
  uint8_t isOn;  ///< 0 : éteinte, 1 : allumée
};
static_assert(sizeof(LedStatePayload) == 1, "LedStatePayload = 1 octet");

/// Couleur de la LED RGB : même format pour le set_ et le status_ correspondant.
struct __attribute__((packed)) LedColorPayload {
  uint8_t red;    ///< Composante rouge, de 0 à 255
  uint8_t green;  ///< Composante verte, de 0 à 255
  uint8_t blue;   ///< Composante bleue, de 0 à 255
};
static_assert(sizeof(LedColorPayload) == 3, "LedColorPayload = 3 octets");

// ---- Constantes ----

constexpr uint32_t kSerialBaudRate = 115200;  ///< Débit du moniteur série
constexpr uint32_t kHeartbeatPeriodMs = 1000;  ///< Période du heartbeat (l'IHM le déclare perdu après 3,5 s)
constexpr uint32_t kCounterPeriodMs = 2000;    ///< Période d'incrément et de publication du compteur

constexpr uint8_t kAnalogInputPin = 4;       ///< GPIO4 (ADC1), non câblée : la valeur flotte, ce qui prouve la lecture
constexpr uint32_t kAnalogPeriodMs = 500;    ///< Période de lecture et de publication de la tension

constexpr uint8_t kLedPin = 2;  ///< LED SK6812 intégrée, sérigraphiée « G2 »
constexpr uint8_t kLedOff = 0;  ///< Valeur de LedStatePayload::isOn quand la LED est éteinte
constexpr uint8_t kLedOn = 1;   ///< Valeur de LedStatePayload::isOn quand la LED est allumée
constexpr LedColorPayload kDefaultLedColor = {255, 255, 255};  ///< Couleur au démarrage : blanc
constexpr LedColorPayload kBlackLedColor = {0, 0, 0};          ///< Couleur envoyée pour éteindre la LED

constexpr uint8_t kDhtPin = 0;                    ///< Capteur DHT11, sérigraphié « G0 »
constexpr uint32_t kClimatePeriodMs = 2000;       ///< Le DHT11 accepte au plus une mesure par seconde
constexpr uint32_t kDhtStartSignalMs = 20;        ///< Niveau bas qui réveille le DHT11 (18 ms minimum)
constexpr uint32_t kDhtPulseTimeoutUs = 300;      ///< Au-delà, le DHT11 ne répond pas (un bit dure 120 µs au plus)
constexpr uint32_t kDhtBitOneThresholdUs = 50;    ///< Niveau haut d'un bit : 26-28 µs pour un 0, 70 µs pour un 1
constexpr uint8_t kDhtFrameBytes = 5;             ///< Trame : humidité (2 octets), température (2), somme de contrôle (1)
constexpr uint8_t kBitsPerByte = 8;
constexpr uint8_t kDhtFrameBits = kDhtFrameBytes * kBitsPerByte;
constexpr uint8_t kDhtHumidityIndex = 0;          ///< Octet de la partie entière de l'humidité
constexpr uint8_t kDhtTemperatureIndex = 2;       ///< Octet de la partie entière de la température
constexpr uint8_t kDhtTemperatureTenthsIndex = 3; ///< Octet des dixièmes de degré (bit 7 : signe négatif)
constexpr uint8_t kDhtChecksumIndex = 4;          ///< Octet de la somme de contrôle
constexpr uint8_t kDhtNegativeTemperatureMask = 0x80;
constexpr uint8_t kDhtTemperatureTenthsMask = 0x7F;
constexpr int16_t kCentiDegreesPerDegree = 100;
constexpr int16_t kCentiDegreesPerTenth = 10;

// ---- Variables globales ----

static CounterPayload counter = {0};
static AnalogVoltagePayload analogVoltage = {0};
static ClimatePayload climate = {0, 0};
static bool hasClimateMeasurement = false;  // pas de 0 °C publié avant la première vraie mesure
static LedStatePayload ledState = {kLedOff};
static LedColorPayload ledColor = kDefaultLedColor;
static bool isDhtStartSignalActive = false;
static uint32_t dhtStartSignalTimeMs = 0;

// ---- Subjects ----

constexpr mps::Subject kSubHb = mps::makeSubject("hb_" DEVICE_NAME);
constexpr mps::Subject kSubStatusCounter = mps::makeSubject("status_" DEVICE_NAME "_counter");
constexpr mps::Subject kSubCmdResetCounter = mps::makeSubject("cmd_" DEVICE_NAME "_reset_counter");
constexpr mps::Subject kSubStatusAnalogVoltage = mps::makeSubject("status_" DEVICE_NAME "_analog_voltage");
constexpr mps::Subject kSubStatusClimate = mps::makeSubject("status_" DEVICE_NAME "_climate");
constexpr mps::Subject kSubStatusLedState = mps::makeSubject("status_" DEVICE_NAME "_led_state");
constexpr mps::Subject kSubCmdTurnOnLed = mps::makeSubject("cmd_" DEVICE_NAME "_turn_on_led");
constexpr mps::Subject kSubCmdTurnOffLed = mps::makeSubject("cmd_" DEVICE_NAME "_turn_off_led");
constexpr mps::Subject kSubSetLedColor = mps::makeSubject("set_" DEVICE_NAME "_led_color");
constexpr mps::Subject kSubStatusLedColor = mps::makeSubject("status_" DEVICE_NAME "_led_color");

// ---- Fonctions utilitaires ----

/// Envoie à la LED l'état et la couleur mémorisés : éteinte, elle reçoit du noir et garde sa couleur en mémoire.
static void applyLed() {
  const LedColorPayload& shownColor = (ledState.isOn == kLedOn) ? ledColor : kBlackLedColor;
  rgbLedWrite(kLedPin, shownColor.red, shownColor.green, shownColor.blue);
}

/// Mesure la durée du prochain niveau haut envoyé par le DHT11, en µs ; 0 si le capteur ne répond pas.
static uint32_t measureDhtHighPulseUs() {
  return pulseIn(kDhtPin, HIGH, kDhtPulseTimeoutUs);
}

/**
 * @brief Lit la trame du DHT11 juste après son signal de réveil et la convertit.
 * @details La lecture du signal dure environ 4 ms, sous la limite de 10 ms imposée par MPS.loop() :
 * c'est la mesure elle-même, pas une attente. La longue partie (le réveil de 20 ms) est faite sans
 * bloquer par updateClimateMeasurement().
 * @param measurement Reçoit la mesure si la trame est valide.
 * @return false si le capteur ne répond pas ou si la somme de contrôle est fausse.
 */
static bool readDhtMeasurement(ClimatePayload* measurement) {
  uint8_t frame[kDhtFrameBytes] = {0};
  pinMode(kDhtPin, INPUT_PULLUP);  // relâche la ligne : le DHT11 répond par un niveau bas puis un niveau haut
  if (measureDhtHighPulseUs() == 0) return false;

  for (uint8_t bitIndex = 0; bitIndex < kDhtFrameBits; bitIndex++) {
    const uint32_t highPulseUs = measureDhtHighPulseUs();
    if (highPulseUs == 0) return false;
    uint8_t& currentByte = frame[bitIndex / kBitsPerByte];
    currentByte <<= 1;
    if (highPulseUs > kDhtBitOneThresholdUs) currentByte |= 1;
  }

  uint8_t checksum = 0;
  for (uint8_t byteIndex = 0; byteIndex < kDhtChecksumIndex; byteIndex++) checksum += frame[byteIndex];
  if (checksum != frame[kDhtChecksumIndex]) return false;

  const uint8_t tenthsByte = frame[kDhtTemperatureTenthsIndex];
  int16_t temperatureCentiDegrees = frame[kDhtTemperatureIndex] * kCentiDegreesPerDegree
                                    + (tenthsByte & kDhtTemperatureTenthsMask) * kCentiDegreesPerTenth;
  if (tenthsByte & kDhtNegativeTemperatureMask) temperatureCentiDegrees = -temperatureCentiDegrees;

  measurement->temperatureCentiDegrees = temperatureCentiDegrees;
  measurement->humidityPercent = frame[kDhtHumidityIndex];
  return true;
}

/// Republie tout l'état du capteur : la passerelle ne garde aucun message, l'IHM repart de zéro à chaque session.
static void publishFullState() {
  MPS.publishValue(kSubStatusCounter, counter);
  MPS.publishValue(kSubStatusAnalogVoltage, analogVoltage);
  if (hasClimateMeasurement) MPS.publishValue(kSubStatusClimate, climate);
  MPS.publishValue(kSubStatusLedState, ledState);
  MPS.publishValue(kSubStatusLedColor, ledColor);
}

// ---- Callbacks ----

/// Appelé à l'ouverture de la session avec la passerelle.
static void onSessionOpened() {
  Serial.println("Session opened!");
  publishFullState();
}

/// Appelé quand un envoi est définitivement perdu : signalé sur le port série, sans republier ici.
static void onSendFailed(uint16_t sequenceNumber, uint32_t subjectId, mps::SendFailureReason, mps::AcknowledgementStatus) {
  Serial.printf("/!\\ envoi %u (subject 0x%08lX) perdu\n", sequenceNumber, (unsigned long)subjectId);
}

/// Remet le compteur à zéro et confirme la nouvelle valeur par son status_.
static void onCmdResetCounter(const mps::FrameView& message, void*) {
  if (message.payloadLength != 0) return;
  counter.count = 0;
  MPS.publishValue(kSubStatusCounter, counter);
}

/// Allume la LED avec la couleur mémorisée et confirme par status_led_state.
static void onCmdTurnOnLed(const mps::FrameView& message, void*) {
  if (message.payloadLength != 0) return;
  ledState.isOn = kLedOn;
  applyLed();
  MPS.publishValue(kSubStatusLedState, ledState);
}

/// Éteint la LED et confirme par status_led_state.
static void onCmdTurnOffLed(const mps::FrameView& message, void*) {
  if (message.payloadLength != 0) return;
  ledState.isOn = kLedOff;
  applyLed();
  MPS.publishValue(kSubStatusLedState, ledState);
}

/// Applique la couleur choisie par l'IHM et confirme par status_led_color (même si la LED est éteinte).
static void onSetLedColor(const mps::FrameView& message, void*) {
  LedColorPayload requestedColor;
  if (!mps::readPayloadAs(message, &requestedColor)) return;
  ledColor = requestedColor;
  applyLed();
  MPS.publishValue(kSubStatusLedColor, ledColor);
}

// ---- Fonctions appelées par loop ----

/// Publie le heartbeat à intervalle régulier : s'il s'arrête, l'IHM sait que loop() est bloquée.
static void publishHeartbeatIfDue() {
  static uint32_t lastHeartbeatTimeMs = 0;
  if (millis() - lastHeartbeatTimeMs < kHeartbeatPeriodMs) return;
  lastHeartbeatTimeMs = millis();
  MPS.publishHeartbeat(kSubHb);
}

/// Incrémente et publie le compteur de la mise en route.
static void publishCounterIfDue() {
  static uint32_t lastCounterTimeMs = 0;
  if (millis() - lastCounterTimeMs < kCounterPeriodMs) return;
  lastCounterTimeMs = millis();
  counter.count++;
  MPS.publishValue(kSubStatusCounter, counter);
}

/// Lit la tension de la broche analogique et la publie.
static void publishAnalogVoltageIfDue() {
  static uint32_t lastAnalogTimeMs = 0;
  if (millis() - lastAnalogTimeMs < kAnalogPeriodMs) return;
  lastAnalogTimeMs = millis();
  analogVoltage.voltageMilliVolts = analogReadMilliVolts(kAnalogInputPin);
  MPS.publishValue(kSubStatusAnalogVoltage, analogVoltage);
}

/**
 * @brief Mène la mesure du DHT11 sans bloquer loop().
 * @details Le réveil du capteur demande un niveau bas de 20 ms : au lieu d'un delay(), on le lance à un
 * tour de loop() et on lit la réponse à un tour suivant, une fois les 20 ms écoulées.
 */
static void updateClimateMeasurement() {
  static uint32_t lastMeasurementTimeMs = 0;
  if (!isDhtStartSignalActive) {
    if (millis() - lastMeasurementTimeMs < kClimatePeriodMs) return;
    lastMeasurementTimeMs = millis();
    pinMode(kDhtPin, OUTPUT);
    digitalWrite(kDhtPin, LOW);
    dhtStartSignalTimeMs = millis();
    isDhtStartSignalActive = true;
    return;
  }
  if (millis() - dhtStartSignalTimeMs < kDhtStartSignalMs) return;
  isDhtStartSignalActive = false;

  ClimatePayload measurement;
  if (!readDhtMeasurement(&measurement)) {
    Serial.println("DHT11 : pas de reponse ou trame invalide, mesure ignoree");
    return;
  }
  climate = measurement;
  hasClimateMeasurement = true;
  MPS.publishValue(kSubStatusClimate, climate);
}

// ---- Fonctions Arduino ----

/// Initialise le matériel, déclare les handlers puis démarre le client MPS.
void setup() {
  Serial.begin(kSerialBaudRate);
  MPS.setLogOutput(&Serial);

  pinMode(kDhtPin, INPUT_PULLUP);  // ligne au repos à l'état haut, comme l'attend le DHT11
  applyLed();                      // état de démarrage connu : LED éteinte, couleur par défaut en mémoire

  MPS.setRegisteredCallback(onSessionOpened);
  MPS.setSendFailedCallback(onSendFailed);

  static const uint8_t kUnsetMacAddress[sizeof(kGatewayMacAddress)] = {0};
  if (memcmp(kGatewayMacAddress, kUnsetMacAddress, sizeof(kGatewayMacAddress)) == 0) {
    Serial.println("MPS: renseignez kGatewayMacAddress dans config.h (adresse affichee par l'IHM)");
    return;
  }

  MPS.on(kSubCmdResetCounter, onCmdResetCounter);
  MPS.on(kSubCmdTurnOnLed, onCmdTurnOnLed);
  MPS.on(kSubCmdTurnOffLed, onCmdTurnOffLed);
  MPS.on(kSubSetLedColor, onSetLedColor);

  if (!MPS.begin(kGatewayMacAddress, DEVICE_NAME, kWifiChannel)) Serial.println("MPS: demarrage impossible");
}

/// Boucle principale : aucune fonction appelée ici n'attend, pour que MPS.loop() tourne toutes les quelques ms.
void loop() {
  MPS.loop();
  publishHeartbeatIfDue();
  publishCounterIfDue();
  publishAnalogVoltageIfDue();
  updateClimateMeasurement();
}
