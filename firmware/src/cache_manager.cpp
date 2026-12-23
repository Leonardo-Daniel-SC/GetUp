#include "cache_manager.h"
#include <LittleFS.h>
#include <ctype.h>

namespace {

// Helpers minimalistas e seguros para extrair campos de JSON sem bibliotecas externas.
void skipWs(const char*& p) {
  while (*p && isspace(static_cast<unsigned char>(*p))) {
    ++p;
  }
}

const char* findKeyValue(const String& json, const char* key) {
  String needle = "\"";
  needle += key;
  needle += "\"";
  int pos = json.indexOf(needle);
  while (pos >= 0) {
    const char* p = json.c_str() + pos + needle.length();
    skipWs(p);
    if (*p == ':') {
      ++p;
      skipWs(p);
      return p;
    }
    pos = json.indexOf(needle, pos + 1);
  }
  return nullptr;
}

bool readJsonBool(const String& json, const char* key, bool& out, bool& found) {
  found = false;
  const char* p = findKeyValue(json, key);
  if (!p) {
    return true;
  }
  found = true;
  if (strncmp(p, "true", 4) == 0) {
    out = true;
    return true;
  }
  if (strncmp(p, "false", 5) == 0) {
    out = false;
    return true;
  }
  return false;
}

bool readJsonInt(const String& json, const char* key, int32_t& out, bool& found) {
  found = false;
  const char* p = findKeyValue(json, key);
  if (!p) {
    return true;
  }
  found = true;
  char* endPtr = nullptr;
  long val = strtol(p, &endPtr, 10);
  if (endPtr == p) {
    return false;
  }
  out = static_cast<int32_t>(val);
  return true;
}

bool readJsonString(const String& json, const char* key, char* out, size_t outSize, bool& found) {
  found = false;
  const char* p = findKeyValue(json, key);
  if (!p) {
    return true;
  }
  if (*p != '"') {
    found = true;
    return false;
  }
  found = true;
  ++p;
  size_t i = 0;
  while (*p && *p != '"' && i + 1 < outSize) {
    if (*p == '\\' && *(p + 1) != '\0') {
      ++p;
    }
    out[i++] = *p++;
  }
  out[i] = '\0';
  return (*p == '"');
}

bool readJsonDaysMask(const String& json, const char* key, uint8_t& maskOut, bool& found) {
  found = false;
  const char* p = findKeyValue(json, key);
  if (!p) {
    return true;
  }
  found = true;
  if (*p != '[') {
    return false;
  }
  ++p;
  uint8_t mask = 0;
  skipWs(p);
  if (*p == ']') {
    maskOut = 0;
    return true;
  }
  while (*p) {
    skipWs(p);
    char* endPtr = nullptr;
    long day = strtol(p, &endPtr, 10);
    if (endPtr == p || day < 0 || day > 6) {
      return false;
    }
    mask |= static_cast<uint8_t>(1U << day);
    p = endPtr;
    skipWs(p);
    if (*p == ',') {
      ++p;
      continue;
    }
    if (*p == ']') {
      maskOut = mask;
      return true;
    }
    return false;
  }
  return false;
}

bool isValidDateString(const char* dateStr) {
  if (!dateStr || strlen(dateStr) != 10) {
    return false;
  }
  for (int i = 0; i < 10; ++i) {
    if (i == 4 || i == 7) {
      if (dateStr[i] != '-') return false;
    } else if (!isdigit(static_cast<unsigned char>(dateStr[i]))) {
      return false;
    }
  }
  return true;
}

void buildHistoryPath(const char* dateStr, char* out, size_t outSize) {
  snprintf(out, outSize, "%s/%s.json", GetUpConfig::PATH_HISTORY_DIR, dateStr);
}

String serializeDaysArray(uint8_t mask) {
  String s = "[";
  bool first = true;
  for (uint8_t d = 0; d < 7; ++d) {
    if (mask & (1U << d)) {
      if (!first) s += ",";
      s += String(d);
      first = false;
    }
  }
  s += "]";
  return s;
}

String serializeSummaryObject(const DailySummary& summary) {
  String json = "{";
  json += "\"date\":\"";
  json += summary.date;
  json += "\",\"alarmTime\":\"";
  json += summary.alarmTime;
  json += "\",\"alarmEnabled\":";
  json += summary.alarmEnabled ? "true" : "false";
  json += ",\"windowStart\":\"";
  json += summary.windowStart;
  json += "\",\"windowEnd\":\"";
  json += summary.windowEnd;
  json += "\",\"timeInBedMin\":";
  json += String(summary.timeInBedMin);
  json += ",\"outOfBedCount\":";
  json += String(summary.outOfBedCount);
  json += ",\"movementEvents\":";
  json += String(summary.movementEvents);
  json += ",\"alarmTriggeredAt\":\"";
  json += summary.alarmTriggeredAt;
  json += "\",\"alarmDismissedAt\":\"";
  json += summary.alarmDismissedAt;
  json += "\",\"wakeLatencySec\":";
  json += String(summary.wakeLatencySec);
  json += ",\"falseExitAttempts\":";
  json += String(summary.falseExitAttempts);
  json += ",\"status\":\"";
  json += summary.status;
  json += "\"}";
  return json;
}

String serializeTimelineArray(const TimelinePoint* timeline, uint8_t count) {
  String json = "[";
  for (uint8_t i = 0; i < count; ++i) {
    if (i > 0) json += ",";
    json += "{\"t\":\"";
    json += timeline[i].timeLabel;
    json += "\",\"occ\":";
    json += String(timeline[i].occupancyPct);
    json += ",\"mov\":";
    json += String(timeline[i].movementEvents);
    json += "}";
  }
  json += "]";
  return json;
}

void appendCsvRow(String& csv, const DailySummary& s) {
  csv += s.date;
  csv += ",";
  csv += s.alarmTime;
  csv += ",";
  csv += s.alarmEnabled ? "true" : "false";
  csv += ",";
  csv += s.windowStart;
  csv += ",";
  csv += s.windowEnd;
  csv += ",";
  csv += String(s.timeInBedMin);
  csv += ",";
  csv += String(s.outOfBedCount);
  csv += ",";
  csv += String(s.movementEvents);
  csv += ",";
  csv += s.alarmTriggeredAt;
  csv += ",";
  csv += s.alarmDismissedAt;
  csv += ",";
  csv += String(s.wakeLatencySec);
  csv += ",";
  csv += String(s.falseExitAttempts);
  csv += ",";
  csv += s.status;
  csv += "\n";
}

bool parseSummaryFromJson(const String& json, DailySummary& s) {
  bool found = false;
  readJsonString(json, "date", s.date, sizeof(s.date), found);
  readJsonString(json, "alarmTime", s.alarmTime, sizeof(s.alarmTime), found);
  readJsonBool(json, "alarmEnabled", s.alarmEnabled, found);
  readJsonString(json, "windowStart", s.windowStart, sizeof(s.windowStart), found);
  readJsonString(json, "windowEnd", s.windowEnd, sizeof(s.windowEnd), found);

  int32_t v = 0;
  if (readJsonInt(json, "timeInBedMin", v, found) && found && v >= 0) {
    s.timeInBedMin = static_cast<uint16_t>(v);
  }
  if (readJsonInt(json, "outOfBedCount", v, found) && found && v >= 0) {
    s.outOfBedCount = static_cast<uint16_t>(v);
  }
  if (readJsonInt(json, "movementEvents", v, found) && found && v >= 0) {
    s.movementEvents = static_cast<uint16_t>(v);
  }
  readJsonString(json, "alarmTriggeredAt", s.alarmTriggeredAt, sizeof(s.alarmTriggeredAt), found);
  readJsonString(json, "alarmDismissedAt", s.alarmDismissedAt, sizeof(s.alarmDismissedAt), found);
  if (readJsonInt(json, "wakeLatencySec", v, found) && found && v >= 0) {
    s.wakeLatencySec = static_cast<uint32_t>(v);
  }
  if (readJsonInt(json, "falseExitAttempts", v, found) && found && v >= 0) {
    s.falseExitAttempts = static_cast<uint16_t>(v);
  }
  readJsonString(json, "status", s.status, sizeof(s.status), found);
  return isValidDateString(s.date);
}

void parseTimelineFromJson(const String& json,
                           TimelinePoint* out,
                           uint8_t& outCount) {
  outCount = 0;
  const char* keyPos = findKeyValue(json, "timeline");
  if (!keyPos || *keyPos != '[') {
    return;
  }
  const char* p = keyPos + 1;
  while (*p && outCount < GetUpConfig::MAX_TIMELINE_POINTS) {
    const char* objStart = strchr(p, '{');
    if (!objStart) break;
    const char* arrEnd = strchr(p, ']');
    if (arrEnd && arrEnd < objStart) break;
    const char* objEnd = strchr(objStart, '}');
    if (!objEnd) break;

    String item = json.substring(static_cast<unsigned>(objStart - json.c_str()),
                                 static_cast<unsigned>(objEnd - json.c_str() + 1));
    TimelinePoint pt{};
    bool found = false;
    int32_t num = 0;
    readJsonString(item, "t", pt.timeLabel, sizeof(pt.timeLabel), found);
    if (readJsonInt(item, "occ", num, found) && found && num >= 0 && num <= 100) {
      pt.occupancyPct = static_cast<uint8_t>(num);
    }
    if (readJsonInt(item, "mov", num, found) && found && num >= 0) {
      pt.movementEvents = static_cast<uint16_t>(num);
    }
    out[outCount++] = pt;
    p = objEnd + 1;
  }
}

} // namespace

