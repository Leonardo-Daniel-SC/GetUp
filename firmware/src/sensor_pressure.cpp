#include "sensor_pressure.h"

PressureSensor::PressureSensor()
    : pin_(GetUpConfig::PIN_FSR),
      onThreshold_(GetUpConfig::DEFAULT_PRESSURE_ON_THRESHOLD),
      offThreshold_(GetUpConfig::DEFAULT_PRESSURE_OFF_THRESHOLD),
      sampleIndex_(0),
      sampleCount_(0),
      lastRaw_(0),
      lastFiltered_(0),
      prevFilteredForMove_(0),
      occupied_(false),
      candidateOccupied_(false),
      candidateSinceMs_(0),
      lastTransitionMs_(0),
      lastSampleMs_(0),
      lastMovementMs_(0) {
  memset(samples_, 0, sizeof(samples_));
}

void PressureSensor::begin(uint8_t pin) {
  pin_ = pin;
  analogReadResolution(GetUpConfig::ADC_RESOLUTION_BITS);

  const uint16_t initial = static_cast<uint16_t>(analogRead(pin_));
  for (uint8_t i = 0; i < GetUpConfig::SENSOR_AVG_SAMPLES; ++i) {
    samples_[i] = initial;
  }
  sampleIndex_ = 0;
  sampleCount_ = GetUpConfig::SENSOR_AVG_SAMPLES;

  lastRaw_ = initial;
  lastFiltered_ = initial;
  prevFilteredForMove_ = initial;
  occupied_ = (initial >= onThreshold_);
  candidateOccupied_ = occupied_;
  const uint32_t now = millis();
  candidateSinceMs_ = now;
  lastTransitionMs_ = now;
  lastSampleMs_ = now;
  lastMovementMs_ = now;
}

void PressureSensor::setThresholds(uint16_t onThreshold, uint16_t offThreshold) {
  if (onThreshold > offThreshold && onThreshold <= 4095) {
    onThreshold_ = onThreshold;
    offThreshold_ = offThreshold;
  }
}

PressureReading PressureSensor::update(uint32_t nowMs) {
  PressureReading result{};
  result.raw = lastRaw_;
  result.filtered = lastFiltered_;
  result.occupied = occupied_;
  result.occupancyChanged = false;
  result.movementDetected = false;
  result.lastTransitionMs = lastTransitionMs_;

  if ((nowMs - lastSampleMs_) < GetUpConfig::SENSOR_SAMPLE_INTERVAL_MS) {
    return result;
  }
  lastSampleMs_ = nowMs;

  const uint16_t raw = static_cast<uint16_t>(analogRead(pin_));
  lastRaw_ = raw;

  // Filtro de media movel para suprimir ruido do FSR / potenciometro
  samples_[sampleIndex_] = raw;
  sampleIndex_ = static_cast<uint8_t>((sampleIndex_ + 1) % GetUpConfig::SENSOR_AVG_SAMPLES);
  if (sampleCount_ < GetUpConfig::SENSOR_AVG_SAMPLES) {
    sampleCount_++;
  }

  uint32_t sum = 0;
  for (uint8_t i = 0; i < sampleCount_; ++i) {
    sum += samples_[i];
  }
  const uint16_t filtered = static_cast<uint16_t>(sum / sampleCount_);
  lastFiltered_ = filtered;

  // Deteccao de movimentacao (variacao significativa enquanto ha pressao)
  const int16_t delta = static_cast<int16_t>(filtered) - static_cast<int16_t>(prevFilteredForMove_);
  const int16_t absDelta = (delta < 0) ? static_cast<int16_t>(-delta) : delta;
  if (occupied_ && absDelta >= GetUpConfig::MOVEMENT_DELTA_THRESHOLD &&
      (nowMs - lastMovementMs_) >= GetUpConfig::MOVEMENT_COOLDOWN_MS) {
    result.movementDetected = true;
    lastMovementMs_ = nowMs;
  }
  prevFilteredForMove_ = filtered;

  // Histerese para evitar oscilacao perto do limiar
  bool desiredOccupied = occupied_;
  if (!occupied_ && filtered >= onThreshold_) {
    desiredOccupied = true;
  } else if (occupied_ && filtered <= offThreshold_) {
    desiredOccupied = false;
  }

  // Debounce temporal antes de confirmar mudanca de ocupacao
  if (desiredOccupied != candidateOccupied_) {
    candidateOccupied_ = desiredOccupied;
    candidateSinceMs_ = nowMs;
  } else if (candidateOccupied_ != occupied_ &&
             (nowMs - candidateSinceMs_) >= GetUpConfig::SENSOR_DEBOUNCE_MS) {
    occupied_ = candidateOccupied_;
    lastTransitionMs_ = nowMs;
    result.occupancyChanged = true;
  }

  result.raw = lastRaw_;
  result.filtered = lastFiltered_;
  result.occupied = occupied_;
  result.lastTransitionMs = lastTransitionMs_;
  return result;
}
