/*
  TermoAlerta - Monitor remoto de febre com ESP32 e MQTT
  Autor: Caique da Silva Oliveira - Objetos Conectados (Mackenzie)

  Objetivo (ODS 3 - Saude e Bem-Estar): medir a temperatura corporal do
  paciente e avisar o cuidador, pela internet, assim que houver febre.

  Sensor:     DS18B20 (temperatura corporal, protocolo 1-Wire)
  Atuadores:  rele (aciona a luz de chamada da enfermagem), buzzer e LEDs
  Protocolo:  MQTT (broker publico HiveMQ)

  Topicos MQTT:
    termoalerta/paciente1/temperatura -> ESP32 publica a leitura a cada 5 s (JSON)
    termoalerta/paciente1/alerta      -> ESP32 publica febre detectada / normalizada (JSON)
    termoalerta/paciente1/status      -> ESP32 publica o estado atual
    termoalerta/paciente1/comando     -> ESP32 recebe "ler", "silenciar" e "testar"
*/

#include <WiFi.h>
#include <PubSubClient.h>
#include <OneWire.h>
#include <DallasTemperature.h>
#include "time.h"

// ---------- Rede e broker ----------
const char* WIFI_SSID  = "Wokwi-GUEST";
const char* WIFI_SENHA = "";
const char* BROKER     = "broker.hivemq.com";
const int   PORTA      = 1883;

const char* TOPICO_TEMPERATURA = "termoalerta/paciente1/temperatura";
const char* TOPICO_ALERTA      = "termoalerta/paciente1/alerta";
const char* TOPICO_STATUS      = "termoalerta/paciente1/status";
const char* TOPICO_COMANDO     = "termoalerta/paciente1/comando";

// ---------- Pinos ----------
#define PINO_SENSOR     4    // DS18B20 (DQ) com resistor de 4,7 kOhm para 3,3 V
#define PINO_RELE       26   // rele da luz de chamada da enfermagem
#define PINO_BUZZER     25
#define PINO_LED_VERDE  32   // temperatura normal
#define PINO_LED_VERM   33   // febre

// ---------- Parametros ----------
const float LIMITE_FEBRE  = 37.8;           // febre a partir de 37,8 C
const float LIMITE_NORMAL = 37.5;           // volta ao normal abaixo de 37,5 C
const unsigned long INTERVALO_LEITURA = 5000;  // leitura a cada 5 s
const unsigned long DURACAO_TESTE     = 3000;  // teste do alarme: 3 s

OneWire oneWire(PINO_SENSOR);
DallasTemperature sensor(&oneWire);
WiFiClient espClient;
PubSubClient mqtt(espClient);

bool febre = false;
bool silenciado = false;
bool emTeste = false;
unsigned long fimTeste = 0;
unsigned long ultimaLeitura = 0;
unsigned long ultimoBip = 0;
unsigned long contador = 0;
float ultimaTemperatura = 0;

// usado para medir o tempo entre a deteccao da febre e a chegada no broker
unsigned long idDeteccao = 0;
unsigned long tempoDeteccao = 0;

// ---------------------------------------------------------------------
void conectarWiFi() {
  Serial.print("Conectando ao Wi-Fi");
  WiFi.begin(WIFI_SSID, WIFI_SENHA);
  while (WiFi.status() != WL_CONNECTED) {
    delay(250);
    Serial.print(".");
  }
  Serial.println(" conectado!");
}

void conectarMQTT() {
  while (!mqtt.connected()) {
    Serial.print("Conectando ao broker MQTT... ");
    String clientId = "termoalerta-esp32-" + String((uint32_t)esp_random(), HEX);
    if (mqtt.connect(clientId.c_str())) {
      Serial.println("conectado!");
      mqtt.subscribe(TOPICO_COMANDO);
      mqtt.subscribe(TOPICO_ALERTA);   // para confirmar a chegada no broker
      mqtt.publish(TOPICO_STATUS, febre ? "febre" : "normal");
    } else {
      Serial.print("falhou (rc=");
      Serial.print(mqtt.state());
      Serial.println("), tentando de novo em 2 s");
      delay(2000);
    }
  }
}

String dataHora() {
  struct tm t;
  if (!getLocalTime(&t, 100)) return "sem-horario";
  char buf[25];
  strftime(buf, sizeof(buf), "%d/%m/%Y %H:%M:%S", &t);
  return String(buf);
}

// ---------- Sensor ----------
float lerTemperatura() {
  sensor.requestTemperatures();              // pede a conversao ao DS18B20
  return sensor.getTempCByIndex(0);          // temperatura em graus Celsius
}

// ---------- Atuadores ----------
void ligarAlarme() {
  digitalWrite(PINO_RELE, HIGH);             // acende a luz de chamada
  digitalWrite(PINO_LED_VERM, HIGH);
  digitalWrite(PINO_LED_VERDE, LOW);
}

void desligarAlarme() {
  digitalWrite(PINO_RELE, LOW);
  noTone(PINO_BUZZER);
}

