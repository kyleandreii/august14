#include <Firebase_ESP_Client.h>
#include <Wire.h>
#include <Arduino.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <DHT.h>
#include <WiFi.h>
#include <IRremoteESP8266.h>
#include <IRsend.h>
#include <time.h>

// --- I2C PIN CONFIGURATION ---
#define OLED_SDA 21
#define OLED_SCL 22

// --- CONFIGURATION ---
#define WIFI_SSID "ALT"
#define WIFI_PASSWORD "baDge7Es"
#define DATABASE_SECRET "DvhZNBNmaFVHMFSup70ezVZlEVHWwO87OrGK4Td7"
#define DATABASE_URL "https://pcc-stats-default-rtdb.asia-southeast1.firebasedatabase.app/"

// --- IR CONFIGURATION ---
const uint16_t kIrLedPin = 4;  // Unit 1 IR LED
const uint16_t kIrLedPin2 = 5; // Unit 2 IR LED
IRsend irsend(kIrLedPin);
IRsend irsend2(kIrLedPin2);
const uint16_t kFrequency = 38;

// --- Koppel AC RAW Data (ON/OFF only) ---
uint16_t rawOn[149] = {4850, 2500, 382, 428, 358, 406, 378, 424, 362, 956, 358, 924, 380, 426, 360, 404, 406, 388, 384, 422, 360, 946, 384, 402, 356, 442, 356, 426, 358, 948, 358, 404, 382, 404, 392, 424, 360, 426, 360, 426, 384, 930, 384, 400, 362, 944, 358, 426, 360, 416, 380, 948, 358, 428, 356, 428, 360, 436, 358, 424, 360, 924, 406, 400, 362, 416, 380, 426, 360, 424, 360, 428, 358, 438, 356, 430, 358, 426, 358, 406, 404, 414, 384, 400, 360, 426, 360, 424, 358, 438, 360, 426, 360, 428, 358, 402, 382, 436, 362, 424, 382, 898, 382, 426, 360, 436, 360, 426, 360, 924, 382, 390, 400, 428, 358, 924, 406, 404, 358, 404, 380, 956, 358, 428, 360, 402, 382, 428, 358, 436, 360, 424, 360, 426, 384, 404, 358, 436, 360, 940, 364, 924, 380, 946, 358, 428, 358, 21474, 4852};
uint16_t rawOff[149] = {4908, 2466, 416, 334, 452, 372, 412, 372, 414, 924, 392, 914, 390, 372, 414, 372, 414, 404, 392, 394, 390, 914, 390, 298, 488, 404, 392, 378, 408, 914, 390, 394, 390, 406, 390, 396, 390, 372, 414, 300, 486, 404, 390, 914, 390, 914, 390, 370, 416, 404, 390, 914, 392, 394, 390, 394, 392, 404, 392, 394, 390, 914, 390, 394, 392, 404, 392, 394, 390, 396, 390, 396, 390, 406, 390, 396, 390, 396, 390, 396, 390, 406, 392, 396, 390, 396, 390, 396, 390, 406, 390, 396, 390, 396, 390, 396, 390, 406, 390, 394, 392, 914, 390, 396, 370, 426, 388, 396, 366, 938, 390, 396, 390, 384, 390, 936, 390, 372, 412, 372, 412, 926, 390, 372, 414, 370, 414, 370, 416, 380, 416, 370, 414, 370, 416, 370, 416, 380, 416, 370, 416, 370, 416, 370, 416, 370, 416, 21416, 4908};

FirebaseData fbdo;
FirebaseData stream;
FirebaseAuth auth;
FirebaseConfig config;

#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);

#define DHTPIN 26
#define DHTTYPE DHT11
#define LED_PIN 27
#define RELAY_PIN 25
DHT dht(DHTPIN, DHTTYPE);

