# ADR-001: Ausência de Soneca, Botão Físico, Display OLED e Áudio MP3 na v1.0

- **Status:** Aceito
- **Data:** 2026-12-23
- **Versão afetada:** GetUp v1.0

## Contexto

O GetUp v1.0 é um protótipo pessoal de despertador inteligente baseado em **ESP32**, **sensor de pressão sob o colchão (FSR)** e **buzzer**, com configuração e acompanhamento matinal via página Web mobile local.

O objetivo central da primeira versão é validar, com simplicidade e confiabilidade, a trava anti-fraude de **5 segundos contínuos fora da cama** e o monitoramento básico de movimentação noturna com cache diário e exportação CSV de 7 dias.

Adicionar recursos secundários (função soneca, botão físico de emergência, display OLED e módulo de áudio MP3/alto-falante) nesta etapa aumentaria significativamente:

- Complexidade elétrica e de montagem (I2C, I2S/UART, cartão SD, debouncing mecânico extra).
- Consumo de flash, RAM e energia do ESP32.
- Superfície de falha e casos de borda na máquina de estados do alarme.
- Risco de comprometer o propósito principal do produto (levantar de fato da cama).

## Decisão

Na **v1.0**, o sistema **não incluirá**:

1. **Função soneca (Snooze):** O alarme permanece ativo até que o usuário fique **5 segundos contínuos** fora da cama.
2. **Botão físico:** Não há botão de desligamento ou emergência no hardware; a única forma de encerramento no uso normal é a ausência contínua de pressão no sensor.
3. **Display OLED:** A visualização de horário, status da máquina de estados e resumo matinal ocorre exclusivamente pela interface Web mobile.
4. **Áudio MP3 / alto-falante:** O alerta sonoro é feito apenas por buzzer acionado pelo `GPIO 23`.

## Alternativas Consideradas

| Alternativa | Prós | Contras | Resultado |
| --- | --- | --- | --- |
| Incluir soneca e botão físico desde a v1.0 | Maior conveniência inicial | Enfraquece a proposta anti-fraude e adiciona fiação/estados extras | Rejeitada |
| Incluir OLED e módulo MP3 na v1.0 | Visual e áudio mais ricos | Aumenta custo, complexidade e tempo de integração antes de validar o núcleo | Rejeitada |
| Focar no núcleo (sensor + buzzer + FSM + Web) | Escopo enxuto, depuração rápida, menor risco de regressão | Menos conforto para uso prolongado sem celular por perto | **Aceita** |

## Consequências

### Positivas
- Máquina de estados enxuta com apenas 5 estados explícitos: `IDLE`, `ARMED`, `RINGING`, `EXIT_CONFIRMATION` e `DISMISSED`.
- Hardware mínimo no ESP32: sensor de pressão no `GPIO 34` (ADC 12 bits) e buzzer no `GPIO 23`.
- Interface Web mobile direta, sem controles que contradigam o comportamento anti-fraude.
- Maior previsibilidade de build e manutenção do firmware modular.

### Negativas e Mitigações
- **Sem feedback visual na cabeceira:** Mitigado pela página Web local responsiva (acessível via Wi-Fi STA ou AP `GetUp-Setup`) e padrão sonoro contínuo/distinto do buzzer.
- **Sem botão de parada manual em falha de sensor:** Mitigado por histerese + filtro de média móvel + limiares calibráveis via `/api/config` (`pressureOn`, `pressureOff`). Em último caso físico, o desligamento é feito removendo a alimentação do ESP32.
- **Evolução futura planejada (v2.0+):** Soneca configurável, botão de emergência protegido, OLED e áudio MP3 permanecem documentados como melhorias independentes que podem ser reavaliadas após validação prática da v1.0.

## Critérios para Reavaliação (v2.0+)

- Uso diário estável da v1.0 por pelo menos 14 dias consecutivos.
- Taxa baixa de falsos positivos/negativos na detecção de saída da cama.
- Necessidade real comprovada de leitura de hora sem celular ou de áudio mais agradável.
