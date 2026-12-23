# GetUp (v1.0)

[![Abrir Página](https://img.shields.io/badge/Acessar_Página-GetUp-0ea5e9?style=for-the-badge&logo=googlechrome&logoColor=white)](https://leonardo-daniel-sc.github.io/GetUp/web/)

Protótipo pessoal de despertador inteligente baseado em **ESP32**, **buzzer passivo** e **sensor de pressão (FSR) sob o colchão**. A configuração e o acompanhamento matinal acontecem via **página Web mobile** (servida pelo próprio ESP32, local ou Vercel), com trava anti-fraude de **5 segundos contínuos fora da cama**, bloqueio automático de disparo quando a cama está vazia e monitoramento noturno de movimentação.

---

## Visão Geral e Decisões da v1.0

* **Objetivo:** Protótipo de portfólio de engenharia embarcada + interface Web mobile local.
* **Despertar anti-fraude:** O alarme só encerra após **5 segundos contínuos** de ausência de pressão no sensor. Retornar à cama antes desse tempo zera o contador, registra tentativa falsa e mantém o buzzer ativo. Após entrar em `DISMISSED`, inicia uma **vigilância de 2 minutos**: se a cama voltar a ser ocupada nesse período, o alarme toca novamente e o timer de 2 minutos reinicia ao sair por mais 5 s.
* **Não toca sem ninguém na cama:** Se no minuto exato do alarme a cama estiver livre, o buzzer não dispara e o minuto é marcado como tratado (`ARMED → IDLE`).
* **Sem soneca ou botão físico:** Decisão intencional da v1.0 para reduzir complexidade de hardware e manter o foco no gatilho do sensor (ver [ADR-001](docs/adr-001-sem-soneca-e-botao.md)).
* **Cache diário com invalidação imediata:** As informações do dia ficam em cache local (**LittleFS** + espelho da configuração em **NVS/Preferences**) e são renovadas imediatamente ao salvar alterações via HTTP (alvo `< 2 s`).
* **Histórico e exportação:** Retenção **FIFO dos últimos 7 dias** com download em **CSV** (RFC-4180).

### Fora do Escopo (Evoluções v2.0+)
* Aplicativo mobile nativo/híbrido.
* Função soneca (Snooze) e botão físico de emergência.
* Display OLED para exibição de horas.
* Alto-falante com seleção de músicas/áudios (MP3).
* Apresentação formal / vídeo de demonstração.

---

## Arquitetura e Hardware v1.0

* **Placa:** ESP32 DevKit v1 (`esp32doit-devkit-v1`, PlatformIO + Arduino-ESP32).
* **Sensor de pressão (FSR / potenciômetro no Wokwi):** `GPIO 34` (ADC 12 bits: `0..4095`), média móvel de 8 amostras, debounce de `150 ms` e detecção de movimentação.
  * **Limiares calibrados padrão (descontando peso do colchão):** `pressureOn = 3700` (ocupada em `>= 3700`) e `pressureOff = 3699` (desocupada em `<= 3699`). Ambos configuráveis via `/api/config`.
* **Buzzer passivo:** `GPIO 23`, acionado via PWM nativo **LEDC** em **`2000 Hz`** (intermitente: `450 ms` ON / `250 ms` OFF; compatível com Arduino-ESP32 `2.x` e `3.x`).
  * Buzzer piezoelétrico ligado direto entre `GPIO 23` e `GND` (em buzzer eletromagnético de baixa impedância, recomenda-se resistor de `~100 Ω` ou transistor para proteger o pino).
  * O mesmo tom de `2000 Hz` é mantido em `RINGING` e `EXIT_CONFIRMATION`; em `DISMISSED` o buzzer é desligado.
* **Conectividade:** Wi-Fi STA com sincronização NTP (`pool.ntp.org` / `a.st1.ntp.br`, padrão UTC-3), mDNS (`http://getup.local`), fallback para **AP `GetUp-Setup`** (`http://192.168.4.1`) e fallback de relógio/cache local em caso de queda de rede ou reboot.

---

## Máquina de Estados do Alarme

```text
[IDLE] ──(dia/hora agendados)──> [ARMED]
  ^                                │  │
  │             (minuto exato      │  └──(minuto exato + cama ocupada)──> [RINGING]
  │              + cama livre)     │                                        ^   │
  │                                v                                        │   │ (ausência de pressão)
  └────────────────────────── (não toca)                          (retorno  │   v
  ^                                                                < 5 s)   [EXIT_CONFIRMATION]
  │                                                                         │
  └────────(2 min fora)────────────────── [DISMISSED] <──(5 s fora)─────────┘
                                               │
                                (retorno < 2 min: reseta timer) ──> [RINGING]
```

* **`IDLE`:** Alarme desativado ou aguardando um próximo dia/horário válido.
* **`ARMED`:** Alarme agendado para hoje; aguardando o minuto exato.
* **`RINGING`:** Minuto atingido com cama ocupada; buzzer ativo (`2000 Hz`).
* **`EXIT_CONFIRMATION`:** Ausência de pressão detectada; contando `5000 ms` contínuos fora da cama (mantém buzzer em `2000 Hz`).
* **`DISMISSED`:** 5 s contínuos confirmados; buzzer desligado por uma janela de **2 minutos** (`120000 ms`). Se a cama for ocupada antes do fim, volta a `RINGING` e reinicia os 2 min após nova confirmação de saída; se permanecer livre por 2 min, encerra em `IDLE`.

---

## Estrutura do Projeto

```text
GetUp/
├── README.MD
├── docs/
│   ├── adr-001-sem-soneca-e-botao.md
│   └── contrato-api.md
├── firmware/
│   ├── platformio.ini
│   ├── diagram.json
│   ├── wokwi.toml
│   ├── include/
│   │   ├── config.h
│   │   ├── cache_schema.h
│   │   ├── alarm_fsm.h
│   │   ├── sensor_pressure.h
│   │   ├── sleep_tracker.h
│   │   └── cache_manager.h
│   └── src/
│       ├── main.cpp
│       ├── alarm_fsm.cpp
│       ├── sensor_pressure.cpp
│       ├── sleep_tracker.cpp
│       └── cache_manager.cpp
└── web/
    ├── index.html
    ├── app.js
    └── styles.css
```

---

## Como Configurar e Rodar

### 1. Wi-Fi (opcional)
Em [`firmware/include/config.h`](firmware/include/config.h), preencha:

```cpp
constexpr const char* WIFI_SSID = "NOME_DA_SUA_REDE";
constexpr const char* WIFI_PASSWORD = "SENHA_DO_WIFI";
```

* Deixando vazio (ou se não conectar em 10 s), o ESP32 sobe o AP **`GetUp-Setup`** em **`http://192.168.4.1`**.
* Para simular no **Wokwi**, use `WIFI_SSID = "Wokwi-GUEST"` e `WIFI_PASSWORD = ""`.
* *Dica:* evite subir sua senha real em repositório público.

### 2. Compilar e gravar (PlatformIO)
Dentro da pasta `firmware/`:

```powershell
# Compilar (também gera firmware.bin / firmware.elf para o Wokwi)
pio run

# Gravar no ESP32 físico
pio run -t upload

# Acompanhar logs da FSM, sensor, buzzer e IP
pio device monitor -b 115200
```

*(Opcional — para servir a página Web direto do ESP32)*: copie os arquivos de `web/` para `firmware/data/web/` e execute:

```powershell
pio run -t uploadfs
```

Depois acesse `http://<ip-do-esp32>` ou `http://getup.local` no celular (mesma rede Wi-Fi).

### 3. Simulação no Wokwi (VS Code)
O arquivo [`firmware/wokwi.toml`](firmware/wokwi.toml) já encaminha a porta `80` do ESP32 simulado (`10.13.37.2`) para **`http://localhost:8180`**. Com a simulação rodando:
* Teste a API em `http://localhost:8180/api/status`.
* Na página Web (`web/index.html`), informe `http://localhost:8180` e clique em **Conectar**.

> **Nota:** no Wokwi a flash virtual (LittleFS/NVS) é zerada ao reiniciar a simulação. No ESP32 físico, configurações e histórico persistem entre reinícios.

---

## Interface Web Mobile (`web/`)

Interface responsiva, **100% offline** (sem CDNs externos), com comunicação direta à API REST (CORS habilitado):

* **Status em tempo real:** estado da FSM, ocupação da cama, leitura filtrada do sensor, estado do buzzer, revisão/latência do cache e barra de progresso de `5,0 s` durante `EXIT_CONFIRMATION`.
* **Alarme e dias da semana:** toggle com envio imediato (`PUT /api/alarm`), horário e seleção `D S T Q Q S S`.
* **Janela de monitoramento de sono:** início e fim (`PUT /api/sleep-window`), com suporte a virada de meia-noite (ex.: `23:00 → 07:30`).
* **Resumo matinal:** tempo na cama, movimentações, saídas da cama, latência até desligar, retornos `< 5 s` e horários de disparo/encerramento.
* **Linha do tempo:** gráfico em SVG nativo (ocupação `%` + eventos de movimentação em blocos de 15 min).
* **Histórico FIFO (7 dias) e exportação CSV:** lista dos dias arquivados e botão **Baixar CSV (7 dias)**.
* **Modo simulação local:** fallback automático com persistência em `localStorage` quando nenhum ESP32 é detectado, exibindo URL e erro real de conexão.

---

## Endpoints HTTP Locais

Documentação detalhada em [`docs/contrato-api.md`](docs/contrato-api.md):

| Método | Rota | Descrição |
| --- | --- | --- |
| `GET` | `/api/status` | Estado da FSM, contador de 5 s, sensor, buzzer, cache e rede |
| `GET` | `/api/cache` | Cache diário completo em JSON (`/cache_today.json`) |
| `POST` | `/api/cache/invalidate` | Força reconstrução imediata do cache diário |
| `GET` | `/api/config` | Configuração atual (alarme, janela e limiares) |
| `PUT`/`POST` | `/api/config` | Atualiza configuração completa e invalida cache |
| `PUT`/`POST` | `/api/alarm` | Atalho para alarme, ativo/inativo e dias da semana |
| `PUT`/`POST` | `/api/sleep-window` | Atalho para janela de monitoramento de sono |
| `GET` | `/api/summary` | Resumo e linha do tempo do dia atual (ou `?date=YYYY-MM-DD`) |
| `GET` | `/api/history` | Índice/resumos dos últimos dias retidos (FIFO 7 dias) |
| `GET` | `/api/export.csv` | Download do histórico em CSV (até 7 dias) |

### Calibração rápida do sensor via PowerShell
Como o ESP32 físico preserva configurações já salvas na NVS/LittleFS mesmo após novo upload, você pode ajustar os limiares do colchão diretamente pela API:

```powershell
Invoke-RestMethod -Method Put -Uri "http://<ip-do-esp32>/api/config" `
  -ContentType "application/json" `
  -Body '{"pressureOn":3700,"pressureOff":3699}'
```
