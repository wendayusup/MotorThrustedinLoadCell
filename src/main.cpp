#include <Arduino.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include "HX711.h"
#include <WiFi.h>
#include <PubSubClient.h>

// --- KONFIGURASI JARINGAN & MQTT ---
const char *ssid = "discrete";
const char *password = "wakanda_31";
const char *mqtt_server = "broker.emqx.io";
const char *topic_control = "wenda/polman/aerotest/control";
const char *topic_telemetry = "wenda/polman/aerotest/telemetry";

WiFiClient espClient;
PubSubClient client(espClient);

// --- KONFIGURASI PIN ---
const int pinMotor = 27;
const int LOADCELL_DOUT_PIN = 19;
const int LOADCELL_SCK_PIN = 18;
const int ZERO_BUTTON_PIN = 15;
const int LED_GREEN_PIN = 26;
const int LED_RED_PIN = 25;

LiquidCrystal_I2C lcd(0x27, 16, 2);
HX711 scale;

float weight = 0, smoothedWeight = 0;
const float alpha = 0.15;
float calibration_factor = 780.0;
int currentThrottle = 0;
String motorMode = "OFF";

unsigned long lastUpdate = 0, lastBlink = 0;
bool greenLedState = false;

// --- CALLBACK (LOGIKA ASLI KAMU) ---
void callback(char *topic, byte *payload, unsigned int length)
{
  String message = "";
  for (unsigned int i = 0; i < length; i++)
  {
    message += (char)payload[i];
  }

  // Tetap pakai logika perbandingan String asli kamu
  if (message == "ON")
  {
    motorMode = "ON ";
    currentThrottle = 100;
  }
  else if (message == "OFF" || message == "STOP")
  {
    motorMode = "OFF";
    currentThrottle = 0;
  }
  else if (message == "RANDOM")
  {
    motorMode = "RND";
  }
  else if (message == "UP")
  {
    motorMode = "MAN";
    currentThrottle += 15;
  }
  else if (message == "DOWN")
  {
    motorMode = "MAN";
    currentThrottle -= 15;
  }
  else if (message == "ZERO")
  {
    digitalWrite(LED_RED_PIN, HIGH);
    lcd.setCursor(0, 1);
    lcd.print("Zeroing...      ");
    scale.tare();
    smoothedWeight = 0;
    delay(500);
  }
  else
  {
    motorMode = "MAN";
    currentThrottle = message.toInt();
  }

  currentThrottle = constrain(currentThrottle, 0, 100);
  if (motorMode != "RND")
  {
    int pwmValue = map(currentThrottle, 0, 100, 255, 0);
    analogWrite(pinMotor, pwmValue);
  }
}

void setup()
{
  Serial.begin(115200);
  pinMode(pinMotor, OUTPUT);
  analogWrite(pinMotor, 255);
  pinMode(ZERO_BUTTON_PIN, INPUT_PULLUP);
  pinMode(LED_GREEN_PIN, OUTPUT);
  pinMode(LED_RED_PIN, OUTPUT);
  digitalWrite(LED_RED_PIN, HIGH);

  lcd.init();
  lcd.backlight();
  lcd.print("BOOTING...");

  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED)
  {
    delay(500);
  }

  client.setServer(mqtt_server, 1883);
  client.setCallback(callback);
  scale.begin(LOADCELL_DOUT_PIN, LOADCELL_SCK_PIN);
  scale.set_scale(calibration_factor);
  scale.tare();

  lcd.clear();
  lcd.print("System Ready");
}

void loop()
{
  if (WiFi.status() != WL_CONNECTED || !client.connected())
  {
    digitalWrite(LED_RED_PIN, HIGH);
    if (WiFi.status() == WL_CONNECTED && !client.connected())
    {
      String clientId = "Wenda-Aero-" + String(random(0xffff), HEX);
      if (client.connect(clientId.c_str()))
      {
        client.subscribe(topic_control);
      }
    }
  }
  else
  {
    digitalWrite(LED_RED_PIN, LOW);
    if (millis() - lastBlink >= 500)
    {
      greenLedState = !greenLedState;
      digitalWrite(LED_GREEN_PIN, greenLedState);
      lastBlink = millis();
    }
    client.loop();
  }

  if (motorMode == "RND" && millis() - lastUpdate >= 1000)
  { // Pakai timer update
    currentThrottle = random(10, 101);
    analogWrite(pinMotor, map(currentThrottle, 0, 100, 255, 0));
  }

  if (digitalRead(ZERO_BUTTON_PIN) == LOW)
  {
    scale.tare();
    smoothedWeight = 0;
    delay(300);
  }

  if (millis() - lastUpdate >= 200)
  {
    if (scale.is_ready())
    {
      weight = -scale.get_units(1);
      smoothedWeight = (alpha * weight) + ((1.0 - alpha) * smoothedWeight);
    }

    // --- FORMARTING LCD AGAR TETAP RAPI ---
    char line0[17], line1[17];
    snprintf(line0, sizeof(line0), "Wgt: %6.1f g  ", smoothedWeight);
    snprintf(line1, sizeof(line1), "[%-3s] Gas: %3d%% ", motorMode.c_str(), currentThrottle);

    lcd.setCursor(0, 0);
    lcd.print(line0);
    lcd.setCursor(0, 1);
    lcd.print(line1);

    String telemetryData = "{\"weight\": " + String(smoothedWeight, 1) +
                           ", \"throttle\": " + String(currentThrottle) +
                           ", \"mode\": \"" + motorMode + "\"}";

    if (client.connected())
    {
      client.publish(topic_telemetry, telemetryData.c_str());
    }
    lastUpdate = millis();
  }
}