CacheManager::CacheManager() : fsReady_(false), historyCount_(0) {
  cache_.clear("1970-01-01");
  memset(historyDates_, 0, sizeof(historyDates_));
}

bool CacheManager::begin(const char* currentDate) {
  cache_.clear(currentDate);
  fsReady_ = LittleFS.begin(true);

  if (fsReady_) {
    ensureDirectory(GetUpConfig::PATH_HISTORY_DIR);
  } else {
    Serial.println("[Cache] LittleFS indisponivel - usando fallback RAM + NVS");
  }

  loadConfig();
  loadHistoryIndex();
  loadTodayCache(currentDate);
  return fsReady_;
}

bool CacheManager::ensureDirectory(const char* path) const {
  if (!fsReady_) return false;
  if (LittleFS.exists(path)) return true;
  return LittleFS.mkdir(path);
}

String CacheManager::escapeJson(const char* input) {
  if (!input) return "";
  String out;
  for (const char* p = input; *p; ++p) {
    if (*p == '"' || *p == '\\') {
      out += '\\';
    }
    out += *p;
  }
  return out;
}

bool CacheManager::validateConfig(const DeviceConfig& cfg, String& errorDetail) {
  if (cfg.alarmHour > 23) {
    errorDetail = "alarmHour fora de 0..23";
    return false;
  }
  if (cfg.alarmMinute > 59) {
    errorDetail = "alarmMinute fora de 0..59";
    return false;
  }
  if (cfg.sleepWindowStartHour > 23 || cfg.sleepWindowEndHour > 23) {
    errorDetail = "Hora da janela de sono fora de 0..23";
    return false;
  }
  if (cfg.sleepWindowStartMinute > 59 || cfg.sleepWindowEndMinute > 59) {
    errorDetail = "Minuto da janela de sono fora de 0..59";
    return false;
  }
  if (cfg.pressureOff >= 4095 || cfg.pressureOn == 0 || cfg.pressureOn > 4095) {
    errorDetail = "Limiares de pressao fora de 0..4095";
    return false;
  }
  if (cfg.pressureOn <= cfg.pressureOff) {
    errorDetail = "pressureOn deve ser maior que pressureOff";
    return false;
  }
  if (cfg.gmtOffsetSec < -43200 || cfg.gmtOffsetSec > 50400) {
    errorDetail = "gmtOffsetSec fora de -43200..50400";
    return false;
  }
  return true;
}

