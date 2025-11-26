#include <WiFi.h>
#include <PubSubClient.h>
#include "DHT.h"

// WiFi Credentials
const char* WIFI_SSID = "Pufa";
const char* WIFI_PASS = "31415926535";

// NETPIE / MQTT Credentials (NodeMCU device)
const char* MQTT_SERVER = "mqtt.netpie.io"; 
const uint16_t MQTT_PORT = 1883;
const char* MQTT_CLIENT_ID = "0f07a41e-ea5d-4914-b22f-3475a9b71cd4";
const char* MQTT_USER = "c97xYzjMjAqNs41vU8UrDQo18EV6e2px";
const char* MQTT_PASS = "GZJEoJtGQh3MvTcjdqdbxu6Z5rQu5FkU";

#define PHOTORESISTOR_PIN 34
#define DHT_PIN 15
#define DHT_TYPE DHT11
#define LED_PIN 2

bool ledState = false;

WiFiClient espClient;
PubSubClient client(espClient);
DHT dht(DHT_PIN, DHT_TYPE);

// ---------------- WiFi & MQTT ----------------
void connectWiFi() {
  Serial.print("Connecting to WiFi");
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  while(WiFi.status() != WL_CONNECTED){
    Serial.print(".");
    delay(500);
  }
  Serial.println("\nWiFi Connected");
}

void connectMQTT() {
  client.setServer(MQTT_SERVER, MQTT_PORT);
  while(!client.connected()){
    Serial.print("Connecting MQTT...");
    if(client.connect(MQTT_CLIENT_ID, MQTT_USER, MQTT_PASS)){
      Serial.println("Connected");
      // Subscribe to speech text topic
      client.subscribe("@msg/speech-text");
      Serial.println("Subscribed to @msg/speech-text");
    } else {
      Serial.print("Failed, rc=");
      Serial.print(client.state());
      delay(500);
    }
  }
}

// ---------------- Callback ----------------
void mqttCallback(char* topic, byte* payload, unsigned int length) {
  String message;
  for(unsigned int i = 0; i < length; i++){
    message += (char)payload[i];
  }
  Serial.println("Received message: " + message);

  // Turn LED ON/OFF based on Thai words
  if(message == "on"){  // Open / Turn ON
    digitalWrite(LED_PIN, HIGH);
    ledState = true;
    Serial.println("LED turned ON");
  } else if(message == "off"){ // Close / Turn OFF
    digitalWrite(LED_PIN, LOW);
    ledState = false;
    Serial.println("LED turned OFF");
  }
}

// ---------------- Sensors ----------------
float readPhotoresistor() {
  float rawValue = analogRead(PHOTORESISTOR_PIN);
  return (rawValue / 4095.0); // ESP32 ADC 12-bit
}

void readDHT(float &temperature, float &humidity) {
  temperature = dht.readTemperature();
  humidity = dht.readHumidity();
  if(isnan(temperature) || isnan(humidity)){
    temperature = NAN;
    humidity = NAN;
    Serial.println("Failed to read DHT!");
  }
}

// ---------------- Setup ----------------
void setup() {
  Serial.begin(115200);
  pinMode(LED_PIN, OUTPUT);
  dht.begin();

  connectWiFi();
  client.setCallback(mqttCallback);
  connectMQTT();
}

// ---------------- Main Loop ----------------
void loop() {
  if(WiFi.status() != WL_CONNECTED) connectWiFi();
  if(!client.connected()) connectMQTT();

  client.loop(); // handle MQTT messages

  // Optional: publish sensor data periodically
  float light = readPhotoresistor();
  float temperature, humidity;
  readDHT(temperature, humidity);

  char payload[128];
  snprintf(payload, sizeof(payload),
    "{\"data\":{\"light\":%.2f,\"temperature\":%.2f,\"humidity\":%.2f,\"ledState\":%d}}",
    light, temperature, humidity, ledState ? 1 : 0
  );

  client.publish("@shadow/data/update", payload);

  delay(2000); // adjust as needed
}
