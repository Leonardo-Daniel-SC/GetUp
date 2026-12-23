#include <Arduino.h>
#include <ESPmDNS.h>
#include <LittleFS.h>
#include <WebServer.h>
#include <WiFi.h>
#include <time.h>

#include "alarm_fsm.h"
#include "cache_manager.h"
#include "config.h"
#include "sensor_pressure.h"
#include "sleep_tracker.h"

namespace {

WebServer server(80);
PressureSensor pressureSensor;
AlarmFSM alarmFsm;
SleepTracker sleepTracker;
CacheManager cacheManager;

bool ntpSynced = false;
String wifiModeLabel = "AP";
uint32_t lastPeriodicSaveMs = 0;
uint32_t lastTelemetryMs = 0;
uint32_t lastNtpCheckMs = 0;

// Helpers de hora/data com fallback baseado em uptime caso NTP falhe
TimeSnapshot getCurrentTimeSnapshot() {
  TimeSnapshot snap{};
  struct tm timeinfo;
  if (getLocalTime(&timeinfo, 5) && timeinfo.tm_year >= (2024 - 1900)) {
    ntpSynced = true;
    snap.valid = true;
    snap.year = static_cast<uint16_t>(timeinfo.tm_year + 1900);
    snap.month = static_cast<uint8_t>(timeinfo.tm_mon + 1);
    snap.day = static_cast<uint8_t>(timeinfo.tm_mday);
    snap.dayOfWeek = static_cast<uint8_t>(timeinfo.tm_wday);
    snap.hour = static_cast<uint8_t>(timeinfo.tm_hour);
    snap.minute = static_cast<uint8_t>(timeinfo.tm_min);
    snap.second = static_cast<uint8_t>(timeinfo.tm_sec);
  } else {
    ntpSynced = false;
    // Fallback local deterministico para operacao sem internet/NTP
    const uint32_t totalSec = millis() / 1000UL;
    snap.valid = false;
    snap.year = 2026;
    snap.month = 1;
    snap.day = 1;
    snap.dayOfWeek = 0;
    snap.hour = static_cast<uint8_t>((totalSec / 3600UL) % 24UL);
    snap.minute = static_cast<uint8_t>((totalSec / 60UL) % 60UL);
    snap.second = static_cast<uint8_t>(totalSec % 60UL);
  }

  snprintf(snap.dateStr, sizeof(snap.dateStr), "%04u-%02u-%02u",
           snap.year, snap.month, snap.day);
  snprintf(snap.timeStr, sizeof(snap.timeStr), "%02u:%02u:%02u",
           snap.hour, snap.minute, snap.second);
  return snap;
}

String buildIsoTimestamp(const TimeSnapshot& t) {
  char buf[20];
  snprintf(buf, sizeof(buf), "%sT%s", t.dateStr, t.timeStr);
  return String(buf);
}

String currentIpString() {
  if (WiFi.getMode() == WIFI_AP || WiFi.getMode() == WIFI_AP_STA) {
    if (WiFi.status() == WL_CONNECTED) {
      return WiFi.localIP().toString();
    }
    return WiFi.softAPIP().toString();
  }
  return WiFi.localIP().toString();
}

void addCorsHeaders() {
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.sendHeader("Access-Control-Allow-Methods", "GET, POST, PUT, OPTIONS");
  server.sendHeader("Access-Control-Allow-Headers", "Content-Type");
}

void sendJson(int statusCode, const String& body) {
  addCorsHeaders();
  server.send(statusCode, "application/json; charset=utf-8", body);
}

void handleOptions() {
  addCorsHeaders();
  server.send(204, "text/plain", "");
}

void configureNtp(long gmtOffsetSec) {
  configTime(gmtOffsetSec, GetUpConfig::DAYLIGHT_OFFSET_SEC,
             GetUpConfig::NTP_SERVER_1, GetUpConfig::NTP_SERVER_2);
}

void setupWiFi() {
  if (strlen(GetUpConfig::WIFI_SSID) > 0) {
    WiFi.mode(WIFI_STA);
    WiFi.begin(GetUpConfig::WIFI_SSID, GetUpConfig::WIFI_PASSWORD);
    Serial.printf("[WiFi] Conectando a %s", GetUpConfig::WIFI_SSID);

    const uint32_t startMs = millis();
    while (WiFi.status() != WL_CONNECTED &&
           (millis() - startMs) < GetUpConfig::WIFI_CONNECT_TIMEOUT_MS) {
      delay(250);
      Serial.print(".");
    }
    Serial.println();

    if (WiFi.status() == WL_CONNECTED) {
      wifiModeLabel = "STA";
      Serial.printf("[WiFi] Conectado! IP: %s\n", WiFi.localIP().toString().c_str());
      configureNtp(cacheManager.config().gmtOffsetSec);
      if (MDNS.begin(GetUpConfig::MDNS_HOSTNAME)) {
        Serial.printf("[mDNS] http://%s.local\n", GetUpConfig::MDNS_HOSTNAME);
      }
      return;
    }
    Serial.println("[WiFi] Falha na conexao STA. Iniciando fallback AP.");
  }

  // Fallback Access Point local para configuracao imediata no celular
  WiFi.mode(WIFI_AP);
  if (strlen(GetUpConfig::AP_PASSWORD) >= 8) {
    WiFi.softAP(GetUpConfig::AP_SSID, GetUpConfig::AP_PASSWORD);
  } else {
    WiFi.softAP(GetUpConfig::AP_SSID);
  }
  wifiModeLabel = "AP";
  Serial.printf("[WiFi] AP ativo: %s | IP: %s\n",
                GetUpConfig::AP_SSID, WiFi.softAPIP().toString().c_str());
  MDNS.begin(GetUpConfig::MDNS_HOSTNAME);
}

// ---------- Handlers da API REST ----------

void handleGetStatus() {
  const uint32_t nowMs = millis();
  const TimeSnapshot nowTime = getCurrentTimeSnapshot();
  const DeviceConfig& cfg = cacheManager.config();

  String json = "{";
  json += "\"device\":\"";
  json += GetUpConfig::DEVICE_NAME;
  json += "\",\"version\":\"";
  json += GetUpConfig::FIRMWARE_VERSION;
  json += "\",\"currentDate\":\"";
  json += nowTime.dateStr;
  json += "\",\"currentTime\":\"";
  json += nowTime.timeStr;
  json += "\",\"dayOfWeek\":";
  json += String(nowTime.dayOfWeek);
  json += ",\"ntpSynced\":";
  json += ntpSynced ? "true" : "false";
  json += ",\"fsmState\":\"";
  json += alarmFsm.stateName();
  json += "\",\"exitElapsedMs\":";
  json += String(alarmFsm.exitElapsedMs(nowMs));
  json += ",\"exitRemainingMs\":";
  json += String(alarmFsm.exitRemainingMs(nowMs));
  json += ",\"exitRequiredMs\":";
  json += String(GetUpConfig::EXIT_CONFIRMATION_MS);
  json += ",\"relapseRemainingMs\":";
  json += String(alarmFsm.relapseRemainingMs(nowMs));
  json += ",\"relapseRequiredMs\":";
  json += String(GetUpConfig::RELAPSE_GUARD_MS);
  json += ",\"falseExitAttempts\":";
  json += String(alarmFsm.falseExitAttempts());
  json += ",\"buzzerActive\":";
  json += alarmFsm.isBuzzerActive() ? "true" : "false";
  json += ",\"sensor\":{\"raw\":";
  json += String(pressureSensor.rawValue());
  json += ",\"filtered\":";
  json += String(pressureSensor.filteredValue());
  json += ",\"occupied\":";
  json += pressureSensor.isOccupied() ? "true" : "false";
  json += ",\"pressureOn\":";
  json += String(cfg.pressureOn);
  json += ",\"pressureOff\":";
  json += String(cfg.pressureOff);
  json += "},\"cacheRevision\":";
  json += String(cacheManager.revision());
  json += ",\"lastInvalidationMs\":";
  json += String(cacheManager.lastInvalidationMs());
  json += ",\"historyDaysCount\":";
  json += String(cacheManager.historyCount());
  json += ",\"wifiMode\":\"";
  json += wifiModeLabel;
  json += "\",\"ip\":\"";
  json += currentIpString();
  json += "\",\"uptimeSec\":";
  json += String(nowMs / 1000UL);
  json += "}";

  sendJson(200, json);
}

void handleGetCache() {
  sendJson(200, cacheManager.readCacheJson());
}

void handleGetConfig() {
  sendJson(200, cacheManager.serializeConfigJson(cacheManager.config()));
}

void handleConfigMutation() {
  if (!server.hasArg("plain")) {
    sendJson(400, "{\"error\":\"invalid_payload\",\"detail\":\"Corpo JSON ausente\"}");
    return;
  }

  DeviceConfig updated = cacheManager.config();
  const int32_t previousGmt = updated.gmtOffsetSec;
  String errorDetail;
  if (!cacheManager.parseConfigPatch(server.arg("plain"), updated, errorDetail)) {
    String err = "{\"error\":\"invalid_payload\",\"detail\":\"";
    err += errorDetail;
    err += "\"}";
    sendJson(400, err);
    return;
  }

  const uint32_t nowMs = millis();
  const TimeSnapshot nowTime = getCurrentTimeSnapshot();
  const String iso = buildIsoTimestamp(nowTime);

  // Aplica imediatamente em hardware e tracking
  pressureSensor.setThresholds(updated.pressureOn, updated.pressureOff);
  sleepTracker.syncConfig(updated);
  if (updated.gmtOffsetSec != previousGmt && WiFi.status() == WL_CONNECTED) {
    configureNtp(updated.gmtOffsetSec);
  }

  // Persiste config + invalida cache diario em JSON imediatamente (< 2s)
  const bool saved = cacheManager.updateConfig(updated, nowTime.dateStr, iso.c_str());
  cacheManager.rebuildAndSaveCache(sleepTracker.summary(),
                                   sleepTracker.timeline(),
                                   sleepTracker.timelineCount(),
                                   iso.c_str(),
                                   false);
  if (!saved) {
    sendJson(500, "{\"error\":\"storage_error\"}");
    return;
  }

  // Reavalia FSM imediatamente apos invalidacao do cache
  const AlarmEvent ev = alarmFsm.onConfigChanged(nowTime, updated, nowMs);
  if (ev != AlarmEvent::NONE) {
    sleepTracker.recordAlarmEvent(ev, nowTime, alarmFsm);
  }

  String resp = "{\"ok\":true,\"cacheRevision\":";
  resp += String(cacheManager.revision());
  resp += ",\"invalidationMs\":";
  resp += String(cacheManager.lastInvalidationMs());
  resp += ",\"fsmState\":\"";
  resp += alarmFsm.stateName();
  resp += "\",\"config\":";
  resp += cacheManager.serializeConfigJson(updated);
  resp += "}";

  Serial.printf("[Cache] Invalidado em %lu ms (rev #%lu) -> FSM: %s\n",
                static_cast<unsigned long>(cacheManager.lastInvalidationMs()),
                static_cast<unsigned long>(cacheManager.revision()),
                alarmFsm.stateName());

  sendJson(200, resp);
}

void handleCacheInvalidate() {
  const TimeSnapshot nowTime = getCurrentTimeSnapshot();
  const String iso = buildIsoTimestamp(nowTime);
  const bool ok = cacheManager.rebuildAndSaveCache(sleepTracker.summary(),
                                                   sleepTracker.timeline(),
                                                   sleepTracker.timelineCount(),
                                                   iso.c_str(),
                                                   true);
  if (!ok) {
    sendJson(500, "{\"error\":\"storage_error\"}");
    return;
  }
  String resp = "{\"ok\":true,\"cacheRevision\":";
  resp += String(cacheManager.revision());
  resp += ",\"invalidationMs\":";
  resp += String(cacheManager.lastInvalidationMs());
  resp += "}";
  sendJson(200, resp);
}

void handleGetSummary() {
  if (server.hasArg("date")) {
    const String requestedDate = server.arg("date");
    if (requestedDate != sleepTracker.summary().date) {
      String dayJson;
      if (cacheManager.readHistoryDayJson(requestedDate.c_str(), dayJson)) {
        sendJson(200, dayJson);
      } else {
        sendJson(404, "{\"error\":\"not_found\",\"detail\":\"Data fora da retencao FIFO de 7 dias\"}");
      }
      return;
    }
  }

  sendJson(200, cacheManager.serializeSummaryJson(sleepTracker.summary(),
                                                  sleepTracker.timeline(),
                                                  sleepTracker.timelineCount()));
}

void handleGetHistory() {
  sendJson(200, cacheManager.serializeHistoryIndexJson());
}

void handleExportCsv() {
  addCorsHeaders();
  server.sendHeader("Content-Disposition",
                    "attachment; filename=\"getup-historico-7d.csv\"");
  server.send(200, "text/csv; charset=utf-8",
              cacheManager.buildCsvExport(sleepTracker.summary()));
}

// ---------- Arquivos Estaticos da Interface Web ----------

const char* contentTypeForPath(const String& path) {
  if (path.endsWith(".html")) return "text/html; charset=utf-8";
  if (path.endsWith(".css")) return "text/css; charset=utf-8";
  if (path.endsWith(".js")) return "application/javascript; charset=utf-8";
  if (path.endsWith(".json")) return "application/json; charset=utf-8";
  if (path.endsWith(".svg")) return "image/svg+xml";
  if (path.endsWith(".csv")) return "text/csv; charset=utf-8";
  return "text/plain; charset=utf-8";
}

bool serveStaticFile(const String& uri) {
  if (!cacheManager.isFilesystemReady()) {
    return false;
  }
  String path = String(GetUpConfig::PATH_WEB_ROOT) + ((uri == "/") ? "/index.html" : uri);
  if (!LittleFS.exists(path)) {
    return false;
  }
  File f = LittleFS.open(path, "r");
  if (!f) {
    return false;
  }
  addCorsHeaders();
  server.streamFile(f, contentTypeForPath(path));
  f.close();
  return true;
}

void handleRootFallback() {
  if (serveStaticFile("/index.html")) {
    return;
  }
  addCorsHeaders();
  server.send(
      200, "text/html; charset=utf-8",
      "<!doctype html><html lang='pt-BR'><head><meta charset='utf-8'>"
      "<meta name='viewport' content='width=device-width,initial-scale=1'>"
      "<title>GetUp v1.0</title></head>"
      "<body style='font-family:sans-serif;background:#0f172a;color:#e2e8f0;padding:24px'>"
      "<h1>GetUp v1.0 ativo</h1>"
      "<p>Envie os arquivos da pasta <code>web/</code> para <code>/web/</code> no LittleFS "
      "ou acesse a API local:</p>"
      "<ul><li><a style='color:#38bdf8' href='/api/status'>/api/status</a></li>"
      "<li><a style='color:#38bdf8' href='/api/cache'>/api/cache</a></li>"
      "<li><a style='color:#38bdf8' href='/api/export.csv'>/api/export.csv</a></li></ul>"
      "</body></html>");
}

void handleNotFound() {
  if (server.method() == HTTP_OPTIONS) {
    handleOptions();
    return;
  }
  const String uri = server.uri();
  if (!uri.startsWith("/api/") && serveStaticFile(uri)) {
    return;
  }
  sendJson(404, "{\"error\":\"not_found\"}");
}

void registerRoutes() {
  server.on("/", HTTP_GET, handleRootFallback);
  server.on("/api/status", HTTP_GET, handleGetStatus);
  server.on("/api/cache", HTTP_GET, handleGetCache);
  server.on("/api/cache/invalidate", HTTP_POST, handleCacheInvalidate);
  server.on("/api/config", HTTP_GET, handleGetConfig);
  server.on("/api/config", HTTP_PUT, handleConfigMutation);
  server.on("/api/config", HTTP_POST, handleConfigMutation);
  server.on("/api/alarm", HTTP_PUT, handleConfigMutation);
  server.on("/api/alarm", HTTP_POST, handleConfigMutation);
  server.on("/api/sleep-window", HTTP_PUT, handleConfigMutation);
  server.on("/api/sleep-window", HTTP_POST, handleConfigMutation);
  server.on("/api/summary", HTTP_GET, handleGetSummary);
  server.on("/api/history", HTTP_GET, handleGetHistory);
  server.on("/api/export.csv", HTTP_GET, handleExportCsv);

  server.on("/api/config", HTTP_OPTIONS, handleOptions);
  server.on("/api/alarm", HTTP_OPTIONS, handleOptions);
  server.on("/api/sleep-window", HTTP_OPTIONS, handleOptions);
  server.on("/api/cache/invalidate", HTTP_OPTIONS, handleOptions);
  server.on("/api/status", HTTP_OPTIONS, handleOptions);
  server.on("/api/cache", HTTP_OPTIONS, handleOptions);
  server.on("/api/summary", HTTP_OPTIONS, handleOptions);
  server.on("/api/history", HTTP_OPTIONS, handleOptions);
  server.on("/api/export.csv", HTTP_OPTIONS, handleOptions);

  server.onNotFound(handleNotFound);
  server.begin();
}

} // namespace