String CacheManager::serializeConfigJson(const DeviceConfig& cfg) const {
  String json = "{";
  json += "\"alarmEnabled\":";
  json += cfg.alarmEnabled ? "true" : "false";
  json += ",\"alarmHour\":";
  json += String(cfg.alarmHour);
  json += ",\"alarmMinute\":";
  json += String(cfg.alarmMinute);
  json += ",\"daysOfWeek\":";
  json += serializeDaysArray(cfg.daysOfWeekMask);
  json += ",\"sleepWindowStartHour\":";
  json += String(cfg.sleepWindowStartHour);
  json += ",\"sleepWindowStartMinute\":";
  json += String(cfg.sleepWindowStartMinute);
  json += ",\"sleepWindowEndHour\":";
  json += String(cfg.sleepWindowEndHour);
  json += ",\"sleepWindowEndMinute\":";
  json += String(cfg.sleepWindowEndMinute);
  json += ",\"pressureOn\":";
  json += String(cfg.pressureOn);
  json += ",\"pressureOff\":";
  json += String(cfg.pressureOff);
  json += ",\"gmtOffsetSec\":";
  json += String(cfg.gmtOffsetSec);
  json += "}";
  return json;
}

String CacheManager::serializeSummaryJson(const DailySummary& summary,
                                          const TimelinePoint* timeline,
                                          uint8_t timelineCount) const {
  String json = "{";
  json += "\"date\":\"";
  json += escapeJson(summary.date);
  json += "\",\"summary\":";
  json += serializeSummaryObject(summary);
  json += ",\"timeline\":";
  json += serializeTimelineArray(timeline, timelineCount);
  json += "}";
  return json;
}