float minTemp = 20.0;
float maxTemp = 30.0;
unsigned long sendDataPrevMillis = 0;
int lastLoggedHour = -1;
unsigned long lastHistoryWriteAttempt = 0;
const unsigned long HISTORY_RETRY_INTERVAL_MS = 60000; // Retry failed writes every 60 seconds
unsigned long lastSerialPrintMillis = 0;
const unsigned long SERIAL_PRINT_INTERVAL_MS = 7000; // Print to serial every 2 seconds

// Automation configuration
bool automationEnabled = false;
float humidityOccupiedThreshold = 60.0;
float humidityEmptyThreshold = 50.0;
unsigned long lastAutomationActionMillis = 0;
const unsigned long AUTOMATION_COOLDOWN_MS = 120000; // 2 minutes cooldown between automated actions

void handleACCommand(String cmd, String unit = "unit_1");
void updateOLED(float currentTemp);
void runAutomation(float temp, float humidity);

void setup() {
  Serial.begin(115200);
  delay(2000); // Wait for serial to be ready
  Serial.println("=== ESP32 STARTING ===");
  
  Wire.begin(OLED_SDA, OLED_SCL);
  irsend.begin();
  irsend2.begin();
  
  Serial.println("IR senders initialized");

  pinMode(LED_PIN, OUTPUT);
  pinMode(RELAY_PIN, OUTPUT);
  dht.begin();

  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    Serial.println("OLED Failed");
    for (;;)
      ;
  }

  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\nWiFi Connected");

  configTime(8 * 3600, 0, "pool.ntp.org", "time.nist.gov");
  Serial.println("NTP configured");

  config.signer.tokens.legacy_token = DATABASE_SECRET;
  config.database_url = DATABASE_URL;
  Firebase.begin(&config, &auth);
  Firebase.reconnectWiFi(true);

  if (!Firebase.RTDB.beginStream(&stream, "/Room_1")) {
    Serial.println("Stream Error: " + stream.errorReason());
  } else {
    Serial.println("Stream OK - Listening to /Room_1 and all child paths");
  }

  Firebase.RTDB.setTimestamp(&fbdo, "/Room_1/last_seen");
  Firebase.RTDB.setBool(&fbdo, "/Room_1/online", true);
  
  Serial.println("Setup complete - history logging will check Firebase directly");
}

