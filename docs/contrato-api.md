# Contrato de API — GetUp (v1.0)

Base URL local servida pelo ESP32:

- Modo STA (rede Wi-Fi local): `http://<ip-do-esp32>` (ou `http://getup.local`)
- Modo AP fallback (sem Wi-Fi configurado): `http://192.168.4.1` (SSID: `GetUp-Setup`)

Todas as respostas JSON usam `Content-Type: application/json; charset=utf-8` e incluem cabeçalhos CORS (`Access-Control-Allow-Origin: *`) para permitir acesso tanto pela página servida pelo ESP32 quanto por frontend hospedado externamente (ex.: Vercel).

---

## Estados da Máquina de Estados (`fsmState`)

| Estado | Descrição |
| --- | --- |
| `IDLE` | Alarme desabilitado ou aguardando o agendamento válido do dia/hora. |
| `ARMED` | Alarme ativo e agendado para hoje; aguardando o minuto exato. |
| `RINGING` | Minuto atingido; buzzer ativo aguardando ausência de pressão no sensor. |
| `EXIT_CONFIRMATION` | Ausência de pressão detectada; contando **5.000 ms contínuos** fora da cama. Se houver retorno antes de 5 s, o contador é zerado e retorna para `RINGING`. |
| `DISMISSED` | 5 segundos contínuos fora da cama confirmados; buzzer desligado por uma janela de vigilância de **2 minutos (`120.000 ms`)**. Se a cama for ocupada antes do fim, volta para `RINGING` e o timer de 2 min reinicia após nova saída de 5 s; ao completar 2 min livre, encerra em `IDLE`. |

> **Nota v1.0:** Não existem endpoints de soneca (`/snooze`) nem disparo de botão físico nesta versão.

---

## Garantia de Cache Diário e Invalidação

- O estado diário consolidado fica salvo em LittleFS (`/cache_today.json`), com espelho da configuração crítica em NVS (`Preferences`) para resiliência a quedas de energia/reboot.
- Toda alteração via `PUT`/`POST` em `/api/config`, `/api/alarm` ou `/api/sleep-window`:
  1. Valida e aplica os novos valores em memória.
  2. Persiste a configuração em `/config.json` e NVS.
  3. **Invalida e reconstrói `/cache_today.json` imediatamente** (alvo < 2.000 ms; tipicamente < 50 ms), incrementando `cacheRevision`.
  4. Reavalia imediatamente a `AlarmFSM`.
- O histórico diário mantém retenção **FIFO de 7 dias** em `/history/YYYY-MM-DD.json` + índice `/history/index.json`.

---

## Endpoints

### 1. Status em tempo real
`GET /api/status`

Retorna estado atual da máquina de estados, contador de saída da cama, leitura do sensor e metadados de cache/rede.

**Resposta `200 OK`:**
```json
{
  "device": "GetUp",
  "version": "1.0.0",
  "currentDate": "2026-12-23",
  "currentTime": "07:00:03",
  "dayOfWeek": 3,
  "ntpSynced": true,
  "fsmState": "EXIT_CONFIRMATION",
  "exitElapsedMs": 2840,
  "exitRemainingMs": 2160,
  "exitRequiredMs": 5000,
  "relapseRemainingMs": 0,
  "relapseRequiredMs": 120000,
  "falseExitAttempts": 1,
  "buzzerActive": true,
  "sensor": {
    "raw": 210,
    "filtered": 225,
    "occupied": false,
    "pressureOn": 3700,
    "pressureOff": 3699
  },
  "cacheRevision": 4,
  "lastInvalidationMs": 18,
  "historyDaysCount": 3,
  "wifiMode": "STA",
  "ip": "192.168.1.42",
  "uptimeSec": 14520
}
```

---

### 2. Ler cache diário JSON
`GET /api/cache`

Retorna o documento exato de `/cache_today.json`.

**Resposta `200 OK`:**
```json
{
  "schemaVersion": 1,
  "date": "2026-12-23",
  "revision": 4,
  "updatedAt": "2026-12-23T07:00:05",
  "invalidationMs": 18,
  "config": {
    "alarmEnabled": true,
    "alarmHour": 7,
    "alarmMinute": 0,
    "daysOfWeek": [1, 2, 3, 4, 5],
    "sleepWindowStartHour": 23,
    "sleepWindowStartMinute": 0,
    "sleepWindowEndHour": 7,
    "sleepWindowEndMinute": 30,
    "pressureOn": 3700,
    "pressureOff": 3699,
    "gmtOffsetSec": -10800
  },
  "summary": {
    "date": "2026-12-23",
    "windowStart": "23:00",
    "windowEnd": "07:30",
    "timeInBedMin": 462,
    "outOfBedCount": 2,
    "movementEvents": 19,
    "alarmTriggeredAt": "07:00:00",
    "alarmDismissedAt": "07:00:24",
    "wakeLatencySec": 24,
    "falseExitAttempts": 1,
    "status": "completed"
  },
  "timeline": [
    { "t": "23:00", "occ": 100, "mov": 1 },
    { "t": "23:15", "occ": 100, "mov": 0 }
  ]
}
```

`daysOfWeek` segue convenção POSIX/Arduino (`0` = Domingo, `1` = Segunda, ..., `6` = Sábado).

---

### 3. Ler configuração
`GET /api/config`