bool CacheManager::parseConfigPatch(const String& body,
                                    DeviceConfig& target,
                                    String& errorDetail) const {
  if (body.length() == 0 || body.indexOf('{') < 0) {
    errorDetail = "Corpo JSON vazio ou invalido";
    return false;
  }

  DeviceConfig next = target;
  bool found = false;
  bool bVal = false;
  int32_t iVal = 0;

  if (!readJsonBool(body, "alarmEnabled", bVal, found)) {
    errorDetail = "alarmEnabled deve ser booleano";
    return false;
  }
  if (found) next.alarmEnabled = bVal;

  if (!readJsonInt(body, "alarmHour", iVal, found)) {
    errorDetail = "alarmHour invalido";
    return false;
  }
  if (found) {
    if (iVal < 0 || iVal > 23) {
      errorDetail = "alarmHour fora de 0..23";
      return false;
    }
    next.alarmHour = static_cast<uint8_t>(iVal);
  }

  if (!readJsonInt(body, "alarmMinute", iVal, found)) {
    errorDetail = "alarmMinute invalido";
    return false;
  }
  if (found) {
    if (iVal < 0 || iVal > 59) {
      errorDetail = "alarmMinute fora de 0..59";
      return false;
    }
    next.alarmMinute = static_cast<uint8_t>(iVal);
  }

  uint8_t mask = next.daysOfWeekMask;
  if (!readJsonDaysMask(body, "daysOfWeek", mask, found)) {
    errorDetail = "daysOfWeek deve ser array de inteiros 0..6";
    return false;
  }
  if (found) next.daysOfWeekMask = mask;

  if (!readJsonInt(body, "sleepWindowStartHour", iVal, found)) {
    errorDetail = "sleepWindowStartHour invalido";
    return false;
  }
  if (found) {
    if (iVal < 0 || iVal > 23) {
      errorDetail = "Hora da janela de sono fora de 0..23";
      return false;
    }
    next.sleepWindowStartHour = static_cast<uint8_t>(iVal);
  }

  if (!readJsonInt(body, "sleepWindowStartMinute", iVal, found)) {
    errorDetail = "sleepWindowStartMinute invalido";
    return false;
  }
  if (found) {
    if (iVal < 0 || iVal > 59) {
      errorDetail = "Minuto da janela de sono fora de 0..59";
      return false;
    }
    next.sleepWindowStartMinute = static_cast<uint8_t>(iVal);
  }

  if (!readJsonInt(body, "sleepWindowEndHour", iVal, found)) {
    errorDetail = "sleepWindowEndHour invalido";
    return false;
  }
  if (found) {
    if (iVal < 0 || iVal > 23) {
      errorDetail = "Hora da janela de sono fora de 0..23";
      return false;
    }
    next.sleepWindowEndHour = static_cast<uint8_t>(iVal);
  }

  if (!readJsonInt(body, "sleepWindowEndMinute", iVal, found)) {
    errorDetail = "sleepWindowEndMinute invalido";
    return false;
  }
  if (found) {
    if (iVal < 0 || iVal > 59) {
      errorDetail = "Minuto da janela de sono fora de 0..59";
      return false;
    }
    next.sleepWindowEndMinute = static_cast<uint8_t>(iVal);
  }

  if (!readJsonInt(body, "pressureOn", iVal, found)) {
    errorDetail = "pressureOn invalido";
    return false;
  }
  if (found) {
    if (iVal <= 0 || iVal > 4095) {
      errorDetail = "Limiares de pressao fora de 0..4095";
      return false;
    }
    next.pressureOn = static_cast<uint16_t>(iVal);
  }

  if (!readJsonInt(body, "pressureOff", iVal, found)) {
    errorDetail = "pressureOff invalido";
    return false;
  }
  if (found) {
    if (iVal < 0 || iVal >= 4095) {
      errorDetail = "Limiares de pressao fora de 0..4095";
      return false;
    }
    next.pressureOff = static_cast<uint16_t>(iVal);
  }

  if (!readJsonInt(body, "gmtOffsetSec", iVal, found)) {
    errorDetail = "gmtOffsetSec invalido";
    return false;
  }
  if (found) next.gmtOffsetSec = iVal;

  if (!validateConfig(next, errorDetail)) {
    return false;
  }

  target = next;
  return true;
}

