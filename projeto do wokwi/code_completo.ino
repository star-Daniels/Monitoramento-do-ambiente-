#include <WiFi.h>
#include <WiFiManager.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <DHT.h>

#include <IRremoteESP8266.h>
#include <IRsend.h>
#include <ir_Gree.h>

// ================ FIREBASE ================

const char* FIREBASE_URL =
"https://house-climate-default-rtdb.firebaseio.com/ambiente.json";



#define DHT_PIN 16
#define DHT_TYPE DHT22

DHT dht(DHT_PIN, DHT_TYPE);

//#define PINO_LED 18
#define PINO_IR 18

IRGreeAC ar(PINO_IR);



WiFiManager wifiManager;

WiFiClientSecure clienteSeguro;

// ================ INTERVALOS ================

unsigned long ultimaLeitura = 0;
unsigned long ultimaLeituraFirebase = 0;
unsigned long ultimaTentativaWiFi = 0;

const unsigned long INTERVALO_DHT = 5000;
const unsigned long INTERVALO_FIREBASE = 3000;
const unsigned long INTERVALO_WIFI = 10000;

// ================ VARIAVEIS ================

// Dados do ambiente
float temperaturaAmbiente = 0;
float umidadeAmbiente = 0;

// Configuracoes recebidas do Firebase
int temperaturaAr = 24;
bool arLigado = false;

// Controle de comandos IR
bool primeiroComando = true;
bool ultimoEstadoAr = false;
int ultimaTemperaturaEnviada = -1;

// ================ WIFI MANAGER ================

void configurarWiFi() {

  Serial.println("Iniciando WiFiManager...");

  bool conectado = wifiManager.autoConnect(
    "ESP32-Climatizacao"
  );

  if (!conectado) {

    Serial.println("Falha na conexao WiFi.");

    delay(3000);
    ESP.restart();
  }

  Serial.println("WiFi conectado!");

  Serial.print("IP: ");
  Serial.println(WiFi.localIP());
}

// ================ ENVIAR DADOS FIREBASE ================

void enviarFirebase(float temperatura, float umidade) {

  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("WiFi desconectado.");
    return;
  }

  HTTPClient http;

  http.begin(clienteSeguro, FIREBASE_URL);

  http.setTimeout(5000);

  http.addHeader("Content-Type", "application/json");

  JsonDocument dados;

  dados["temperatura"] = temperatura;
  dados["umidade"] = umidade;

  String json;

  serializeJson(dados, json);

  int resposta = http.sendRequest("PATCH", json);

  if (resposta > 0) {

    Serial.print("Firebase atualizado! HTTP: ");
    Serial.println(resposta);

  } else {

    Serial.print("Erro ao enviar: ");
    Serial.println(http.errorToString(resposta));
  }

  http.end();
}

// ================ LER FIREBASE ================

void lerFirebase() {

  if (WiFi.status() != WL_CONNECTED) {
    return;
  }

  HTTPClient http;

  http.begin(clienteSeguro, FIREBASE_URL);

  http.setTimeout(5000);

  int resposta = http.GET();

  if (resposta == HTTP_CODE_OK) {

    String json = http.getString();

    JsonDocument dados;

    DeserializationError erro = deserializeJson(dados, json);

    if (erro) {

      Serial.println("Erro ao interpretar Firebase.");

      http.end();
      return;
    }

    // Temperatura desejada do ar

    if (!dados["ventilacaoTemperatura"].isNull()) {

      int novaTemperatura =
        dados["ventilacaoTemperatura"].as<int>();

      if (novaTemperatura >= 16 && novaTemperatura <= 30) {

        temperaturaAr = novaTemperatura;
      }
    }

    // Estado do ar-condicionado

    if (!dados["ar"].isNull()) {

      JsonVariant estado = dados["ar"];

      if (estado.is<bool>()) {

        arLigado = estado.as<bool>();

      } else if (estado.is<int>()) {

        arLigado = estado.as<int>() != 0;

      } else if (estado.is<const char*>()) {

        String valor = estado.as<String>();

        valor.toLowerCase();

        arLigado =
          valor == "true" ||
          valor == "ligado" ||
          valor == "on" ||
          valor == "1";
      }
    }

    Serial.println("-------------------------");

    Serial.print("Estado do ar: ");

    Serial.println(arLigado ? "LIGADO" : "DESLIGADO");

    Serial.print("Temperatura desejada: ");

    Serial.print(temperaturaAr);

    Serial.println(" C");

  } else {

    Serial.print("Erro ao ler Firebase: ");

    Serial.println(resposta);
  }

  http.end();
}

// ================ LIGAR AR ================

