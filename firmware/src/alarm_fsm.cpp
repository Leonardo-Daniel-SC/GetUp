#include "alarm_fsm.h"
#include "config.h"

namespace {
constexpr uint8_t BUZZER_LEDC_CHANNEL = 0;
constexpr uint8_t BUZZER_LEDC_RESOLUTION = 8;
} // namespace

AlarmFSM::AlarmFSM()
    : state_(AlarmState::IDLE),
      stateEnteredMs_(0),
      exitStartMs_(0),
      ringStartMs_(0),
      dismissedAtMs_(0),
      lastBuzzerToggleMs_(0),
      buzzerOutputOn_(false),
      buzzerActive_(false),
      falseExitAttempts_(0),
      lastRingDurationSec_(0),
      lastDismissedMinuteOfDay_(-1) {
  lastTriggeredAt_[0] = '\0';
  lastDismissedAt_[0] = '\0';
  lastDismissedDate_[0] = '\0';
}

void AlarmFSM::begin(uint32_t nowMs) {
  pinMode(GetUpConfig::PIN_BUZZER, OUTPUT);
  if (GetUpConfig::BUZZER_IS_PASSIVE) {
#if defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3
    ledcAttach(GetUpConfig::PIN_BUZZER, GetUpConfig::BUZZER_FREQ_RING_HZ,
               BUZZER_LEDC_RESOLUTION);
#else
    ledcSetup(BUZZER_LEDC_CHANNEL, GetUpConfig::BUZZER_FREQ_RING_HZ,
              BUZZER_LEDC_RESOLUTION);
    ledcAttachPin(GetUpConfig::PIN_BUZZER, BUZZER_LEDC_CHANNEL);
#endif
  }
  setBuzzerOutput(false, 0);
  state_ = AlarmState::IDLE;
  stateEnteredMs_ = nowMs;
  exitStartMs_ = 0;
  ringStartMs_ = 0;
  dismissedAtMs_ = 0;
  lastBuzzerToggleMs_ = nowMs;
}

const char* AlarmFSM::stateToString(AlarmState st) {
  switch (st) {
    case AlarmState::IDLE:
      return "IDLE";
    case AlarmState::ARMED:
      return "ARMED";
    case AlarmState::RINGING:
      return "RINGING";
    case AlarmState::EXIT_CONFIRMATION:
      return "EXIT_CONFIRMATION";
    case AlarmState::DISMISSED:
      return "DISMISSED";
    default:
      return "IDLE";
  }
}

uint32_t AlarmFSM::exitElapsedMs(uint32_t nowMs) const {
  if (state_ != AlarmState::EXIT_CONFIRMATION) {
    return 0;
  }
  const uint32_t elapsed = nowMs - exitStartMs_;
  return (elapsed > GetUpConfig::EXIT_CONFIRMATION_MS)
             ? GetUpConfig::EXIT_CONFIRMATION_MS
             : elapsed;
}

uint32_t AlarmFSM::exitRemainingMs(uint32_t nowMs) const {
  if (state_ != AlarmState::EXIT_CONFIRMATION) {
    return 0;
  }
  const uint32_t elapsed = nowMs - exitStartMs_;
  if (elapsed >= GetUpConfig::EXIT_CONFIRMATION_MS) {
    return 0;
  }
  return GetUpConfig::EXIT_CONFIRMATION_MS - elapsed;
}

uint32_t AlarmFSM::relapseElapsedMs(uint32_t nowMs) const {
  if (state_ != AlarmState::DISMISSED) {
    return 0;
  }
  const uint32_t elapsed = nowMs - dismissedAtMs_;
  return (elapsed > GetUpConfig::RELAPSE_GUARD_MS)
             ? GetUpConfig::RELAPSE_GUARD_MS
             : elapsed;
}

uint32_t AlarmFSM::relapseRemainingMs(uint32_t nowMs) const {
  if (state_ != AlarmState::DISMISSED) {
    return 0;
  }
  const uint32_t elapsed = nowMs - dismissedAtMs_;
  if (elapsed >= GetUpConfig::RELAPSE_GUARD_MS) {
    return 0;
  }
  return GetUpConfig::RELAPSE_GUARD_MS - elapsed;
}

void AlarmFSM::resetDailyCounters() {
  falseExitAttempts_ = 0;
  lastRingDurationSec_ = 0;
  lastTriggeredAt_[0] = '\0';
  lastDismissedAt_[0] = '\0';
}