bool CacheManager::loadConfigFromNvs(DeviceConfig& cfg) {
  if (!prefs_.begin("getup", true)) {
    return false;
  }
  if (!prefs_.isKey("init")) {
    prefs_.end();
    return false;
  }
  cfg.alarmEnabled = prefs_.getBool("al_en", cfg.alarmEnabled);
  cfg.alarmHour = prefs_.getUChar("al_h", cfg.alarmHour);
  cfg.alarmMinute = prefs_.getUChar("al_m", cfg.alarmMinute);
  cfg.daysOfWeekMask = prefs_.getUChar("days", cfg.daysOfWeekMask);
  cfg.sleepWindowStartHour = prefs_.getUChar("sw_sh", cfg.sleepWindowStartHour);
  cfg.sleepWindowStartMinute = prefs_.getUChar("sw_sm", cfg.sleepWindowStartMinute);
  cfg.sleepWindowEndHour = prefs_.getUChar("sw_eh", cfg.sleepWindowEndHour);
  cfg.sleepWindowEndMinute = prefs_.getUChar("sw_em", cfg.sleepWindowEndMinute);
  cfg.pressureOn = prefs_.getUShort("pr_on", cfg.pressureOn);
  cfg.pressureOff = prefs_.getUShort("pr_off", cfg.pressureOff);
  cfg.gmtOffsetSec = prefs_.getInt("gmt", cfg.gmtOffsetSec);
  prefs_.end();
  return true;
}

void CacheManager::saveConfigToNvs(const DeviceConfig& cfg) {
  if (!prefs_.begin("getup", false)) {
    return;
  }
  prefs_.putBool("init", true);
  prefs_.putBool("al_en", cfg.alarmEnabled);
  prefs_.putUChar("al_h", cfg.alarmHour);
  prefs_.putUChar("al_m", cfg.alarmMinute);
  prefs_.putUChar("days", cfg.daysOfWeekMask);
  prefs_.putUChar("sw_sh", cfg.sleepWindowStartHour);
  prefs_.putUChar("sw_sm", cfg.sleepWindowStartMinute);
  prefs_.putUChar("sw_eh", cfg.sleepWindowEndHour);
  prefs_.putUChar("sw_em", cfg.sleepWindowEndMinute);
  prefs_.putUShort("pr_on", cfg.pressureOn);
  prefs_.putUShort("pr_off", cfg.pressureOff);
  prefs_.putInt("gmt", cfg.gmtOffsetSec);
  prefs_.end();
}

bool CacheManager::loadConfig() {
  DeviceConfig loaded = DeviceConfig::defaults();
  bool ok = false;

  if (fsReady_ && LittleFS.exists(GetUpConfig::PATH_CONFIG_JSON)) {
    File f = LittleFS.open(GetUpConfig::PATH_CONFIG_JSON, "r");
    if (f) {
      String content = f.readString();
      f.close();
      String err;
      if (parseConfigPatch(content, loaded, err)) {
        ok = true;
      }
    }
  }

  // Fallback para NVS em caso de arquivo ausente/corrompido
  if (!ok) {
    ok = loadConfigFromNvs(loaded);
  }

  cache_.config = loaded;
  if (!fsReady_ || !LittleFS.exists(GetUpConfig::PATH_CONFIG_JSON)) {
    saveConfig(cache_.config);
  }
  return ok;
}

bool CacheManager::saveConfig(const DeviceConfig& cfg) {
  saveConfigToNvs(cfg);
  if (!fsReady_) {
    return true;
  }
  File f = LittleFS.open(GetUpConfig::PATH_CONFIG_JSON, "w");
  if (!f) {
    return false;
  }
  f.print(serializeConfigJson(cfg));
  f.close();
  return true;
}

