#ifndef GETUP_CONFIG_H
#define GETUP_CONFIG_H

#include <Arduino.h>

namespace GetUpConfig {

// Identificacao do dispositivo
constexpr const char* DEVICE_NAME = "GetUp";
constexpr const char* FIRMWARE_VERSION = "1.0.0";
constexpr const char* MDNS_HOSTNAME = "getup";

// Mapeamento de hardware v1.0 (sem botao fisico, sem OLED, sem MP3)
constexpr uint8_t PIN_FSR = 34;      // ADC1_CH6 (sensor de pressao sob o colchao)
constexpr uint8_t PIN_BUZZER = 23;   // Buzzer de alarme

// Tipo de buzzer: true = passivo (usa tone/noTone), false = ativo (digitalWrite)
constexpr bool BUZZER_IS_PASSIVE = true;
constexpr uint16_t BUZZER_FREQ_RING_HZ = 2000;
constexpr uint16_t BUZZER_FREQ_EXIT_HZ = 1800; // contagem de 5s
constexpr uint32_t BUZZER_ON_MS = 450;
constexpr uint32_t BUZZER_OFF_MS = 250;

// Calibracao padrao do sensor de pressao (ADC 12 bits: 0..4095)
constexpr uint8_t ADC_RESOLUTION_BITS = 12;
constexpr uint16_t DEFAULT_PRESSURE_ON_THRESHOLD = 3700;  // ocupada a partir de 3700 (desconta peso do colchao)
constexpr uint16_t DEFAULT_PRESSURE_OFF_THRESHOLD = 3699; // desocupada abaixo de 3700 (mantem pressureOn > pressureOff)
constexpr uint8_t SENSOR_AVG_SAMPLES = 8;
constexpr uint32_t SENSOR_DEBOUNCE_MS = 150;
constexpr uint32_t SENSOR_SAMPLE_INTERVAL_MS = 50;
constexpr int16_t MOVEMENT_DELTA_THRESHOLD = 180;
constexpr uint32_t MOVEMENT_COOLDOWN_MS = 2000;

// Trava anti-fraude: 5s continuos fora da cama + vigilancia de 2 min apos desligar
constexpr uint32_t EXIT_CONFIRMATION_MS = 5000;
constexpr uint32_t RELAPSE_GUARD_MS = 120000UL; // 2 minutos vigiando retorno a cama apos DISMISSED

// Monitoramento de sono e retencao FIFO
constexpr uint8_t TIMELINE_BUCKET_MINUTES = 15;
constexpr uint8_t MAX_TIMELINE_POINTS = 96; // 24h / 15min
constexpr uint8_t MAX_HISTORY_DAYS = 7;     // Retencao FIFO de 7 dias

// Credenciais Wi-Fi opcionais (deixe vazio para subir direto em modo AP)
constexpr const char* WIFI_SSID = "";
constexpr const char* WIFI_PASSWORD = "";
constexpr uint32_t WIFI_CONNECT_TIMEOUT_MS = 10000;

// Modo Access Point fallback (acessivel sem roteador)
constexpr const char* AP_SSID = "GetUp-Setup";
constexpr const char* AP_PASSWORD = ""; // Rede aberta para setup rapido (ou defina >= 8 chars)

// Sincronizacao NTP (padrao BRT: UTC-3)
constexpr long DEFAULT_GMT_OFFSET_SEC = -10800;
constexpr int DAYLIGHT_OFFSET_SEC = 0;
constexpr const char* NTP_SERVER_1 = "pool.ntp.org";
constexpr const char* NTP_SERVER_2 = "a.st1.ntp.br";

// Caminhos no LittleFS
constexpr const char* PATH_CONFIG_JSON = "/config.json";
constexpr const char* PATH_CACHE_JSON = "/cache_today.json";
constexpr const char* PATH_CACHE_TMP = "/cache_today.tmp";
constexpr const char* PATH_HISTORY_DIR = "/history";
constexpr const char* PATH_HISTORY_INDEX = "/history/index.json";
constexpr const char* PATH_WEB_ROOT = "/web";

// Persistencia periodica do resumo diario
constexpr uint32_t CACHE_PERIODIC_SAVE_MS = 60000;

} // namespace GetUpConfig

#endif // GETUP_CONFIG_H
