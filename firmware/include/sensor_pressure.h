#ifndef GETUP_SENSOR_PRESSURE_H
#define GETUP_SENSOR_PRESSURE_H

#include <Arduino.h>
#include "config.h"

struct PressureReading {
  uint16_t raw;
  uint16_t filtered;
  bool occupied;
  bool occupancyChanged;
  bool movementDetected;
  uint32_t lastTransitionMs;
};

class PressureSensor {
public:
  PressureSensor();

  void begin(uint8_t pin = GetUpConfig::PIN_FSR);
  void setThresholds(uint16_t onThreshold, uint16_t offThreshold);
  PressureReading update(uint32_t nowMs);

  bool isOccupied() const { return occupied_; }
  uint16_t rawValue() const { return lastRaw_; }
  uint16_t filteredValue() const { return lastFiltered_; }
  uint16_t onThreshold() const { return onThreshold_; }
  uint16_t offThreshold() const { return offThreshold_; }

private:
  uint8_t pin_;
  uint16_t onThreshold_;
  uint16_t offThreshold_;

  uint16_t samples_[GetUpConfig::SENSOR_AVG_SAMPLES];
  uint8_t sampleIndex_;
  uint8_t sampleCount_;

  uint16_t lastRaw_;
  uint16_t lastFiltered_;
  uint16_t prevFilteredForMove_;

  bool occupied_;
  bool candidateOccupied_;
  uint32_t candidateSinceMs_;
  uint32_t lastTransitionMs_;
  uint32_t lastSampleMs_;
  uint32_t lastMovementMs_;
};

#endif // GETUP_SENSOR_PRESSURE_H