void loop() {
  if (Firebase.ready() && Firebase.RTDB.readStream(&stream)) {
    if (stream.streamAvailable()) {
      String path = stream.dataPath();
      String data = stream.stringData();
      
      // Debug: Log all received Firebase updates
      Serial.println("=== Firebase Update ===");
      Serial.println("Path: [" + path + "]");
      Serial.println("Data: [" + data + "]");
      Serial.println("=======================");

      // LOGIC: Check for threshold updates
      if (path == "/thresholds/minTemp" || path == "/minTemp") {
        minTemp = stream.floatData();
        Serial.printf("New Min Detected: %.1f\n", minTemp);
      } else if (path == "/thresholds/maxTemp" || path == "/maxTemp") {
        maxTemp = stream.floatData();
        Serial.printf("New Max Detected: %.1f\n", maxTemp);
      }
      // LOGIC: Check for automation configuration updates
      else if (path == "/automation/enabled" || path == "/automation/enabled") {
        automationEnabled = stream.boolData();
        Serial.printf("Automation %s\n", automationEnabled ? "ENABLED" : "DISABLED");
      } else if (path == "/automation/humidityOccupiedThreshold" || path.indexOf("humidityOccupiedThreshold") >= 0) {
        humidityOccupiedThreshold = stream.floatData();
        Serial.printf("Humidity Occupied Threshold: %.1f%%\n", humidityOccupiedThreshold);
      } else if (path == "/automation/humidityEmptyThreshold" || path.indexOf("humidityEmptyThreshold") >= 0) {
        humidityEmptyThreshold = stream.floatData();
        Serial.printf("Humidity Empty Threshold: %.1f%%\n", humidityEmptyThreshold);
      } 
      // LOGIC: Handle unit-specific AC commands
      else if (path == "/units/unit_1" || path.indexOf("unit_1") >= 0) {
        Serial.println(">>> MATCH: Unit 1 update detected");
        // Parse JSON to extract ac_command
        FirebaseJson &json = stream.jsonObject();
        FirebaseJsonData jsonData;
        if (json.get(jsonData, "ac_command")) {
          Serial.println(">>> Extracted ac_command: " + jsonData.stringValue);
          handleACCommand(jsonData.stringValue, "unit_1");
        } else {
          Serial.println(">>> No ac_command found in Unit 1 update");
        }
      } else if (path == "/units/unit_2" || path.indexOf("unit_2") >= 0) {
        Serial.println(">>> MATCH: Unit 2 update detected");
        // Parse JSON to extract ac_command
        FirebaseJson &json = stream.jsonObject();
        FirebaseJsonData jsonData;
        if (json.get(jsonData, "ac_command")) {
          Serial.println(">>> Extracted ac_command: " + jsonData.stringValue);
          handleACCommand(jsonData.stringValue, "unit_2");
        } else {
          Serial.println(">>> No ac_command found in Unit 2 update");
        }
      }
      // Legacy: Handle old room-level ac_command for backward compatibility
      else if (path == "/ac_command" || path.endsWith("ac_command")) {
        Serial.println(">>> MATCH: Legacy room-level AC command");
        handleACCommand(stream.stringData(), "unit_1"); // Default to unit_1 for legacy
      }
      // LOGIC: Handle batch updates (when multiple fields change at once)
      else if (path == "/" || path == "/thresholds") {
        Serial.println(">>> MATCH: Batch update detected");
        FirebaseJson &json = stream.jsonObject();
        FirebaseJsonData jsonData;

        if (json.get(jsonData, "minTemp")) minTemp = jsonData.floatValue;
        if (json.get(jsonData, "maxTemp")) maxTemp = jsonData.floatValue;
        
        // Check for automation configuration in batch updates
        if (json.get(jsonData, "automation/enabled")) {
          automationEnabled = jsonData.boolValue;
          Serial.printf("Automation %s (batch update)\n", automationEnabled ? "ENABLED" : "DISABLED");
        }
        if (json.get(jsonData, "automation/humidityOccupiedThreshold")) {
          humidityOccupiedThreshold = jsonData.floatValue;
          Serial.printf("Humidity Occupied Threshold: %.1f%% (batch update)\n", humidityOccupiedThreshold);
        }
        if (json.get(jsonData, "automation/humidityEmptyThreshold")) {
          humidityEmptyThreshold = jsonData.floatValue;
          Serial.printf("Humidity Empty Threshold: %.1f%% (batch update)\n", humidityEmptyThreshold);
        }
        
        // Check for unit commands in batch updates
        if (json.get(jsonData, "units/unit_1/ac_command")) {
          Serial.println(">>> MATCH: Unit 1 AC command in batch");
          handleACCommand(jsonData.stringValue, "unit_1");
        }
        if (json.get(jsonData, "units/unit_2/ac_command")) {
          Serial.println(">>> MATCH: Unit 2 AC command in batch");
          handleACCommand(jsonData.stringValue, "unit_2");
        }
        if (json.get(jsonData, "ac_command")) {
          Serial.println(">>> MATCH: Legacy AC command in batch");
          handleACCommand(jsonData.stringValue, "unit_1"); // Legacy
        }

        // Also check nested paths just in case
        if (json.get(jsonData, "thresholds/minTemp")) minTemp = jsonData.floatValue;
        if (json.get(jsonData, "thresholds/maxTemp")) maxTemp = jsonData.floatValue;
      } else {
        Serial.println(">>> NO MATCH: Path not handled");
      }
    }
  }

  float t = dht.readTemperature();
  float h = dht.readHumidity();

  // Debug output for sensor readings (throttled to every 2 seconds)
  if (millis() - lastSerialPrintMillis >= SERIAL_PRINT_INTERVAL_MS) {
    Serial.print("Temp: ");
    Serial.print(t);
    Serial.print("°C, Humidity: ");
    Serial.print(h);
    Serial.print("%, Sensor Status: ");
    Serial.println(isnan(t) ? "FAILED" : "OK");
    lastSerialPrintMillis = millis();
  }

  // Safety check for DHT sensor
  if (!isnan(t)) {
    bool isAlarm = (t < minTemp || t > maxTemp);
    digitalWrite(LED_PIN, isAlarm ? HIGH : LOW);

    // Auto-Relay control (Optional logic: Turn off if too cold)
    digitalWrite(RELAY_PIN, (t < minTemp) ? LOW : HIGH);
  } else {
    // Throttle DHT warning to avoid spamming
    if (millis() - lastSerialPrintMillis >= SERIAL_PRINT_INTERVAL_MS) {
      Serial.println("WARNING: DHT sensor not responding!");
    }
  }

  updateOLED(t);

  // Run automation logic every sensor reading cycle
  if (!isnan(t) && !isnan(h)) {
    runAutomation(t, h);
  }

  // Send data to Firebase every 10 seconds
  if (millis() - sendDataPrevMillis > 10000) {
    sendDataPrevMillis = millis();
    FirebaseJson updateData;
    updateData.add("temperature", t);
    updateData.add("status", (!isnan(t) && (t < minTemp || t > maxTemp)) ? "ALARM" : "NORMAL");
    Firebase.RTDB.updateNode(&fbdo, "/Room_1", &updateData);

    // Heartbeat — dashboard uses this to detect if the device
    // has gone silent (e.g. lost power)
    Firebase.RTDB.setTimestamp(&fbdo, "/Room_1/last_seen");
    
    // Hourly Historical Logging - self-healing, checks Firebase every cycle
    if (!isnan(t)) {
      // Check WiFi status and reconnect if needed
      if (WiFi.status() != WL_CONNECTED) {
        Serial.println("[History] WiFi disconnected, attempting reconnect...");
        WiFi.reconnect();
        delay(5000); // Wait for reconnect
      }
      
      // Get current time
      struct tm timeinfo;
      if (!getLocalTime(&timeinfo)) {
        Serial.println("[History] Failed to get local time");
      } else {
        // Build date key (YYYY-MM-DD)
        char dateKey[11];
        strftime(dateKey, sizeof(dateKey), "%Y-%m-%d", &timeinfo);
        
        // Build hour key (HH:00)
        char hourKey[6];
        strftime(hourKey, sizeof(hourKey), "%H:00", &timeinfo);
        
        // Build historical path
        String historyPath = "/history/Room_1/";
        historyPath += dateKey;
        historyPath += "/";
        historyPath += hourKey;
        
        // Check if Firebase is ready
        if (!Firebase.ready()) {
          Serial.println("[History] Firebase not ready, skipping this cycle");
        } else {
          // Check if this hour's entry already exists in Firebase
          if (Firebase.RTDB.getJSON(&fbdo, historyPath.c_str())) {
            // Entry exists, skip logging (but log periodically to show it's working)
            if (millis() - lastHistoryWriteAttempt > 300000) { // Log every 5 minutes
              Serial.printf("[History] Entry already exists for %s, system healthy\n", historyPath.c_str());
              lastHistoryWriteAttempt = millis();
            }
          } else {
            // Entry doesn't exist or check failed, attempt to write
            Serial.printf("[History] Entry missing for %s, attempting write...\n", historyPath.c_str());
            
            FirebaseJson historyData;
            historyData.add("temperature", t);
            historyData.add("humidity", dht.readHumidity());
            historyData.add("status", (t < minTemp || t > maxTemp) ? "ALARM" : "NORMAL");
            
            if (Firebase.RTDB.setJSON(&fbdo, historyPath.c_str(), &historyData)) {
              Serial.printf("[History] Successfully logged to %s\n", historyPath.c_str());
              lastLoggedHour = timeinfo.tm_hour;
              lastHistoryWriteAttempt = millis();
            } else {
              Serial.printf("[History] FAILED to log to %s: %s\n", historyPath.c_str(), fbdo.errorReason().c_str());
              Serial.printf("[History] WiFi Status: %d, Firebase Ready: %d\n", WiFi.status(), Firebase.ready());
              lastHistoryWriteAttempt = millis(); // Still update to avoid spamming
            }
          }
        }
      }
    }
  }
}

