# TermoAlerta – Monitor remoto de febre com ESP32 e MQTT

Projeto final da disciplina **Objetos Conectados** (Universidade Presbiteriana Mackenzie).

**Autor:** Caique da Silva Oliveira

O TermoAlerta mede a **temperatura corporal** do paciente e avisa o cuidador, pela internet, assim que aparece **febre**. Ele está ligado à **ODS 3 – Saúde e Bem-Estar**.

**Simulação no Wokwi:** https://wokwi.com/projects/482253573296198657

---

## 1. Como funciona

1. O ESP32 lê a temperatura do sensor **DS18B20** a cada 5 segundos e publica o valor no broker MQTT.
2. Se a temperatura chegar a **37,8 °C** ou mais, o sistema detecta febre:
   - o **relé** liga a luz de chamada da enfermagem;
   - o **LED vermelho** acende e o **buzzer** apita;
   - um **alerta** é publicado no MQTT para o cuidador.
3. Quando a temperatura volta para **37,5 °C** ou menos, o alarme desliga e o sistema publica "temperatura_normalizada".
4. O cuidador pode mandar comandos pela internet:
   - `ler` pede uma leitura na hora;
   - `silenciar` desliga o buzzer e o relé;
   - `testar` liga o relé e o buzzer por 3 s para testar o alarme.

![Fluxograma](imagens/fluxograma.png)

## 2. Como reproduzir

### No simulador (mais simples)
1. Abra o projeto no Wokwi: https://wokwi.com/projects/482253573296198657
2. Clique em **Play**. O ESP32 conecta no Wi-Fi `Wokwi-GUEST` e no broker `broker.hivemq.com`.
3. Abra um cliente MQTT, como o [HiveMQ WebSocket Client](https://www.hivemq.com/demos/websocket-client/) ou o app MQTT Dash. Clique em **Connect** e assine o tópico `termoalerta/paciente1/#`.
4. No Wokwi, clique no sensor **DS18B20** e arraste a temperatura para **39 °C**. Em até 5 s aparece o alerta de febre.
5. Para mandar um comando, publique `testar`, `silenciar` ou `ler` no tópico `termoalerta/paciente1/comando`.

Observação: o Wokwi pausa a simulação quando a aba dele não está visível. Deixe o simulador e o cliente MQTT lado a lado na tela.

### No hardware real
1. Monte o circuito do item 3.
2. Abra o `sketch.ino` na IDE Arduino, com a placa **ESP32 Dev Module**.
3. Instale as bibliotecas **PubSubClient**, **OneWire** e **DallasTemperature**.
4. Troque `WIFI_SSID` e `WIFI_SENHA` pela sua rede e envie o código.
5. Posicione a sonda do DS18B20 na axila do paciente.

## 3. Hardware

| Componente | Função | Ligação no ESP32 |
|---|---|---|
| ESP32 DevKit | Microcontrolador com Wi-Fi integrado | — |
| Sensor DS18B20 (sonda à prova d'água) | **Sensor:** temperatura corporal (1-Wire, ±0,5 °C) | DQ → GPIO4, VCC → 3V3, GND |
| Resistor 4,7 kΩ | Pull-up do barramento 1-Wire | Entre DQ e 3V3 |
| Módulo relé 1 canal 5 V | **Atuador:** liga a luz de chamada da enfermagem | IN → GPIO26, VCC → 5V, GND |
| Buzzer | Alarme sonoro | GPIO25 |
| LED verde + 220 Ω | Temperatura normal | GPIO32 |
| LED vermelho + 220 Ω | Febre | GPIO33 |
| Fonte USB 5 V | Alimentação | — |

No simulador, a luz de chamada é um LED amarelo ligado ao contato NO do relé. O projeto não usa peças impressas em 3D nem caixa própria. O protótipo é montado em protoboard, e a sonda fica presa ao braço do paciente.

![Modelo de montagem](imagens/modelo_montagem.png)

## 4. Interfaces, protocolos e comunicação

- **Internet:** Wi-Fi integrado do ESP32 (biblioteca `WiFi.h`), via TCP/IP.
- **Protocolo:** MQTT 3.1.1 (biblioteca `PubSubClient`), no broker `broker.hivemq.com`, porta `1883`, com keep-alive de 60 s.
- **Sensor:** protocolo 1-Wire (bibliotecas `OneWire` e `DallasTemperature`), com resolução de 10 bits (0,25 °C).
- **Horário:** sincronizado por NTP (`pool.ntp.org`, fuso de Brasília).

### Tópicos MQTT

| Tópico | Direção | Conteúdo |
|---|---|---|
| `termoalerta/paciente1/temperatura` | ESP32 → broker | Leitura a cada 5 s (JSON) |
| `termoalerta/paciente1/alerta` | ESP32 → broker | `febre_detectada` ou `temperatura_normalizada` (JSON) |
| `termoalerta/paciente1/status` | ESP32 → broker | `normal`, `febre`, `alarme_silenciado` ou `alarme_teste` |
| `termoalerta/paciente1/comando` | broker → ESP32 | `ler`, `silenciar` ou `testar` |

Exemplos de mensagens:

```json
{"id":19,"temperatura_c":36.5,"estado":"normal","dataHora":"01/12/2026 21:14:03"}
{"id":20,"evento":"febre_detectada","temperatura_c":39.0,"dataHora":"01/12/2026 21:14:08"}
```

### Conversões
- **Envio:** a temperatura (número `float`) é convertida em texto e montada num JSON antes de ser publicada.
- **Recebimento:** a função `callback()` converte a mensagem (bytes) em texto, tira os espaços, passa para minúsculas e compara com os comandos conhecidos.

## 5. Software

| Arquivo | Descrição |
|---|---|
| `sketch.ino` | Firmware do ESP32 (comentado) |
| `diagram.json` | Circuito do simulador Wokwi |
| `libraries.txt` | Bibliotecas usadas no Wokwi |
| `imagens/` | Fluxograma, modelo de montagem, prints e gráfico |

| Função | O que faz |
|---|---|
| `conectarWiFi()` / `conectarMQTT()` | Conecta na rede e no broker, assina os tópicos e reconecta se cair |
| `lerTemperatura()` | Lê a temperatura do DS18B20 |
| `verificarFebre(t)` | Compara com os limites (37,8 °C e 37,5 °C) e liga ou desliga o alarme |
| `publicarLeitura()` / `publicarAlerta()` | Montam e publicam os JSON |
| `callback()` | Trata os comandos `ler`, `silenciar` e `testar` e mede o tempo de resposta |

## 6. Resultados

| Medida | Sensor (febre detectada → broker) | Atuador (comando → relé) |
|---|---|---|
| 1 | 219 ms | 1111 ms |
| 2 | 219 ms | 532 ms |
| 3 | 219 ms | 614 ms |
| 4 | 219 ms | 657 ms |
| **Média** | **219 ms** | **728,5 ms** |

![Gráfico](imagens/grafico_tempos.png)

| Temperatura normal | Febre detectada |
|---|---|
| ![Normal](imagens/wokwi_normal.png) | ![Febre](imagens/wokwi_febre.png) |

Mensagens na plataforma MQTT:

![HiveMQ](imagens/mqtt_plataforma_hivemq.png)