// ---------- Leitura, publicacao e verificacao da febre ----------
void publicarLeitura(float t) {
  contador++;
  String json = "{\"id\":" + String(contador) +
                ",\"temperatura_c\":" + String(t, 1) +
                ",\"estado\":\"" + String(febre ? "febre" : "normal") + "\"" +
                ",\"dataHora\":\"" + dataHora() + "\"}";
  mqtt.publish(TOPICO_TEMPERATURA, json.c_str());
  Serial.println("Temperatura: " + String(t, 1) + " C  -> " + json);
}

void publicarAlerta(String evento, float t) {
  contador++;
  String json = "{\"id\":" + String(contador) +
                ",\"evento\":\"" + evento + "\"" +
                ",\"temperatura_c\":" + String(t, 1) +
                ",\"dataHora\":\"" + dataHora() + "\"}";
  mqtt.publish(TOPICO_ALERTA, json.c_str());
  Serial.println("ALERTA publicado: " + json);
}

void verificarFebre(float t) {
  if (!febre && t >= LIMITE_FEBRE) {
    tempoDeteccao = millis();
    febre = true;
    silenciado = false;
    ligarAlarme();
    Serial.println(">> FEBRE detectada! Luz de chamada acionada.");
    idDeteccao = contador + 1;
    publicarAlerta("febre_detectada", t);
    mqtt.publish(TOPICO_STATUS, "febre");
  } else if (febre && t <= LIMITE_NORMAL) {
    febre = false;
    desligarAlarme();
    digitalWrite(PINO_LED_VERM, LOW);
    digitalWrite(PINO_LED_VERDE, HIGH);
    Serial.println(">> Temperatura normalizada.");
    publicarAlerta("temperatura_normalizada", t);
    mqtt.publish(TOPICO_STATUS, "normal");
  }
}

void fazerLeitura() {
  float t = lerTemperatura();
  if (t == DEVICE_DISCONNECTED_C) {
    Serial.println("Erro: sensor DS18B20 nao encontrado");
    return;
  }
  ultimaTemperatura = t;
  verificarFebre(t);
  publicarLeitura(t);
}

// ---------- Mensagens recebidas do broker ----------
void callback(char* topico, byte* payload, unsigned int tamanho) {
  String msg;
  for (unsigned int i = 0; i < tamanho; i++) msg += (char)payload[i];  // bytes -> texto
  msg.trim();
  String t = String(topico);

  if (t == TOPICO_COMANDO) {
    msg.toLowerCase();
    Serial.println("Comando recebido via MQTT: " + msg);
    if (msg == "ler") {
      fazerLeitura();
    } else if (msg == "silenciar") {
      silenciado = true;
      desligarAlarme();
      mqtt.publish(TOPICO_STATUS, "alarme_silenciado");
      Serial.println(">> Alarme silenciado pelo cuidador.");
    } else if (msg == "testar") {
      emTeste = true;
      fimTeste = millis() + DURACAO_TESTE;
      digitalWrite(PINO_RELE, HIGH);
      tone(PINO_BUZZER, 2000);
      mqtt.publish(TOPICO_STATUS, "alarme_teste");
      Serial.println(">> Teste do alarme: rele e buzzer ligados por 3 s.");
    }
  }

  // o proprio alerta de febre voltou do broker: mede o tempo
  if (t == TOPICO_ALERTA && idDeteccao > 0 &&
      msg.indexOf("\"id\":" + String(idDeteccao) + ",") >= 0) {
    unsigned long dt = millis() - tempoDeteccao;
    Serial.println("Tempo deteccao da febre -> mensagem no broker MQTT: " + String(dt) + " ms");
    idDeteccao = 0;
  }
}

// ---------------------------------------------------------------------
void setup() {
  Serial.begin(115200);
  pinMode(PINO_RELE, OUTPUT);
  pinMode(PINO_BUZZER, OUTPUT);
  pinMode(PINO_LED_VERDE, OUTPUT);
  pinMode(PINO_LED_VERM, OUTPUT);
  digitalWrite(PINO_LED_VERDE, HIGH);

  sensor.begin();
  sensor.setResolution(10);                  // 0,25 C, leitura mais rapida

  conectarWiFi();
  configTime(-3 * 3600, 0, "pool.ntp.org");  // horario de Brasilia
  struct tm tm;
  getLocalTime(&tm, 10000);                  // espera o horario sincronizar

  mqtt.setServer(BROKER, PORTA);
  mqtt.setKeepAlive(60);                     // evita quedas no simulador
  mqtt.setCallback(callback);
  conectarMQTT();

  Serial.println("TermoAlerta pronto! Febre a partir de 37,8 C.");
}

void loop() {
  if (!mqtt.connected()) conectarMQTT();
  mqtt.loop();

  if (millis() - ultimaLeitura >= INTERVALO_LEITURA) {
    ultimaLeitura = millis();
    fazerLeitura();
  }

  // bipe de alerta enquanto houver febre e o alarme nao foi silenciado
  if (febre && !silenciado && !emTeste && millis() - ultimoBip >= 1000) {
    tone(PINO_BUZZER, 1500, 300);
    ultimoBip = millis();
  }

  // fim do teste do alarme
  if (emTeste && millis() >= fimTeste) {
    emTeste = false;
    noTone(PINO_BUZZER);
    if (!(febre && !silenciado)) digitalWrite(PINO_RELE, LOW);
    mqtt.publish(TOPICO_STATUS, febre ? "febre" : "normal");
  }
}