bool CacheManager::updateConfig(const DeviceConfig& newConfig,
                                const char* dateStr,
                                const char* timestampIso) {
  const uint32_t startMs = millis();
  cache_.config = newConfig;
  if (dateStr && isValidDateString(dateStr)) {
    strlcpy(cache_.date, dateStr, sizeof(cache_.date));
    strlcpy(cache_.summary.date, dateStr, sizeof(cache_.summary.date));
  }
  snprintf(cache_.summary.alarmTime, sizeof(cache_.summary.alarmTime), "%02u:%02u",
           newConfig.alarmHour, newConfig.alarmMinute);
  cache_.summary.alarmEnabled = newConfig.alarmEnabled;
  snprintf(cache_.summary.windowStart, sizeof(cache_.summary.windowStart), "%02u:%02u",
           newConfig.sleepWindowStartHour, newConfig.sleepWindowStartMinute);
  snprintf(cache_.summary.windowEnd, sizeof(cache_.summary.windowEnd), "%02u:%02u",
           newConfig.sleepWindowEndHour, newConfig.sleepWindowEndMinute);

  const bool cfgOk = saveConfig(newConfig);
  if (timestampIso) {
    strlcpy(cache_.updatedAt, timestampIso, sizeof(cache_.updatedAt));
  }
  cache_.revision++;

  // Reconstroi JSON com valores atualizados em memoria e persiste atomicamente
  String json = "{";
  json += "\"schemaVersion\":";
  json += String(GETUP_CACHE_SCHEMA_VERSION);
  json += ",\"date\":\"";
  json += cache_.date;
  json += "\",\"revision\":";
  json += String(cache_.revision);
  json += ",\"updatedAt\":\"";
  json += cache_.updatedAt;
  json += "\",\"invalidationMs\":";
  cache_.invalidationMs = millis() - startMs;
  json += String(cache_.invalidationMs);
  json += ",\"config\":";
  json += serializeConfigJson(cache_.config);
  json += ",\"summary\":";
  json += serializeSummaryObject(cache_.summary);
  json += ",\"timeline\":";
  json += serializeTimelineArray(cache_.timeline, cache_.timelineCount);
  json += "}";

  const bool cacheOk = saveTodayCacheAtomic(json);
  cache_.invalidationMs = millis() - startMs;
  return cfgOk && cacheOk;
}

bool CacheManager::rebuildAndSaveCache(const DailySummary& summary,
                                       const TimelinePoint* timeline,
                                       uint8_t timelineCount,
                                       const char* timestampIso,
                                       bool isInvalidation) {
  const uint32_t startMs = millis();

  cache_.schemaVersion = GETUP_CACHE_SCHEMA_VERSION;
  strlcpy(cache_.date, summary.date, sizeof(cache_.date));
  cache_.summary = summary;
  cache_.timelineCount = (timelineCount <= GetUpConfig::MAX_TIMELINE_POINTS)
                             ? timelineCount
                             : GetUpConfig::MAX_TIMELINE_POINTS;
  for (uint8_t i = 0; i < cache_.timelineCount; ++i) {
    cache_.timeline[i] = timeline[i];
  }
  if (timestampIso) {
    strlcpy(cache_.updatedAt, timestampIso, sizeof(cache_.updatedAt));
  }
  if (isInvalidation) {
    cache_.revision++;
  }

  String json = "{";
  json += "\"schemaVersion\":";
  json += String(cache_.schemaVersion);
  json += ",\"date\":\"";
  json += cache_.date;
  json += "\",\"revision\":";
  json += String(cache_.revision);
  json += ",\"updatedAt\":\"";
  json += cache_.updatedAt;
  json += "\",\"invalidationMs\":";
  json += String(cache_.invalidationMs);
  json += ",\"config\":";
  json += serializeConfigJson(cache_.config);
  json += ",\"summary\":";
  json += serializeSummaryObject(cache_.summary);
  json += ",\"timeline\":";
  json += serializeTimelineArray(cache_.timeline, cache_.timelineCount);
  json += "}";

  const bool ok = saveTodayCacheAtomic(json);
  cache_.invalidationMs = millis() - startMs;
  return ok;
}

bool CacheManager::saveTodayCacheAtomic(const String& json) {
  if (!fsReady_) {
    return true;
  }
  File tmp = LittleFS.open(GetUpConfig::PATH_CACHE_TMP, "w");
  if (!tmp) {
    return false;
  }
  tmp.print(json);
  tmp.close();

  if (LittleFS.exists(GetUpConfig::PATH_CACHE_JSON)) {
    LittleFS.remove(GetUpConfig::PATH_CACHE_JSON);
  }
  return LittleFS.rename(GetUpConfig::PATH_CACHE_TMP, GetUpConfig::PATH_CACHE_JSON);
}

