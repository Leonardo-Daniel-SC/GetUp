# GetUp (v1.0)

Protótipo pessoal de despertador inteligente baseado em **ESP32**, **buzzer** e **sensor de pressão sob o colchão**. A configuração e o acompanhamento matinal acontecem via **página Web local (Wi-Fi) ou Vercel** no celular, com trava anti-fraude de **5 segundos contínuos fora da cama** para encerrar o alarme e monitoramento noturno de movimentação.

---

## Visão Geral e Decisões da v1.0

* **Objetivo:** Protótipo de portfólio de engenharia embarcada + interface Web local.
* **Despertar anti-fraude:** O alarme só encerra após **5 segundos contínuos** de ausência de pressão no sensor. Retornar à cama antes desse tempo zera o contador e mantém o buzzer ativo.
* **Sem soneca ou botão físico:** Decisão intencional da v1.0 para reduzir complexidade de hardware e manter o foco no gatilho do sensor.
* **Cache diário com invalidação imediata:** As informações relevantes do dia ficam em cache local (NVS/LittleFS) e são renovadas em menos de 2 segundos ao salvar alterações na página Web.
* **Histórico e exportação:** Retenção FIFO dos últimos **7 dias** com download em **CSV**.

### Fora do Escopo (Evoluções v2.0+)
* Aplicativo mobile nativo/híbrido.
* Função soneca (Snooze) e botão físico de emergência.
* Display OLED para exibição de horas.
* Alto-falante com seleção de músicas/áudios.
* Apresentação formal / vídeo de demonstração.

---

## Arquitetura do Sistema

* **Hardware v1.0:** ESP32, sensor de pressão sob o colchão (já calibrado) e buzzer.
* **Conectividade:** Wi-Fi local com sincronização NTP e fallback para o cache local em caso de queda de rede ou reboot de madrugada.
* **Interface Web:** Servida pelo ESP32 para mobile — cadastro de alarmes e dias da semana, janela de monitoramento de sono, dashboard matinal com gráfico de linha do tempo e exportação CSV.

---

## Máquina de Estados do Alarme

```text
[IDLE] ──(dia/hora agendados)──> [ARMED]
  ^                                  │
  │                            (minuto exato)
  │                                  v
[DISMISSED] <──(5s fora)── [EXIT_CONFIRMATION] <──(ausência de pressão)── [RINGING]
                                     │
                             (retorno < 5s)
                                     └───────────────────────────────────────> [RINGING]
```

## Estrutura
GetUp/
├── README.md
├── docs/
│   ├── adr-001-sem-soneca-e-botao.md
│   └── contrato-api.md
├── firmware/
│   ├── include/
│   │   ├── cache_schema.h
│   │   └── alarm_fsm.h
│   └── src/
│       ├── main.cpp
│       ├── sensor_pressure.cpp
│       ├── cache_manager.cpp
│       └── sleep_tracker.cpp
└── web/
    ├── index.html
    ├── app.js
    └── styles.css
