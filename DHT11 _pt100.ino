#include <WiFi.h>
#include <HTTPClient.h>
#include <DHT.h>
#include <ArduinoJson.h>
#include <Adafruit_MAX31865.h>

// === WiFi Credentials ===
const char* ssid = "Ooredoo-4F1DC7";
const char* password = "sk97&$MN";

// === Unique Encrypted Identifier (flashed manually per board) ===
String encryptedId = "76d01fb8236782a4625996e5cd6978b0:f26521e46a56f1f62b887340eca30ce7";  // <-- Set manually per board

// === Server Base URL ===
String serverBase = "https://f3739a481d84.ngrok-free.app";
String deviceName = "";
String freqUrl = "";
String uploadUrl = "";

// === DHT11 ===
#define DHTPIN 4
#define DHTTYPE DHT11
DHT dht(DHTPIN, DHTTYPE);

// === MAX31865 (PT100) ===
#define MAX31865_CS   5
#define MAX31865_MOSI 23
#define MAX31865_MISO 19
#define MAX31865_SCK  18
Adafruit_MAX31865 max31865 = Adafruit_MAX31865(MAX31865_CS, MAX31865_MOSI, MAX31865_MISO, MAX31865_SCK);

// === PT100 Configuration ===
// RREF : résistance de référence utilisée sur le module MAX31865.
// → Vérifier la valeur sur la résistance CMS du module (ex: "430" = 430 Ω, ici c’est 431 Ω)
#define RREF      431.0 
// RNOMINAL : résistance nominale de la sonde PT100 à 0°C.
// → Généralement 100 Ω, mais ici c’est une sonde de 103 Ω
#define RNOMINAL  103.0

unsigned long lastSent = 0;
int sendFrequencyMinutes = 1;

void fetchFrequency() {
  if (WiFi.status() == WL_CONNECTED) {
    HTTPClient http;
    http.begin(freqUrl);
    int httpCode = http.GET();

    if (httpCode == 200) {
      String response = http.getString();
      StaticJsonDocument<128> doc;
      if (!deserializeJson(doc, response)) {
        int newFreq = doc["sendFrequency"];
        if (newFreq > 0 && newFreq != sendFrequencyMinutes) {
          Serial.printf(" Frequency changed: %d ➜ %d min\n", sendFrequencyMinutes, newFreq);
          sendFrequencyMinutes = newFreq;
        }
      }
    }
    http.end();
  }
}

bool fetchDeviceName() {
  if (WiFi.status() == WL_CONNECTED) {
    HTTPClient http;
    String url = serverBase + "/sensors/decrypt-device-name?encryptedId=" + encryptedId;
    http.begin(url);
    int httpCode = http.GET();

    if (httpCode == 200) {
      String response = http.getString();
      StaticJsonDocument<128> doc;
      if (!deserializeJson(doc, response)) {
        deviceName = doc["deviceName"].as<String>();
        Serial.println(" Device Name: " + deviceName);
        return true;
      }
    } else {
      Serial.printf(" Failed to fetch device name (HTTP %d)\n", httpCode);
    }
    http.end();
  }
  return false;
}

void setup() {
  Serial.begin(115200);
  delay(1000);
  Serial.println("Init...");

  dht.begin();
    // - MAX31865_3WIRE pour une sonde à 3 fils ( pour notre cas 2 wires pour une température stable)
  if (!max31865.begin(MAX31865_2WIRE)) {
    Serial.println("MAX31865 not detected!");
    while (1);
  }

  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) {
    delay(300);
    Serial.print(".");
  }

  Serial.println("\n WiFi connected!");

  if (!fetchDeviceName()) {
    Serial.println(" Failed to get device name. Stopping...");
    while (1);
  }

  freqUrl = serverBase + "/sensors/frequency/" + deviceName;
  uploadUrl = serverBase + "/upload";

  fetchFrequency();
}
float readPT100Temperature() {
  float sum = 0;
  const int samples = 10;
  for (int i = 0; i < samples; i++) {
    sum += max31865.temperature(RNOMINAL, RREF);
    delay(20);
  }
  return sum / samples;
}

void loop() {
  if (millis() - lastSent >= sendFrequencyMinutes * 60000UL) {
    lastSent = millis();

    float humidity = dht.readHumidity();
    //float temperature = max31865.temperature(RNOMINAL, RREF);
float temperature = readPT100Temperature();

    if (isnan(humidity)) {
      Serial.println("Invalid DHT11 reading.");
      return;
    }

    Serial.printf("🌡 Temp: %.2f °C | 💧 Humidity: %.2f %%\n", temperature, humidity);

    if (WiFi.status() == WL_CONNECTED) {
      HTTPClient http;
      http.begin(uploadUrl);
      http.addHeader("Content-Type", "application/json");

      String json = "{\"deviceName\": \"" + deviceName +
                    "\", \"temperature\": " + String(temperature, 2) +
                    ", \"humidity\": " + String(humidity, 2) + "}";

      int httpCode = http.POST(json);
      http.end();

      if (httpCode == 200) {
        Serial.println("✅ Data sent!");

      } else {
        Serial.printf("❌ Send failed, HTTP code: %d\n", httpCode);
      }

      fetchFrequency();
    }
  }

  delay(500);
}