#include "sleep_tracker.h"
#include "config.h"

SleepTracker::SleepTracker()
    : timelineCount_(0),
      lastTickMs_(0),
      occupiedAccumMs_(0),
      prevOccupied_(false),
      hasPrevOccupied_(false),
      initialized_(false),
      currentBucketStartMin_(-1),
      currentBucketTotalMs_(0),
      currentBucketOccupiedMs_(0),
      currentBucketIndex_(0) {
  summary_.clear("1970-01-01");
  memset(timeline_, 0, sizeof(timeline_));
}

void SleepTracker::begin(const char* dateStr, const DeviceConfig& config) {
  summary_.clear(dateStr);
  syncConfig(config);
  timelineCount_ = 0;
  occupiedAccumMs_ = 0;
  hasPrevOccupied_ = false;
  prevOccupied_ = false;
  currentBucketStartMin_ = -1;
  currentBucketTotalMs_ = 0;
  currentBucketOccupiedMs_ = 0;
  currentBucketIndex_ = 0;
  lastTickMs_ = millis();
  initialized_ = true;
}

void SleepTracker::syncConfig(const DeviceConfig& config) {
  snprintf(summary_.alarmTime, sizeof(summary_.alarmTime), "%02u:%02u",
           config.alarmHour, config.alarmMinute);
  summary_.alarmEnabled = config.alarmEnabled;
  snprintf(summary_.windowStart, sizeof(summary_.windowStart), "%02u:%02u",
           config.sleepWindowStartHour, config.sleepWindowStartMinute);
  snprintf(summary_.windowEnd, sizeof(summary_.windowEnd), "%02u:%02u",
           config.sleepWindowEndHour, config.sleepWindowEndMinute);
  refreshStatus();
}

void SleepTracker::resetForNewDay(const char* newDate, const DeviceConfig& config) {
  begin(newDate, config);
}

void SleepTracker::loadFromCache(const DailyCacheRecord& cache) {
  summary_ = cache.summary;
  timelineCount_ = (cache.timelineCount <= GetUpConfig::MAX_TIMELINE_POINTS)
                       ? cache.timelineCount
                       : GetUpConfig::MAX_TIMELINE_POINTS;
  for (uint8_t i = 0; i < timelineCount_; ++i) {
    timeline_[i] = cache.timeline[i];
  }
  occupiedAccumMs_ = static_cast<uint32_t>(summary_.timeInBedMin) * 60000UL;
  currentBucketStartMin_ = -1;
  currentBucketTotalMs_ = 0;
  currentBucketOccupiedMs_ = 0;
  lastTickMs_ = millis();
  initialized_ = true;
}

void SleepTracker::exportToCache(DailyCacheRecord& cache) const {
  cache.summary = summary_;
  cache.timelineCount = timelineCount_;
  for (uint8_t i = 0; i < timelineCount_; ++i) {
    cache.timeline[i] = timeline_[i];
  }
}

bool SleepTracker::isInSleepWindow(const TimeSnapshot& nowTime,
                                   const DeviceConfig& config) const {
  if (!nowTime.valid) {
    return false;
  }
  const uint16_t nowMin = static_cast<uint16_t>(nowTime.hour * 60 + nowTime.minute);
  const uint16_t startMin =
      static_cast<uint16_t>(config.sleepWindowStartHour * 60 + config.sleepWindowStartMinute);
  const uint16_t endMin =
      static_cast<uint16_t>(config.sleepWindowEndHour * 60 + config.sleepWindowEndMinute);

  if (startMin == endMin) {
    return true; // Janela de 24h
  }
  if (startMin < endMin) {
    return nowMin >= startMin && nowMin < endMin;
  }
  // Janela que cruza a meia-noite (ex.: 23:00 -> 07:30)
  return nowMin >= startMin || nowMin < endMin;
}

void SleepTracker::updateBucketLabel(uint8_t index, uint16_t bucketStartMinuteOfDay) {
  const uint8_t h = static_cast<uint8_t>((bucketStartMinuteOfDay / 60) % 24);
  const uint8_t m = static_cast<uint8_t>(bucketStartMinuteOfDay % 60);
  snprintf(timeline_[index].timeLabel, sizeof(timeline_[index].timeLabel),
           "%02u:%02u", h, m);
}