void updateOLED(float currentTemp) {
  display.clearDisplay();

  // Design: Inverted Header for PCC S.T.A.T.S. look
  display.fillScreen(SSD1306_WHITE);
  display.setTextColor(SSD1306_BLACK);

  // Top bar: Thresholds
  display.setTextSize(1);
  display.setCursor(5, 5);
  display.printf("SET: %.0fC - %.0fC", minTemp, maxTemp);

  // Divider line
  display.drawFastHLine(0, 15, 128, SSD1306_BLACK);

  // Main Temperature
  display.setCursor(20, 30);
  display.setTextSize(2);
  if (isnan(currentTemp)) {
    display.print("SENSOR ERR");
  } else {
    display.print(currentTemp, 1);
    display.print(" C");
  }

  // Footer status
  display.setTextSize(1);
  display.setCursor(5, 55);
  if (isnan(currentTemp)) {
    display.print("STATUS: NO READING");
  } else if (currentTemp < minTemp) {
    display.print("STATUS: TOO COLD");
  } else if (currentTemp > maxTemp) {
    display.print("STATUS: TOO HOT");
  } else {
    display.print("STATUS: NORMAL");
  }

  display.display();
}

void handleACCommand(String cmd, String unit) {
  Serial.println(">>> handleACCommand called - Unit: " + unit + ", Cmd: " + cmd);
  
  if (cmd == "IDLE" || cmd == "") {
    Serial.println(">>> Command is IDLE or empty, ignoring");
    return;
  }

  Serial.println("Command Received for " + unit + ": " + cmd);

  // Select appropriate IR sender based on unit
  IRsend* irSender = (unit == "unit_1") ? &irsend : &irsend2;
  String firebasePath = "/Room_1/units/" + unit + "/ac_command";

  // Only ON/OFF are wired — this IR capture set did not include
  // TEMP_UP/TEMP_DOWN raw arrays.
  if (cmd == "ON") {
    Serial.println(">>> SENDING IR: ON for " + unit + " on GPIO " + String((unit == "unit_1") ? kIrLedPin : kIrLedPin2));
    irSender->sendRaw(rawOn, 149, kFrequency);
    Serial.println(">>> IR transmission complete");
  } else if (cmd == "OFF") {
    Serial.println(">>> SENDING IR: OFF for " + unit + " on GPIO " + String((unit == "unit_1") ? kIrLedPin : kIrLedPin2));
    irSender->sendRaw(rawOff, 149, kFrequency);
    Serial.println(">>> IR transmission complete");
  } else {
    Serial.println("Unknown command ignored: " + cmd);
  }

  // Update Firebase state
  Firebase.RTDB.setString(&fbdo, firebasePath.c_str(), "IDLE");
  Firebase.RTDB.setBool(&fbdo, ("/Room_1/units/" + unit + "/ac").c_str(), (cmd == "ON"));
}