bool CacheManager::loadTodayCache(const char* currentDate) {
  if (!fsReady_ || !LittleFS.exists(GetUpConfig::PATH_CACHE_JSON)) {
    return false;
  }
  File f = LittleFS.open(GetUpConfig::PATH_CACHE_JSON, "r");
  if (!f) {
    return false;
  }
  String json = f.readString();
  f.close();

  bool found = false;
  int32_t rev = 0;
  if (readJsonInt(json, "revision", rev, found) && found && rev >= 0) {
    cache_.revision = static_cast<uint32_t>(rev);
  }
  readJsonString(json, "updatedAt", cache_.updatedAt, sizeof(cache_.updatedAt), found);

  char cachedDate[11] = {0};
  readJsonString(json, "date", cachedDate, sizeof(cachedDate), found);
  if (isValidDateString(cachedDate) && strcmp(cachedDate, currentDate) == 0) {
    strlcpy(cache_.date, cachedDate, sizeof(cache_.date));
    parseSummaryFromJson(json, cache_.summary);
    parseTimelineFromJson(json, cache_.timeline, cache_.timelineCount);
    return true;
  }
  return false;
}

String CacheManager::readCacheJson() const {
  if (fsReady_ && LittleFS.exists(GetUpConfig::PATH_CACHE_JSON)) {
    File f = LittleFS.open(GetUpConfig::PATH_CACHE_JSON, "r");
    if (f) {
      String content = f.readString();
      f.close();
      if (content.length() > 0) {
        return content;
      }
    }
  }

  // Fallback em memoria se o arquivo ainda nao foi gravado
  String json = "{";
  json += "\"schemaVersion\":";
  json += String(cache_.schemaVersion);
  json += ",\"date\":\"";
  json += cache_.date;
  json += "\",\"revision\":";
  json += String(cache_.revision);
  json += ",\"updatedAt\":\"";
  json += cache_.updatedAt;
  json += "\",\"invalidationMs\":";
  json += String(cache_.invalidationMs);
  json += ",\"config\":";
  json += serializeConfigJson(cache_.config);
  json += ",\"summary\":";
  json += serializeSummaryObject(cache_.summary);
  json += ",\"timeline\":";
  json += serializeTimelineArray(cache_.timeline, cache_.timelineCount);
  json += "}";
  return json;
}

bool CacheManager::loadHistoryIndex() {
  historyCount_ = 0;
  if (!fsReady_ || !LittleFS.exists(GetUpConfig::PATH_HISTORY_INDEX)) {
    return false;
  }
  File f = LittleFS.open(GetUpConfig::PATH_HISTORY_INDEX, "r");
  if (!f) {
    return false;
  }
  String json = f.readString();
  f.close();

  const char* p = findKeyValue(json, "dates");
  if (!p || *p != '[') {
    return false;
  }
  ++p;
  while (*p && historyCount_ < GetUpConfig::MAX_HISTORY_DAYS) {
    const char* q1 = strchr(p, '"');
    if (!q1) break;
    const char* arrEnd = strchr(p, ']');
    if (arrEnd && arrEnd < q1) break;
    const char* q2 = strchr(q1 + 1, '"');
    if (!q2) break;
    size_t len = static_cast<size_t>(q2 - (q1 + 1));
    if (len == 10) {
      memcpy(historyDates_[historyCount_], q1 + 1, 10);
      historyDates_[historyCount_][10] = '\0';
      if (isValidDateString(historyDates_[historyCount_])) {
        historyCount_++;
      }
    }
    p = q2 + 1;
  }
  return true;
}

bool CacheManager::saveHistoryIndex() const {
  if (!fsReady_) return true;
  ensureDirectory(GetUpConfig::PATH_HISTORY_DIR);
  File f = LittleFS.open(GetUpConfig::PATH_HISTORY_INDEX, "w");
  if (!f) return false;

  String json = "{\"maxDays\":";
  json += String(GetUpConfig::MAX_HISTORY_DAYS);
  json += ",\"dates\":[";
  for (uint8_t i = 0; i < historyCount_; ++i) {
    if (i > 0) json += ",";
    json += "\"";
    json += historyDates_[i];
    json += "\"";
  }
  json += "]}";
  f.print(json);
  f.close();
  return true;
}

void CacheManager::enforceFifoRetention() {
  while (historyCount_ > GetUpConfig::MAX_HISTORY_DAYS) {
    char oldPath[40];
    buildHistoryPath(historyDates_[0], oldPath, sizeof(oldPath));
    if (fsReady_ && LittleFS.exists(oldPath)) {
      LittleFS.remove(oldPath);
    }
    for (uint8_t i = 1; i < historyCount_; ++i) {
      strlcpy(historyDates_[i - 1], historyDates_[i], sizeof(historyDates_[0]));
    }
    historyCount_--;
  }
}