uint8_t SleepTracker::findOrCreateBucket(uint8_t hour, uint8_t minute) {
  const uint16_t bucketSize = GetUpConfig::TIMELINE_BUCKET_MINUTES;
  const uint16_t minuteOfDay = static_cast<uint16_t>(hour * 60 + minute);
  const uint16_t bucketStart = static_cast<uint16_t>((minuteOfDay / bucketSize) * bucketSize);

  if (currentBucketStartMin_ == static_cast<int16_t>(bucketStart) && timelineCount_ > 0) {
    return currentBucketIndex_;
  }

  // Procura bucket existente com mesmo rotulo "HH:MM"
  char label[6];
  snprintf(label, sizeof(label), "%02u:%02u",
           static_cast<unsigned>((bucketStart / 60) % 24),
           static_cast<unsigned>(bucketStart % 60));

  for (uint8_t i = 0; i < timelineCount_; ++i) {
    if (strcmp(timeline_[i].timeLabel, label) == 0) {
      currentBucketStartMin_ = static_cast<int16_t>(bucketStart);
      currentBucketIndex_ = i;
      currentBucketTotalMs_ = 0;
      currentBucketOccupiedMs_ = 0;
      return i;
    }
  }

  // Cria novo bucket (ou reaproveita o ultimo slot em caso de limite)
  uint8_t idx = 0;
  if (timelineCount_ < GetUpConfig::MAX_TIMELINE_POINTS) {
    idx = timelineCount_++;
  } else {
    // FIFO simples na timeline
    for (uint8_t i = 1; i < GetUpConfig::MAX_TIMELINE_POINTS; ++i) {
      timeline_[i - 1] = timeline_[i];
    }
    idx = GetUpConfig::MAX_TIMELINE_POINTS - 1;
  }

  updateBucketLabel(idx, bucketStart);
  timeline_[idx].occupancyPct = 0;
  timeline_[idx].movementEvents = 0;

  currentBucketStartMin_ = static_cast<int16_t>(bucketStart);
  currentBucketIndex_ = idx;
  currentBucketTotalMs_ = 0;
  currentBucketOccupiedMs_ = 0;
  return idx;
}

void SleepTracker::refreshStatus() {
  if (summary_.alarmDismissedAt[0] != '\0') {
    strlcpy(summary_.status, "completed", sizeof(summary_.status));
  } else if (summary_.alarmTriggeredAt[0] != '\0') {
    strlcpy(summary_.status, "active", sizeof(summary_.status));
  } else if (!summary_.alarmEnabled) {
    strlcpy(summary_.status, "none", sizeof(summary_.status));
  } else {
    strlcpy(summary_.status, "pending", sizeof(summary_.status));
  }
}

bool SleepTracker::update(const TimeSnapshot& nowTime,
                          const DeviceConfig& config,
                          const PressureReading& reading,
                          uint32_t nowMs) {
  if (!initialized_) {
    begin(nowTime.dateStr, config);
  }

  // Detecta virada de dia para arquivamento FIFO de 7 dias
  if (nowTime.valid && strcmp(summary_.date, nowTime.dateStr) != 0) {
    return true;
  }

  uint32_t deltaMs = nowMs - lastTickMs_;
  lastTickMs_ = nowMs;
  if (deltaMs > 5000UL) {
    deltaMs = 5000UL; // Evita saltos artificiais apos pausas/reconexoes
  }

  const bool inWindow = isInSleepWindow(nowTime, config);
  if (inWindow && deltaMs > 0) {
    const uint8_t idx = findOrCreateBucket(nowTime.hour, nowTime.minute);
    currentBucketTotalMs_ += deltaMs;

    if (reading.occupied) {
      occupiedAccumMs_ += deltaMs;
      currentBucketOccupiedMs_ += deltaMs;
      summary_.timeInBedMin = static_cast<uint16_t>(occupiedAccumMs_ / 60000UL);
    }

    if (currentBucketTotalMs_ > 0) {
      uint32_t pct = (currentBucketOccupiedMs_ * 100UL) / currentBucketTotalMs_;
      if (pct > 100UL) {
        pct = 100UL;
      }
      timeline_[idx].occupancyPct = static_cast<uint8_t>(pct);
    }

    if (reading.movementDetected) {
      summary_.movementEvents++;
      timeline_[idx].movementEvents++;
    }

    if (hasPrevOccupied_ && prevOccupied_ && !reading.occupied) {
      summary_.outOfBedCount++;
    }
  }

  prevOccupied_ = reading.occupied;
  hasPrevOccupied_ = true;
  return false;
}

void SleepTracker::recordAlarmEvent(AlarmEvent event,
                                    const TimeSnapshot& nowTime,
                                    const AlarmFSM& fsm) {
  switch (event) {
    case AlarmEvent::RING_STARTED:
      strlcpy(summary_.alarmTriggeredAt, nowTime.timeStr,
              sizeof(summary_.alarmTriggeredAt));
      summary_.alarmDismissedAt[0] = '\0';
      summary_.falseExitAttempts = 0;
      summary_.wakeLatencySec = 0;
      break;

    case AlarmEvent::RETURNED_BEFORE_CONFIRM:
      summary_.alarmDismissedAt[0] = '\0';
      summary_.falseExitAttempts = fsm.falseExitAttempts();
      break;

    case AlarmEvent::DISMISSED:
      strlcpy(summary_.alarmDismissedAt, nowTime.timeStr,
              sizeof(summary_.alarmDismissedAt));
      summary_.falseExitAttempts = fsm.falseExitAttempts();
      summary_.wakeLatencySec = fsm.lastRingDurationSec();
      break;

    default:
      break;
  }

  refreshStatus();
}