bool AlarmFSM::isScheduleMatchToday(const TimeSnapshot& nowTime,
                                    const DeviceConfig& config) const {
  if (!nowTime.valid || !config.alarmEnabled) {
    return false;
  }
  if (!config.isDayEnabled(nowTime.dayOfWeek)) {
    return false;
  }
  const int16_t alarmMin = static_cast<int16_t>(config.alarmHour * 60 + config.alarmMinute);
  const int16_t nowMin = static_cast<int16_t>(nowTime.hour * 60 + nowTime.minute);
  return alarmMin >= nowMin;
}

bool AlarmFSM::isExactAlarmMinute(const TimeSnapshot& nowTime,
                                  const DeviceConfig& config) const {
  if (!nowTime.valid || !config.alarmEnabled) {
    return false;
  }
  return config.isDayEnabled(nowTime.dayOfWeek) &&
         nowTime.hour == config.alarmHour &&
         nowTime.minute == config.alarmMinute;
}

bool AlarmFSM::wasAlreadyHandledThisMinute(const TimeSnapshot& nowTime) const {
  const int16_t nowMin = static_cast<int16_t>(nowTime.hour * 60 + nowTime.minute);
  return (lastDismissedMinuteOfDay_ == nowMin) &&
         (strcmp(lastDismissedDate_, nowTime.dateStr) == 0);
}

void AlarmFSM::transitionTo(AlarmState nextState, uint32_t nowMs) {
  state_ = nextState;
  stateEnteredMs_ = nowMs;

  if (nextState == AlarmState::RINGING) {
    buzzerActive_ = true;
    lastBuzzerToggleMs_ = nowMs;
    setBuzzerOutput(true, GetUpConfig::BUZZER_FREQ_RING_HZ);
  } else if (nextState == AlarmState::EXIT_CONFIRMATION) {
    buzzerActive_ = true;
    exitStartMs_ = nowMs;
    lastBuzzerToggleMs_ = nowMs;
    setBuzzerOutput(true, GetUpConfig::BUZZER_FREQ_EXIT_HZ);
  } else if (nextState == AlarmState::DISMISSED) {
    buzzerActive_ = false;
    dismissedAtMs_ = nowMs;
    setBuzzerOutput(false, 0);
  } else {
    buzzerActive_ = false;
    setBuzzerOutput(false, 0);
  }
}

void AlarmFSM::setBuzzerOutput(bool on, uint16_t freqHz) {
  buzzerOutputOn_ = on;
  if (GetUpConfig::BUZZER_IS_PASSIVE) {
    const uint32_t targetFreq = (on && freqHz > 0) ? freqHz : 0;
#if defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3
    ledcWriteTone(GetUpConfig::PIN_BUZZER, targetFreq);
#else
    ledcWriteTone(BUZZER_LEDC_CHANNEL, targetFreq);
#endif
  } else {
    digitalWrite(GetUpConfig::PIN_BUZZER, on ? HIGH : LOW);
  }
}

void AlarmFSM::updateBuzzer(uint32_t nowMs) {
  if (!buzzerActive_) {
    if (buzzerOutputOn_) {
      setBuzzerOutput(false, 0);
    }
    return;
  }

  const uint16_t freq = (state_ == AlarmState::EXIT_CONFIRMATION)
                            ? GetUpConfig::BUZZER_FREQ_EXIT_HZ
                            : GetUpConfig::BUZZER_FREQ_RING_HZ;
  const uint32_t interval = buzzerOutputOn_ ? GetUpConfig::BUZZER_ON_MS
                                            : GetUpConfig::BUZZER_OFF_MS;
  if ((nowMs - lastBuzzerToggleMs_) >= interval) {
    lastBuzzerToggleMs_ = nowMs;
    setBuzzerOutput(!buzzerOutputOn_, freq);
  }
}

AlarmEvent AlarmFSM::onConfigChanged(const TimeSnapshot& nowTime,
                                     const DeviceConfig& config,
                                     uint32_t nowMs) {
  // Permite reagendar para o mesmo minuto se o usuario alterou deliberadamente via Web
  lastDismissedDate_[0] = '\0';
  lastDismissedMinuteOfDay_ = -1;

  if (state_ == AlarmState::ARMED) {
    if (!isScheduleMatchToday(nowTime, config)) {
      transitionTo(AlarmState::IDLE, nowMs);
      return AlarmEvent::DISARMED;
    }
  } else if (state_ == AlarmState::IDLE) {
    if (isScheduleMatchToday(nowTime, config)) {
      transitionTo(AlarmState::ARMED, nowMs);
      return AlarmEvent::ARMED;
    }
  }

  // Em RINGING, EXIT_CONFIRMATION ou DISMISSED (vigilancia de 2 min), o ciclo
  // anti-fraude permanece ativo mesmo se configuracoes forem alteradas.
  return AlarmEvent::NONE;
}