void ligarAr() {

  Serial.println("Enviando comando para ligar o ar...");

  ar.on();

  ar.setMode(kGreeCool);

  ar.setTemp(temperaturaAr);

  ar.setFan(kGreeAuto);

  ar.send();
  digitalWrite(PINO_LED, HIGH);

  Serial.println("Ar-condicionado LIGADO!");

  Serial.print("Temperatura: ");

  Serial.print(temperaturaAr);

  Serial.println(" C");
}

// ================ DESLIGAR AR ================

void desligarAr() {

  Serial.println("Enviando comando para desligar o ar...");

  ar.off();

  ar.send();
  digitalWrite(PINO_LED, LOW);

  Serial.println("Ar-condicionado DESLIGADO!");
}

// ================ MUDAR TEMPERATURA ================

void mudarTemperatura(int novaTemperatura) {

  if (novaTemperatura < 16 || novaTemperatura > 30) {

    Serial.println("Temperatura invalida!");

    return;
  }

  temperaturaAr = novaTemperatura;

  // So envia o comando se o ar estiver ligado

  if (arLigado) {

    Serial.println("Alterando temperatura...");

    ar.on();

    ar.setMode(kGreeCool);

    ar.setTemp(temperaturaAr);

    ar.setFan(kGreeAuto);

    ar.send();

    Serial.print("Nova temperatura: ");

    Serial.print(temperaturaAr);

    Serial.println(" C");
  }
}

// ================ CONTROLAR AR ================

void controlarAr() {

  // Verifica se houve alteracao no estado

  bool alteracaoEstado =
    arLigado != ultimoEstadoAr;

  // Primeiro comando ou alteracao no estado

  if (primeiroComando || alteracaoEstado) {

    if (arLigado) {

      ligarAr();

      ultimaTemperaturaEnviada = temperaturaAr;

    } else {

      desligarAr();
    }

    ultimoEstadoAr = arLigado;

    primeiroComando = false;

    return;
  }

  // Verifica alteracao de temperatura

  if (arLigado &&
      temperaturaAr != ultimaTemperaturaEnviada) {

    mudarTemperatura(temperaturaAr);

    ultimaTemperaturaEnviada = temperaturaAr;
  }
}

// ================ LER DHT22 ================

void lerDHT22() {

  float temperatura = dht.readTemperature();

  float umidade = dht.readHumidity();

  if (isnan(temperatura) || isnan(umidade)) {

    Serial.println("Erro na leitura do DHT22.");

    return;
  }

  temperaturaAmbiente = temperatura;

  umidadeAmbiente = umidade;

  Serial.println("=========================");

  Serial.println("DADOS DO AMBIENTE");

  Serial.print("Temperatura: ");

  Serial.print(temperaturaAmbiente);

  Serial.println(" C");

  Serial.print("Umidade: ");

  Serial.print(umidadeAmbiente);

  Serial.println(" %");

  enviarFirebase(temperaturaAmbiente, umidadeAmbiente);
}

// ================ SETUP ================

void setup() {

  Serial.begin(115200);

  // Inicializa sensor

  dht.begin();

  // Inicializa emissor infravermelho

  ar.begin();
  pinMode(PINO_LED, OUTPUT);
  digitalWrite(PINO_LED, LOW);

  // Configura HTTPS

  clienteSeguro.setInsecure();

  Serial.println();

  Serial.println("SISTEMA DE CLIMATIZACAO");

  Serial.println("=========================");

  // Configura WiFi

  configurarWiFi();

  // Le os comandos do Firebase

  lerFirebase();

  // Envia comando inicial ao ar

  controlarAr();

  // Faz primeira leitura do sensor

  lerDHT22();

  ultimaLeitura = millis();

  ultimaLeituraFirebase = millis();

  ultimaTentativaWiFi = millis();
}

// ================ LOOP ================

void loop() {

  unsigned long agora = millis();

  // Reconexao WiFi

  if (WiFi.status() != WL_CONNECTED &&
      agora - ultimaTentativaWiFi >= INTERVALO_WIFI) {

    ultimaTentativaWiFi = agora;

    Serial.println("Tentando reconectar WiFi...");

    WiFi.reconnect();
  }

  // Consulta Firebase a cada 3 segundos

  if (agora - ultimaLeituraFirebase >= INTERVALO_FIREBASE) {

    ultimaLeituraFirebase = agora;

    if (WiFi.status() == WL_CONNECTED) {

      lerFirebase();

      controlarAr();
    }
  }

  // Le DHT22 a cada 5 segundos

  if (agora - ultimaLeitura >= INTERVALO_DHT) {

    ultimaLeitura = agora;

    if (WiFi.status() == WL_CONNECTED) {

      lerDHT22();

    } else {

      Serial.println("Sem WiFi. Leitura ignorada.");
    }
  }
}
