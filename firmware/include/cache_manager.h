#ifndef GETUP_CACHE_MANAGER_H
#define GETUP_CACHE_MANAGER_H

#include <Arduino.h>
#include <Preferences.h>
#include "cache_schema.h"

class CacheManager {
public:
  CacheManager();

  // Inicializa LittleFS + espelho NVS (Preferences) e carrega config/cache existentes.
  bool begin(const char* currentDate);

  bool isFilesystemReady() const { return fsReady_; }

  // Configuracao persistida
  const DeviceConfig& config() const { return cache_.config; }
  bool updateConfig(const DeviceConfig& newConfig,
                    const char* dateStr,
                    const char* timestampIso);

  // Cache diario em JSON com invalidacao imediata
  const DailyCacheRecord& cache() const { return cache_; }
  bool rebuildAndSaveCache(const DailySummary& summary,
                           const TimelinePoint* timeline,
                           uint8_t timelineCount,
                           const char* timestampIso,
                           bool isInvalidation);

  // Carrega JSON bruto do cache diario ou serializa em memoria se o arquivo faltar
  String readCacheJson() const;
  String serializeConfigJson(const DeviceConfig& cfg) const;
  String serializeSummaryJson(const DailySummary& summary,
                              const TimelinePoint* timeline,
                              uint8_t timelineCount) const;
  String serializeHistoryIndexJson() const;

  // Arquivamento e retencao FIFO de 7 dias
  bool archiveDay(const DailySummary& summary,
                  const TimelinePoint* timeline,
                  uint8_t timelineCount);
  bool readHistoryDayJson(const char* dateStr, String& outJson) const;
  uint8_t historyCount() const { return historyCount_; }
  const char* historyDate(uint8_t index) const;

  // Gera CSV RFC-4180 com ate 7 dias (FIFO) incluindo o dia atual consolidado
  String buildCsvExport(const DailySummary& currentSummary) const;

  // Parsing seguro e sem dependencias externas para payloads JSON conhecidos
  bool parseConfigPatch(const String& body,
                        DeviceConfig& target,
                        String& errorDetail) const;

  uint32_t revision() const { return cache_.revision; }
  uint32_t lastInvalidationMs() const { return cache_.invalidationMs; }

private:
  bool loadConfig();
  bool saveConfig(const DeviceConfig& cfg);
  bool loadConfigFromNvs(DeviceConfig& cfg);
  void saveConfigToNvs(const DeviceConfig& cfg);

  bool loadTodayCache(const char* currentDate);
  bool saveTodayCacheAtomic(const String& json);

  bool loadHistoryIndex();
  bool saveHistoryIndex() const;
  bool ensureDirectory(const char* path) const;
  void enforceFifoRetention();

  static String escapeJson(const char* input);
  static bool validateConfig(const DeviceConfig& cfg, String& errorDetail);

  bool fsReady_;
  Preferences prefs_;
  DailyCacheRecord cache_;

  char historyDates_[GetUpConfig::MAX_HISTORY_DAYS][11];
  uint8_t historyCount_;
};

#endif // GETUP_CACHE_MANAGER_H
