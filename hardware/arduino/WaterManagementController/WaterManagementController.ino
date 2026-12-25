/*
  Smart House Water Monitoring — Arduino control-logic scaffold

  This project does not specify the controller board, sensor model, wiring,
  pump topology, display, or communication protocol. Keep the adapter below
  disabled until those details and the physical safety circuit are verified.

  The default implementation returns no sensor data and keeps pump commands
  disabled. It never fabricates a reading or claims a pump is running.
*/
#include <Arduino.h>

namespace WaterProject {

// Demonstration thresholds only. Confirm and configure for the real installation.
constexpr float UPPER_START_PERCENT = 22.0f;
constexpr float UPPER_TARGET_PERCENT = 90.0f;
constexpr unsigned long SAMPLE_INTERVAL_MS = 1000UL;
constexpr bool HARDWARE_ADAPTER_CONFIGURED = false;
constexpr bool PUMP_PATH_CONFIGURED = false;

enum class Mode : uint8_t { Manual, Automatic };

struct TankReading {
  bool healthy;
  float percent;
};

struct TankSnapshot {
  TankReading ground;
  TankReading upper;
};

Mode mode = Mode::Manual;  // Safe initial operating mode.
bool pumpCommanded = false;
bool manualRequestPending = false;
bool manualPumpRequest = false;
unsigned long lastSampleAt = 0;

/*
  Hardware adapter hooks
  ----------------------
  Replace these only after confirming the actual components and electrical
  design. Convert sensor output into a documented 0..100 tank percentage in
  the driver, and return false on invalid/disconnected sensor data.
*/
bool readTankSnapshot(TankSnapshot &snapshot) {
  (void)snapshot;
  return false;  // Not connected: fail closed.
}

bool readPumpRunning(bool &running) {
  (void)running;
  return false;  // No verified pump feedback driver.
}

void initializePumpOutputSafe() {
  // TODO: configure the confirmed output and force the electrically safe OFF state.
}

void writePumpOutput(bool run) {
  (void)run;
  // TODO: drive the verified pump-control circuit. Never bypass safety hardware.
}

void showLocalStatus(const TankSnapshot *snapshot, bool sensorError, bool pumpRunning) {
  (void)snapshot;
  (void)sensorError;
  (void)pumpRunning;
  // TODO: connect the actual LCD/buzzer interface if present in the build.
}

void serviceProjectCommunications(const TankSnapshot *snapshot, bool sensorError,
                                  bool pumpRunning) {
  (void)snapshot;
  (void)sensorError;
  (void)pumpRunning;
  // TODO: add only the verified Wi-Fi/GSM modules and their documented protocol.
}

void stopPump() {
  writePumpOutput(false);
  pumpCommanded = false;
}

// These entry points are for a future, verified local/UI communications adapter.
// No serial, HTTP, MQTT, or GSM command protocol is assumed here.
void setMode(Mode requestedMode) {
  mode = requestedMode;
  if (mode == Mode::Automatic) {
    stopPump();  // Require the automatic state machine to re-evaluate safely.
  }
}

void requestManualPump(bool run) {
  manualPumpRequest = run;
  manualRequestPending = true;
}

bool validReading(const TankReading &reading) {
  return reading.healthy && reading.percent >= 0.0f && reading.percent <= 100.0f;
}

void evaluateAndApply(const TankSnapshot &snapshot) {
  if (!validReading(snapshot.ground) || !validReading(snapshot.upper)) {
    stopPump();
    showLocalStatus(nullptr, true, false);
    serviceProjectCommunications(nullptr, true, false);
    return;
  }

  // This is a wiring/topology guard, not a pump driver. Leave false until the
  // actual source-to-destination arrangement and safety circuit are confirmed.
  if (!PUMP_PATH_CONFIGURED) {
    stopPump();
    showLocalStatus(&snapshot, false, false);
    serviceProjectCommunications(&snapshot, false, false);
    return;
  }

  bool requestedRun = pumpCommanded;
  if (mode == Mode::Automatic) {
    if (!pumpCommanded && snapshot.upper.percent <= UPPER_START_PERCENT) {
      requestedRun = true;
    } else if (pumpCommanded && snapshot.upper.percent >= UPPER_TARGET_PERCENT) {
      requestedRun = false;
    }
  } else if (manualRequestPending) {
    requestedRun = manualPumpRequest;
    manualRequestPending = false;
  }

  // Server/state-machine checks mirrored on the controller as a second guard.
  if (requestedRun && snapshot.ground.percent <= 0.0f) requestedRun = false;
  if (requestedRun && snapshot.upper.percent >= 100.0f) requestedRun = false;

  if (requestedRun != pumpCommanded) {
    writePumpOutput(requestedRun);
    pumpCommanded = requestedRun;
  }

  bool feedback = false;
  const bool feedbackAvailable = readPumpRunning(feedback);
  showLocalStatus(&snapshot, false, feedbackAvailable && feedback);
  serviceProjectCommunications(&snapshot, false, feedbackAvailable && feedback);
}

}  // namespace WaterProject

void setup() {
  WaterProject::initializePumpOutputSafe();
  WaterProject::stopPump();
}

void loop() {
  const unsigned long now = millis();
  if (now - WaterProject::lastSampleAt < WaterProject::SAMPLE_INTERVAL_MS) return;
  WaterProject::lastSampleAt = now;

  if (!WaterProject::HARDWARE_ADAPTER_CONFIGURED) {
    WaterProject::stopPump();
    WaterProject::showLocalStatus(nullptr, true, false);
    WaterProject::serviceProjectCommunications(nullptr, true, false);
    return;
  }

  TankSnapshot snapshot{};
  if (!WaterProject::readTankSnapshot(snapshot)) {
    WaterProject::stopPump();
    WaterProject::showLocalStatus(nullptr, true, false);
    WaterProject::serviceProjectCommunications(nullptr, true, false);
    return;
  }
  WaterProject::evaluateAndApply(snapshot);
}