void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.println();
  Serial.println("========================================");
  Serial.printf("  %s v%s - ESP32 (sem soneca/botao)\n",
                GetUpConfig::DEVICE_NAME, GetUpConfig::FIRMWARE_VERSION);
  Serial.println("========================================");

  const uint32_t nowMs = millis();
  alarmFsm.begin(nowMs);
  pressureSensor.begin(GetUpConfig::PIN_FSR);

  const TimeSnapshot bootTime = getCurrentTimeSnapshot();
  cacheManager.begin(bootTime.dateStr);

  const DeviceConfig& cfg = cacheManager.config();
  pressureSensor.setThresholds(cfg.pressureOn, cfg.pressureOff);

  sleepTracker.begin(bootTime.dateStr, cfg);
  if (strcmp(cacheManager.cache().date, bootTime.dateStr) == 0) {
    sleepTracker.loadFromCache(cacheManager.cache());
  }

  setupWiFi();
  registerRoutes();

  // Garante cache inicial persistido apos boot
  const TimeSnapshot postWifiTime = getCurrentTimeSnapshot();
  cacheManager.rebuildAndSaveCache(sleepTracker.summary(),
                                   sleepTracker.timeline(),
                                   sleepTracker.timelineCount(),
                                   buildIsoTimestamp(postWifiTime).c_str(),
                                   false);

  lastPeriodicSaveMs = nowMs;
  lastTelemetryMs = nowMs;
  lastNtpCheckMs = nowMs;
}

