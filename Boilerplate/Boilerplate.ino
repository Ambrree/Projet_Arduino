#include <MPS.h>
#include "config.h"

// ---- Structures de payloads ----
struct __attribute__((packed)) CounterPayload {
  uint32_t value;
};

static_assert(sizeof(CounterPayload) == 4, "CounterPayload = 4 octets");

struct __attribute__((packed)) AnalogPayload {
  uint16_t voltageMilliVolts;
};

static_assert(sizeof(AnalogPayload) == 2, "AnalogPayload = 2 octets");

// ---- Constantes ----
constexpr uint8_t kAnalogInputPin = 4;     // GPIO ADC1 (0 à 4 sur ESP32-C3), à adapter à ton câblage
constexpr uint32_t kAnalogPeriodMs = 500;  // période de lecture/publication de la broche analogique

// ---- Variables globales ----
static CounterPayload counter = {0};
static AnalogPayload analogReading = {0};

// ---- Subjects ----
constexpr mps::Subject kSubHb = mps::makeSubject("hb_" DEVICE_NAME);
constexpr mps::Subject kSubStatusCounter = mps::makeSubject("status_" DEVICE_NAME "_counter");
constexpr mps::Subject kSubCmdResetCounter = mps::makeSubject("cmd_" DEVICE_NAME "_reset_counter");
constexpr mps::Subject kSubStatusAnalog = mps::makeSubject("status_" DEVICE_NAME "_analog");

// ---- Callbacks ----
static void onSessionOpened() {
  Serial.println("Session opened!");
  MPS.publishValue(kSubStatusCounter, counter);
  MPS.publishValue(kSubStatusAnalog, analogReading);
}

static void onSendFailed(uint16_t sequenceNumber, uint32_t subjectId, mps::SendFailureReason, mps::AcknowledgementStatus) {
  Serial.printf("/!\\ envoi %u (subject 0x%08lX) perdu\n", sequenceNumber, (unsigned long)subjectId);
}

static void onCmdReset(const mps::FrameView& message, void*) {
  if (message.payloadLength != 0) return;
  counter.value = 0;
  MPS.publishValue(kSubStatusCounter, counter);
}

// ---- Fonctions appelées par setup/loop ----
void publishHeartbeat(){
  static uint32_t lastHeartbeatTimeMs = 0;
  static const uint16_t kHbPeriod = 1000;
  if(millis() - lastHeartbeatTimeMs >= kHbPeriod) {
    lastHeartbeatTimeMs = millis();
    MPS.publishHeartbeat(kSubHb);
  }
}


void publishAnalogReading() {
  static uint32_t lastAnalogTimeMs = 0;
  if (millis() - lastAnalogTimeMs < kAnalogPeriodMs) return;
  lastAnalogTimeMs = millis();

  analogReading.voltageMilliVolts = analogReadMilliVolts(kAnalogInputPin);
  MPS.publishValue(kSubStatusAnalog, analogReading);
}

// ---- Fonctions Arduino ----
void setup() {
  Serial.begin(115200);
  MPS.setLogOutput(&Serial);

  MPS.setRegisteredCallback(onSessionOpened);
  MPS.setSendFailedCallback(onSendFailed);

  static const uint8_t kUnsetMacAddress[6] = {0, 0, 0, 0, 0, 0};
  if(memcmp(kGatewayMacAddress, kUnsetMacAddress, 6) == 0) {
    Serial.println("MPS: renseignez kGatewayMacAddress dans config.h (adresse affichee par l'IHM)");
    return;
  }

  MPS.on(kSubCmdResetCounter, onCmdReset);

  if(!MPS.begin(kGatewayMacAddress, DEVICE_NAME, kWifiChannel)) Serial.println("MPS: demarrage impossible");
}

void loop() {
  MPS.loop();

  publishHeartbeat();
  publishAnalogReading();

  static uint32_t lastCounterTimeMs = 0;
  if (millis() - lastCounterTimeMs >= 2000) {
    lastCounterTimeMs = millis();
    counter.value++;
    MPS.publishValue(kSubStatusCounter, counter);
  }
}