Retorna apenas o objeto `config` descrito acima.

---

### 4. Atualizar configuração completa
`PUT /api/config` (alias: `POST /api/config`)

Atualiza qualquer subconjunto dos campos abaixo (campos omitidos mantêm o valor atual). Invalida o cache diário imediatamente.

**Payload exemplo:**
```json
{
  "alarmEnabled": true,
  "alarmHour": 6,
  "alarmMinute": 45,
  "daysOfWeek": [1, 2, 3, 4, 5],
  "sleepWindowStartHour": 22,
  "sleepWindowStartMinute": 30,
  "sleepWindowEndHour": 7,
  "sleepWindowEndMinute": 0,
  "pressureOn": 3700,
  "pressureOff": 3699,
  "gmtOffsetSec": -10800
}
```

**Regras de validação (`400 Bad Request` se violadas):**
- `alarmHour`, `sleepWindowStartHour`, `sleepWindowEndHour`: `0..23`
- `alarmMinute`, `sleepWindowStartMinute`, `sleepWindowEndMinute`: `0..59`
- `daysOfWeek`: valores inteiros `0..6`
- `pressureOff`: `0..4094`, `pressureOn`: `1..4095`, e `pressureOn > pressureOff`

**Resposta `200 OK`:**
```json
{
  "ok": true,
  "cacheRevision": 5,
  "invalidationMs": 14,
  "fsmState": "ARMED",
  "config": { ... }
}
```

---

### 5. Atualizar alarme e dias
`PUT /api/alarm` (alias: `POST /api/alarm`)

Atalho focado para configuração do alarme com invalidação imediata do cache.

**Payload exemplo:**
```json
{
  "alarmEnabled": true,
  "alarmHour": 7,
  "alarmMinute": 0,
  "daysOfWeek": [1, 2, 3, 4, 5]
}
```

Resposta idêntica a `PUT /api/config`.

---

### 6. Atualizar janela de monitoramento de sono
`PUT /api/sleep-window` (alias: `POST /api/sleep-window`)

Atalho focado para configuração da janela noturna (suporta virada de meia-noite, ex.: `22:30` → `07:00`). Invalida o cache imediatamente.

**Payload exemplo:**
```json
{
  "sleepWindowStartHour": 23,
  "sleepWindowStartMinute": 0,
  "sleepWindowEndHour": 7,
  "sleepWindowEndMinute": 30
}
```

Resposta idêntica a `PUT /api/config`.

---

### 7. Forçar invalidação do cache
`POST /api/cache/invalidate`

Reconstrói imediatamente `/cache_today.json` e retorna:
```json
{
  "ok": true,
  "cacheRevision": 6,
  "invalidationMs": 12
}
```

---

### 8. Resumo matinal e linha do tempo
`GET /api/summary`  
`GET /api/summary?date=YYYY-MM-DD`

Sem o parâmetro `date`, retorna o resumo e a linha do tempo do dia atual (`date`, `summary`, `timeline`). Com `date`, consulta o arquivo retido em `/history/YYYY-MM-DD.json` (`404 Not Found` se fora da janela FIFO de 7 dias).

---

### 9. Histórico retido (FIFO 7 dias)
`GET /api/history`

Retorna a lista ordenada dos últimos dias disponíveis (máximo de 7):
```json
{
  "retentionPolicy": "FIFO",
  "maxDays": 7,
  "count": 2,
  "days": [
    {
      "date": "2026-12-22",
      "windowStart": "23:00",
      "windowEnd": "07:30",
      "timeInBedMin": 445,
      "outOfBedCount": 1,
      "movementEvents": 14,
      "alarmTriggeredAt": "07:00:00",
      "alarmDismissedAt": "07:00:12",
      "wakeLatencySec": 12,
      "falseExitAttempts": 0,
      "status": "completed"
    }
  ]
}
```

---

### 10. Exportação CSV (7 dias FIFO)
`GET /api/export.csv`

Retorna arquivo CSV (`Content-Type: text/csv; charset=utf-8`, `Content-Disposition: attachment; filename="getup-historico-7d.csv"`) contendo todos os dias retidos (até 7 dias, incluindo o dia atual consolidado em cache).

**Cabeçalho das colunas:**
```csv
date,alarm_time,alarm_enabled,window_start,window_end,time_in_bed_min,out_of_bed_count,movement_events,alarm_triggered_at,alarm_dismissed_at,wake_latency_sec,false_exit_attempts,status
```

---

## Códigos de Erro

| HTTP | Corpo exemplo | Motivo |
| --- | --- | --- |
| `400` | `{"error":"invalid_payload","detail":"alarmHour fora de 0..23"}` | JSON inválido ou campo fora da faixa |
| `404` | `{"error":"not_found"}` | Rota ou data solicitada inexistente |
| `500` | `{"error":"storage_error"}` | Falha ao gravar cache ou histórico |

---

## Exemplos rápidos (`curl`)

```bash
curl http://192.168.1.42/api/status

curl -X PUT http://192.168.1.42/api/alarm \
  -H "Content-Type: application/json" \
  -d '{"alarmEnabled":true,"alarmHour":6,"alarmMinute":30,"daysOfWeek":[1,2,3,4,5]}'

curl -o getup-historico-7d.csv http://192.168.1.42/api/export.csv
```