void loop() {
  server.handleClient();

  const uint32_t nowMs = millis();
  const TimeSnapshot nowTime = getCurrentTimeSnapshot();
  const DeviceConfig& cfg = cacheManager.config();

  // 1) Atualiza leitura filtrada do sensor de pressao (histerese + debounce)
  const PressureReading reading = pressureSensor.update(nowMs);

  // 2) Atualiza monitoramento de sono e detecta virada de dia para retencao FIFO
  const bool dayChanged = sleepTracker.update(nowTime, cfg, reading, nowMs);
  if (dayChanged) {
    Serial.printf("[FIFO] Arquivando dia %s e iniciando %s\n",
                  sleepTracker.summary().date, nowTime.dateStr);
    cacheManager.archiveDay(sleepTracker.summary(),
                            sleepTracker.timeline(),
                            sleepTracker.timelineCount());
    sleepTracker.resetForNewDay(nowTime.dateStr, cfg);
    alarmFsm.resetDailyCounters();
    cacheManager.rebuildAndSaveCache(sleepTracker.summary(),
                                     sleepTracker.timeline(),
                                     sleepTracker.timelineCount(),
                                     buildIsoTimestamp(nowTime).c_str(),
                                     true);
  }

  // 3) Executa maquina de estados do alarme (5s continuos fora da cama)
  const AlarmEvent fsmEvent = alarmFsm.update(nowTime, cfg, reading.occupied, nowMs);
  if (fsmEvent != AlarmEvent::NONE) {
    sleepTracker.recordAlarmEvent(fsmEvent, nowTime, alarmFsm);
    Serial.printf("[FSM] %s -> %s | ocupada=%d | saidas_falsas=%u\n",
                  nowTime.timeStr, alarmFsm.stateName(),
                  reading.occupied ? 1 : 0, alarmFsm.falseExitAttempts());

    // Persiste imediatamente em eventos criticos de despertar
    cacheManager.rebuildAndSaveCache(sleepTracker.summary(),
                                     sleepTracker.timeline(),
                                     sleepTracker.timelineCount(),
                                     buildIsoTimestamp(nowTime).c_str(),
                                     true);
    if (fsmEvent == AlarmEvent::DISMISSED) {
      cacheManager.archiveDay(sleepTracker.summary(),
                              sleepTracker.timeline(),
                              sleepTracker.timelineCount());
    }
  }

  // 4) Persistencia periodica do cache diario (protecao contra reboot de madrugada)
  if ((nowMs - lastPeriodicSaveMs) >= GetUpConfig::CACHE_PERIODIC_SAVE_MS) {
    lastPeriodicSaveMs = nowMs;
    cacheManager.rebuildAndSaveCache(sleepTracker.summary(),
                                     sleepTracker.timeline(),
                                     sleepTracker.timelineCount(),
                                     buildIsoTimestamp(nowTime).c_str(),
                                     false);
  }

  // 5) Retry silencioso de NTP se Wi-Fi STA estiver ativo e ainda sem sincronia
  if (!ntpSynced && WiFi.status() == WL_CONNECTED &&
      (nowMs - lastNtpCheckMs) >= 60000UL) {
    lastNtpCheckMs = nowMs;
    configureNtp(cfg.gmtOffsetSec);
  }

  // 6) Telemetria serial compacta a cada 2s (util no Serial Monitor / Wokwi)
  if ((nowMs - lastTelemetryMs) >= 2000UL) {
    lastTelemetryMs = nowMs;
    Serial.printf("[%s] FSM=%-17s | buz=%d | raw=%4u filt=%4u occ=%d | exit=%lums/5000ms | guard=%lus | cache=r%lu\n",
                  nowTime.timeStr,
                  alarmFsm.stateName(),
                  alarmFsm.isBuzzerActive() ? 1 : 0,
                  reading.raw,
                  reading.filtered,
                  reading.occupied ? 1 : 0,
                  static_cast<unsigned long>(alarmFsm.exitElapsedMs(nowMs)),
                  static_cast<unsigned long>(alarmFsm.relapseRemainingMs(nowMs) / 1000UL),
                  static_cast<unsigned long>(cacheManager.revision()));
  }
}