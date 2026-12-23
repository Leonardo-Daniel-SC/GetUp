#ifndef GETUP_CACHE_SCHEMA_H
#define GETUP_CACHE_SCHEMA_H

#include <Arduino.h>
#include "config.h"

constexpr uint16_t GETUP_CACHE_SCHEMA_VERSION = 1;

// Configuracao persistente de alarme, janela de sono e calibracao do sensor.
// daysOfWeekMask usa bits 0..6 (bit 0 = Domingo, bit 1 = Segunda, ..., bit 6 = Sabado).
struct DeviceConfig {
  bool alarmEnabled;
  uint8_t alarmHour;
  uint8_t alarmMinute;
  uint8_t daysOfWeekMask;

  uint8_t sleepWindowStartHour;
  uint8_t sleepWindowStartMinute;
  uint8_t sleepWindowEndHour;
  uint8_t sleepWindowEndMinute;

  uint16_t pressureOn;
  uint16_t pressureOff;
  int32_t gmtOffsetSec;

  static DeviceConfig defaults() {
    DeviceConfig cfg;
    cfg.alarmEnabled = true;
    cfg.alarmHour = 7;
    cfg.alarmMinute = 0;
    cfg.daysOfWeekMask = 0x3E; // Seg-Sex (bits 1..5)
    cfg.sleepWindowStartHour = 23;
    cfg.sleepWindowStartMinute = 0;
    cfg.sleepWindowEndHour = 7;
    cfg.sleepWindowEndMinute = 30;
    cfg.pressureOn = GetUpConfig::DEFAULT_PRESSURE_ON_THRESHOLD;
    cfg.pressureOff = GetUpConfig::DEFAULT_PRESSURE_OFF_THRESHOLD;
    cfg.gmtOffsetSec = GetUpConfig::DEFAULT_GMT_OFFSET_SEC;
    return cfg;
  }

  bool isDayEnabled(uint8_t dayOfWeek) const {
    if (dayOfWeek > 6) {
      return false;
    }
    return (daysOfWeekMask & (1U << dayOfWeek)) != 0;
  }

  void setDayEnabled(uint8_t dayOfWeek, bool enabled) {
    if (dayOfWeek > 6) {
      return;
    }
    if (enabled) {
      daysOfWeekMask |= static_cast<uint8_t>(1U << dayOfWeek);
    } else {
      daysOfWeekMask &= static_cast<uint8_t>(~(1U << dayOfWeek));
    }
  }
};

// Ponto individual da linha do tempo do monitoramento de sono
struct TimelinePoint {
  char timeLabel[6];       // "HH:MM"
  uint8_t occupancyPct;    // 0..100
  uint16_t movementEvents; // contagem de eventos de movimento no bucket
};

// Resumo diario consolidado para dashboard matinal e exportacao CSV
struct DailySummary {
  char date[11];             // "YYYY-MM-DD"
  char alarmTime[6];         // "HH:MM"
  bool alarmEnabled;
  char windowStart[6];       // "HH:MM"
  char windowEnd[6];         // "HH:MM"
  uint16_t timeInBedMin;
  uint16_t outOfBedCount;
  uint16_t movementEvents;
  char alarmTriggeredAt[9];  // "HH:MM:SS" ou ""
  char alarmDismissedAt[9];  // "HH:MM:SS" ou ""
  uint32_t wakeLatencySec;
  uint16_t falseExitAttempts;
  char status[16];           // "pending", "active", "completed", "missed", "none"

  void clear(const char* dateStr = "1970-01-01") {
    strlcpy(date, dateStr ? dateStr : "1970-01-01", sizeof(date));
    strlcpy(alarmTime, "07:00", sizeof(alarmTime));
    alarmEnabled = false;
    strlcpy(windowStart, "23:00", sizeof(windowStart));
    strlcpy(windowEnd, "07:30", sizeof(windowEnd));
    timeInBedMin = 0;
    outOfBedCount = 0;
    movementEvents = 0;
    alarmTriggeredAt[0] = '\0';
    alarmDismissedAt[0] = '\0';
    wakeLatencySec = 0;
    falseExitAttempts = 0;
    strlcpy(status, "pending", sizeof(status));
  }
};

// Estrutura completa do cache diario serializado em /cache_today.json
struct DailyCacheRecord {
  uint16_t schemaVersion;
  char date[11];
  uint32_t revision;
  char updatedAt[20];        // "YYYY-MM-DDTHH:MM:SS"
  uint32_t invalidationMs;   // tempo gasto na ultima invalidacao/gravacao
  DeviceConfig config;
  DailySummary summary;
  TimelinePoint timeline[GetUpConfig::MAX_TIMELINE_POINTS];
  uint8_t timelineCount;

  void clear(const char* dateStr = "1970-01-01") {
    schemaVersion = GETUP_CACHE_SCHEMA_VERSION;
    strlcpy(date, dateStr ? dateStr : "1970-01-01", sizeof(date));
    revision = 0;
    strlcpy(updatedAt, "1970-01-01T00:00:00", sizeof(updatedAt));
    invalidationMs = 0;
    config = DeviceConfig::defaults();
    summary.clear(date);
    timelineCount = 0;
  }
};

#endif // GETUP_CACHE_SCHEMA_H
