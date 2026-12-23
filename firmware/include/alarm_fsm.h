#ifndef GETUP_ALARM_FSM_H
#define GETUP_ALARM_FSM_H

#include <Arduino.h>
#include "cache_schema.h"

// Estados oficiais da v1.0 (sem soneca e sem botao fisico)
enum class AlarmState : uint8_t {
  IDLE = 0,
  ARMED,
  RINGING,
  EXIT_CONFIRMATION,
  DISMISSED
};

// Eventos observaveis produzidos pela FSM para integracao com cache e sleep_tracker
enum class AlarmEvent : uint8_t {
  NONE = 0,
  ARMED,
  RING_STARTED,
  EXIT_TIMER_STARTED,
  RETURNED_BEFORE_CONFIRM,
  DISMISSED,
  DISARMED
};

struct TimeSnapshot {
  bool valid;
  uint16_t year;
  uint8_t month;
  uint8_t day;
  uint8_t dayOfWeek; // 0=Dom .. 6=Sab
  uint8_t hour;
  uint8_t minute;
  uint8_t second;
  char dateStr[11];  // "YYYY-MM-DD"
  char timeStr[9];   // "HH:MM:SS"
};

class AlarmFSM {
public:
  AlarmFSM();

  void begin(uint32_t nowMs);

  // Atualiza a maquina de estados; deve ser chamada continuamente no loop().
  // Retorna o ultimo evento relevante ocorrido nesta iteracao (se houver).
  AlarmEvent update(const TimeSnapshot& nowTime,
                    const DeviceConfig& config,
                    bool bedOccupied,
                    uint32_t nowMs);

  // Chamado imediatamente apos alteracoes de configuracao via HTTP para
  // invalidar armamento antigo e reavaliar transicao IDLE <-> ARMED.
  AlarmEvent onConfigChanged(const TimeSnapshot& nowTime,
                             const DeviceConfig& config,
                             uint32_t nowMs);

  AlarmState state() const { return state_; }
  const char* stateName() const { return stateToString(state_); }
  static const char* stateToString(AlarmState st);

  bool isBuzzerActive() const { return buzzerActive_; }
  uint32_t exitElapsedMs(uint32_t nowMs) const;
  uint32_t exitRemainingMs(uint32_t nowMs) const;
  uint32_t relapseElapsedMs(uint32_t nowMs) const;
  uint32_t relapseRemainingMs(uint32_t nowMs) const;
  uint16_t falseExitAttempts() const { return falseExitAttempts_; }
  uint32_t lastRingDurationSec() const { return lastRingDurationSec_; }
  const char* lastTriggeredAt() const { return lastTriggeredAt_; }
  const char* lastDismissedAt() const { return lastDismissedAt_; }

  void resetDailyCounters();

private:
  void transitionTo(AlarmState nextState, uint32_t nowMs);
  void updateBuzzer(uint32_t nowMs);
  void setBuzzerOutput(bool on, uint16_t freqHz);
  bool isScheduleMatchToday(const TimeSnapshot& nowTime, const DeviceConfig& config) const;
  bool isExactAlarmMinute(const TimeSnapshot& nowTime, const DeviceConfig& config) const;
  bool wasAlreadyHandledThisMinute(const TimeSnapshot& nowTime) const;

  AlarmState state_;
  uint32_t stateEnteredMs_;
  uint32_t exitStartMs_;
  uint32_t ringStartMs_;
  uint32_t dismissedAtMs_;
  uint32_t lastBuzzerToggleMs_;
  bool buzzerOutputOn_;
  bool buzzerActive_;

  uint16_t falseExitAttempts_;
  uint32_t lastRingDurationSec_;
  char lastTriggeredAt_[9];
  char lastDismissedAt_[9];

  // Protecao contra redisparo no mesmo minuto apos DISMISSED
  char lastDismissedDate_[11];
  int16_t lastDismissedMinuteOfDay_;
};

#endif // GETUP_ALARM_FSM_H