void runAutomation(float temp, float humidity) {
  // Check if automation is enabled
  if (!automationEnabled) {
    return; // Skip all automation logic if disabled
  }

  // Check cooldown timer to prevent rapid IR command spamming
  if (millis() - lastAutomationActionMillis < AUTOMATION_COOLDOWN_MS) {
    return; // Still in cooldown period
  }

  // Get current AC states for both units
  bool unit1On = false;
  bool unit2On = false;
  
  if (Firebase.RTDB.getBool(&fbdo, "/Room_1/units/unit_1/ac")) {
    unit1On = fbdo.boolData();
  }
  if (Firebase.RTDB.getBool(&fbdo, "/Room_1/units/unit_2/ac")) {
    unit2On = fbdo.boolData();
  }

  bool anyUnitOn = unit1On || unit2On;
  bool bothUnitsOn = unit1On && unit2On;

  // PRIORITY 1: Temperature Safety (Feature 2)
  // This takes priority over occupancy logic to prevent equipment damage
  
  // If temperature exceeds maxTemp, turn AC ON to cool the room
  if (temp > maxTemp && !anyUnitOn) {
    Serial.printf("[Automation] Room_1: Temp %.1f°C > maxTemp %.1f°C - turning AC ON (temp override)\n", temp, maxTemp);
    
    // Turn on both units (since we have one sensor, treat both as one room)
    handleACCommand("ON", "unit_1");
    if (Firebase.RTDB.getBool(&fbdo, "/Room_1/units/unit_2")) {
      handleACCommand("ON", "unit_2");
    }
    
    lastAutomationActionMillis = millis();
    return;
  }

  // If temperature drops below minTemp, turn AC OFF (room is too cold)
  if (temp < minTemp && anyUnitOn) {
    Serial.printf("[Automation] Room_1: Temp %.1f°C < minTemp %.1f°C - turning AC OFF (too cold)\n", temp, minTemp);
    
    // Turn off both units
    handleACCommand("OFF", "unit_1");
    if (Firebase.RTDB.getBool(&fbdo, "/Room_1/units/unit_2")) {
      handleACCommand("OFF", "unit_2");
    }
    
    lastAutomationActionMillis = millis();
    return;
  }

  // If temperature is back within safe range and AC was ON due to automation, turn it OFF
  // Use a threshold slightly above minTemp to avoid overshooting (e.g., minTemp + 1°C)
  float safeRangeLower = minTemp + 1.0;
  if (temp >= safeRangeLower && temp <= maxTemp && anyUnitOn) {
    Serial.printf("[Automation] Room_1: Temp %.1f°C back in safe range (%.1f-%.1f°C) - turning AC OFF\n", temp, safeRangeLower, maxTemp);
    
    // Turn off both units
    handleACCommand("OFF", "unit_1");
    if (Firebase.RTDB.getBool(&fbdo, "/Room_1/units/unit_2")) {
      handleACCommand("OFF", "unit_2");
    }
    
    lastAutomationActionMillis = millis();
    return;
  }

  // PRIORITY 2: Occupancy-based control via humidity (Feature 1)
  // Only runs if temperature is within safe range (Priority 1 didn't trigger)
  
  // If humidity rises above occupied threshold, people are present - turn AC ON
  if (humidity > humidityOccupiedThreshold && !anyUnitOn) {
    Serial.printf("[Automation] Room_1: Humidity %.1f%% > threshold %.1f%% - turning AC ON (occupancy detected)\n", humidity, humidityOccupiedThreshold);
    
    // Turn on both units
    handleACCommand("ON", "unit_1");
    if (Firebase.RTDB.getBool(&fbdo, "/Room_1/units/unit_2")) {
      handleACCommand("ON", "unit_2");
    }
    
    lastAutomationActionMillis = millis();
    return;
  }

  // If humidity drops below empty threshold, room is empty - turn AC OFF
  if (humidity < humidityEmptyThreshold && anyUnitOn) {
    Serial.printf("[Automation] Room_1: Humidity %.1f%% < threshold %.1f%% - turning AC OFF (room empty)\n", humidity, humidityEmptyThreshold);
    
    // Turn off both units
    handleACCommand("OFF", "unit_1");
    if (Firebase.RTDB.getBool(&fbdo, "/Room_1/units/unit_2")) {
      handleACCommand("OFF", "unit_2");
    }
    
    lastAutomationActionMillis = millis();
    return;
  }
}