AlarmEvent AlarmFSM::update(const TimeSnapshot& nowTime,
                            const DeviceConfig& config,
                            bool bedOccupied,
                            uint32_t nowMs) {
  AlarmEvent event = AlarmEvent::NONE;

  switch (state_) {
    case AlarmState::IDLE:
      if (isScheduleMatchToday(nowTime, config) && !wasAlreadyHandledThisMinute(nowTime)) {
        transitionTo(AlarmState::ARMED, nowMs);
        event = AlarmEvent::ARMED;
      }
      break;

    case AlarmState::ARMED:
      if (!config.alarmEnabled || !config.isDayEnabled(nowTime.dayOfWeek)) {
        transitionTo(AlarmState::IDLE, nowMs);
        event = AlarmEvent::DISARMED;
      } else if (isExactAlarmMinute(nowTime, config) && !wasAlreadyHandledThisMinute(nowTime)) {
        if (!bedOccupied) {
          // Cama livre no minuto do alarme: nao dispara o buzzer sem ninguem deitado
          strlcpy(lastDismissedDate_, nowTime.dateStr, sizeof(lastDismissedDate_));
          lastDismissedMinuteOfDay_ =
              static_cast<int16_t>(nowTime.hour * 60 + nowTime.minute);
          transitionTo(AlarmState::IDLE, nowMs);
          event = AlarmEvent::DISARMED;
        } else {
          falseExitAttempts_ = 0;
          lastRingDurationSec_ = 0;
          ringStartMs_ = nowMs;
          strlcpy(lastTriggeredAt_, nowTime.timeStr, sizeof(lastTriggeredAt_));
          lastDismissedAt_[0] = '\0';
          transitionTo(AlarmState::RINGING, nowMs);
          event = AlarmEvent::RING_STARTED;
        }
      } else if (!isScheduleMatchToday(nowTime, config)) {
        // Horario agendado de hoje ja ficou no passado sem disparar
        transitionTo(AlarmState::IDLE, nowMs);
        event = AlarmEvent::DISARMED;
      }
      break;

    case AlarmState::RINGING:
      updateBuzzer(nowMs);
      if (!bedOccupied) {
        transitionTo(AlarmState::EXIT_CONFIRMATION, nowMs);
        event = AlarmEvent::EXIT_TIMER_STARTED;
      }
      break;

    case AlarmState::EXIT_CONFIRMATION:
      updateBuzzer(nowMs);
      if (bedOccupied) {
        // Retorno a cama antes de 5s zera o contador e mantem o buzzer ativo
        falseExitAttempts_++;
        exitStartMs_ = 0;
        transitionTo(AlarmState::RINGING, nowMs);
        event = AlarmEvent::RETURNED_BEFORE_CONFIRM;
      } else if ((nowMs - exitStartMs_) >= GetUpConfig::EXIT_CONFIRMATION_MS) {
        // 5 segundos continuos fora da cama confirmados!
        lastRingDurationSec_ = (nowMs - ringStartMs_) / 1000UL;
        strlcpy(lastDismissedAt_, nowTime.timeStr, sizeof(lastDismissedAt_));
        strlcpy(lastDismissedDate_, nowTime.dateStr, sizeof(lastDismissedDate_));
        lastDismissedMinuteOfDay_ =
            static_cast<int16_t>(nowTime.hour * 60 + nowTime.minute);
        transitionTo(AlarmState::DISMISSED, nowMs);
        event = AlarmEvent::DISMISSED;
      }
      break;

    case AlarmState::DISMISSED:
      if (bedOccupied) {
        // Voltou a cama dentro dos 2 minutos: zera timer e toca novamente
        falseExitAttempts_++;
        dismissedAtMs_ = 0;
        exitStartMs_ = 0;
        transitionTo(AlarmState::RINGING, nowMs);
        event = AlarmEvent::RETURNED_BEFORE_CONFIRM;
      } else if ((nowMs - dismissedAtMs_) >= GetUpConfig::RELAPSE_GUARD_MS) {
        // 2 minutos continuos fora da cama concluidos: encerra o loop anti-fraude
        dismissedAtMs_ = 0;
        transitionTo(AlarmState::IDLE, nowMs);
      }
      break;
  }

  return event;
}