bool CacheManager::archiveDay(const DailySummary& summary,
                              const TimelinePoint* timeline,
                              uint8_t timelineCount) {
  if (!isValidDateString(summary.date)) {
    return false;
  }

  // Verifica se data ja existe no indice
  int existingIdx = -1;
  for (uint8_t i = 0; i < historyCount_; ++i) {
    if (strcmp(historyDates_[i], summary.date) == 0) {
      existingIdx = i;
      break;
    }
  }

  if (existingIdx < 0) {
    if (historyCount_ >= GetUpConfig::MAX_HISTORY_DAYS) {
      // Remove o mais antigo (FIFO) antes de inserir o novo
      char oldPath[40];
      buildHistoryPath(historyDates_[0], oldPath, sizeof(oldPath));
      if (fsReady_ && LittleFS.exists(oldPath)) {
        LittleFS.remove(oldPath);
      }
      for (uint8_t i = 1; i < historyCount_; ++i) {
        strlcpy(historyDates_[i - 1], historyDates_[i], sizeof(historyDates_[0]));
      }
      historyCount_--;
    }
    strlcpy(historyDates_[historyCount_++], summary.date, sizeof(historyDates_[0]));
  }

  if (fsReady_) {
    ensureDirectory(GetUpConfig::PATH_HISTORY_DIR);
    char path[40];
    buildHistoryPath(summary.date, path, sizeof(path));
    File f = LittleFS.open(path, "w");
    if (!f) {
      return false;
    }
    f.print(serializeSummaryJson(summary, timeline, timelineCount));
    f.close();
  }

  enforceFifoRetention();
  return saveHistoryIndex();
}

const char* CacheManager::historyDate(uint8_t index) const {
  if (index >= historyCount_) return "";
  return historyDates_[index];
}

bool CacheManager::readHistoryDayJson(const char* dateStr, String& outJson) const {
  if (!fsReady_ || !isValidDateString(dateStr)) {
    return false;
  }
  char path[40];
  buildHistoryPath(dateStr, path, sizeof(path));
  if (!LittleFS.exists(path)) {
    return false;
  }
  File f = LittleFS.open(path, "r");
  if (!f) {
    return false;
  }
  outJson = f.readString();
  f.close();
  return outJson.length() > 0;
}

String CacheManager::serializeHistoryIndexJson() const {
  String json = "{\"retentionPolicy\":\"FIFO\",\"maxDays\":";
  json += String(GetUpConfig::MAX_HISTORY_DAYS);
  json += ",\"count\":";
  json += String(historyCount_);
  json += ",\"days\":[";
  uint8_t emitted = 0;
  for (uint8_t i = 0; i < historyCount_; ++i) {
    String dayJson;
    if (readHistoryDayJson(historyDates_[i], dayJson)) {
      DailySummary s;
      s.clear(historyDates_[i]);
      if (parseSummaryFromJson(dayJson, s)) {
        if (emitted > 0) json += ",";
        json += serializeSummaryObject(s);
        emitted++;
      }
    }
  }
  json += "]}";
  return json;
}

String CacheManager::buildCsvExport(const DailySummary& currentSummary) const {
  String csv = "date,alarm_time,alarm_enabled,window_start,window_end,"
               "time_in_bed_min,out_of_bed_count,movement_events,"
               "alarm_triggered_at,alarm_dismissed_at,wake_latency_sec,"
               "false_exit_attempts,status\n";

  // Mantem no maximo 7 dias unicos (FIFO) incluindo o dia atual consolidado
  const bool includeCurrent = isValidDateString(currentSummary.date);
  uint8_t startIdx = 0;
  bool currentAlreadyArchived = false;
  for (uint8_t i = 0; i < historyCount_; ++i) {
    if (includeCurrent && strcmp(historyDates_[i], currentSummary.date) == 0) {
      currentAlreadyArchived = true;
    }
  }
  if (includeCurrent && !currentAlreadyArchived &&
      historyCount_ >= GetUpConfig::MAX_HISTORY_DAYS) {
    startIdx = 1;
  }

  for (uint8_t i = startIdx; i < historyCount_; ++i) {
    if (includeCurrent && strcmp(historyDates_[i], currentSummary.date) == 0) {
      continue; // Sera emitido com os dados mais recentes abaixo
    }
    String dayJson;
    if (readHistoryDayJson(historyDates_[i], dayJson)) {
      DailySummary s;
      s.clear(historyDates_[i]);
      if (parseSummaryFromJson(dayJson, s)) {
        appendCsvRow(csv, s);
      }
    }
  }

  if (includeCurrent) {
    appendCsvRow(csv, currentSummary);
  }
  return csv;
}
