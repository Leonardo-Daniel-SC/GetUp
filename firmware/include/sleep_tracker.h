#ifndef GETUP_SLEEP_TRACKER_H
#define GETUP_SLEEP_TRACKER_H

#include <Arduino.h>
#include "alarm_fsm.h"
#include "cache_schema.h"
#include "sensor_pressure.h"

class SleepTracker {
public:
  SleepTracker();

  void begin(const char* dateStr, const DeviceConfig& config);

  // Atualiza acumuladores de ocupacao, saidas da cama e movimentacao dentro da janela.
  // Retorna true se o dia virou (data mudou) e o dia anterior deve ser arquivado (FIFO).
  bool update(const TimeSnapshot& nowTime,
              const DeviceConfig& config,
              const PressureReading& reading,
              uint32_t nowMs);

  void recordAlarmEvent(AlarmEvent event,
                        const TimeSnapshot& nowTime,
                        const AlarmFSM& fsm);

  void syncConfig(const DeviceConfig& config);
  void loadFromCache(const DailyCacheRecord& cache);
  void exportToCache(DailyCacheRecord& cache) const;
  void resetForNewDay(const char* newDate, const DeviceConfig& config);

  const DailySummary& summary() const { return summary_; }
  const TimelinePoint* timeline() const { return timeline_; }
  uint8_t timelineCount() const { return timelineCount_; }
  bool isInSleepWindow(const TimeSnapshot& nowTime, const DeviceConfig& config) const;

private:
  uint8_t findOrCreateBucket(uint8_t hour, uint8_t minute);
  void updateBucketLabel(uint8_t index, uint16_t bucketStartMinuteOfDay);
  void refreshStatus();

  DailySummary summary_;
  TimelinePoint timeline_[GetUpConfig::MAX_TIMELINE_POINTS];
  uint8_t timelineCount_;

  uint32_t lastTickMs_;
  uint32_t occupiedAccumMs_;
  bool prevOccupied_;
  bool hasPrevOccupied_;
  bool initialized_;

  // Estatisticas do bucket corrente para calculo preciso de ocupacao (%)
  int16_t currentBucketStartMin_;
  uint32_t currentBucketTotalMs_;
  uint32_t currentBucketOccupiedMs_;
  uint8_t currentBucketIndex_;
};

#endif // GETUP_SLEEP_TRACKER_H
