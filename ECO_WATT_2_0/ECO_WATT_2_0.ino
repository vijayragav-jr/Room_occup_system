/*
 * ECO-WATT 2.0 — Dual-Sensor Smart Energy Management System
 * Controller : ESP32 DevModule (38-pin DevKit)
 * Sensors    : HC-SR501 (PIR Motion) + HC-SR04 (Ultrasonic Distance)
 * Display    : 0.96" I2C OLED (SSD1306, 128x64, Address 0x3C)
 * Load       : Option A — Low-voltage Demonstration Load LED on GPIO 19
 *              (Same pin can later drive a 1-channel relay module)
 *
 * Required Arduino IDE Libraries (Install via Library Manager):
 *   1. Adafruit SSD1306 (by Adafruit)
 *   2. Adafruit GFX Library (by Adafruit)
 */

#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

// ===================== PIN DEFINITIONS =====================
#define OLED_SDA        21
#define OLED_SCL        22

#define PIR_PIN         27   // HC-SR501 / HW-416A OUT (3.3V logic - safe for ESP32)
#define TRIG_PIN        25   // HC-SR04 TRIG
#define ECHO_PIN        33   // HC-SR04 ECHO (moved from 26 to avoid conflict with RED_LED; use 1:2 divider!)

#define BUTTON_PIN      32   // Push button to GND (uses internal INPUT_PULLUP)
#define RED_LED_PIN     26   // Red Monitoring / Standby Status LED (+ 220 ohm)
#define WHITE_LED_PIN   14   // White Demonstration Room Light / Load LED (+ 220 ohm)

// ===================== CONFIGURATION =====================
#define SCREEN_WIDTH    128
#define SCREEN_HEIGHT   64
#define OLED_ADDRESS    0x3C // Change to 0x3D if your OLED uses 0x3D

// Occupancy tuning (live-tunable from Web Dashboard or edited here)
int distanceThresholdCm        = 80;    // Object <= 80 cm counts as NEAR
const unsigned long PIR_LATCH_MS = 4000; // 4s window to pair PIR motion + Ultrasonic near
unsigned long vacancyTimeoutMs = 3000;  // 3s empty before turning load OFF

// Timing intervals
const unsigned long ULTRASONIC_INTERVAL_MS = 200;
const unsigned long OLED_INTERVAL_MS       = 250;
const unsigned long DEBOUNCE_MS            = 50;

// ===================== OBJECTS & STATE =====================
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);

enum OperatingMode {
  MODE_AUTO,
  MODE_MANUAL_ON,
  MODE_MANUAL_OFF
};

OperatingMode currentMode = MODE_AUTO;

bool roomOccupied   = false;
bool loadIsOn       = false;
bool pirRaw         = false;
bool pirRecent      = false;
bool ultrasonicNear = false;
int  distanceCm     = 999;

unsigned long lastPirTime        = 0;
unsigned long lastOccupiedTime   = 0;
unsigned long lastUltrasonicRead = 0;
unsigned long lastOledUpdate     = 0;

// Button debounce state
bool lastButtonReading     = HIGH;
bool stableButtonState     = HIGH;
unsigned long lastDebounce = 0;

// ===================== HELPER FUNCTIONS =====================

// Measure distance in cm using HC-SR04 (returns 999 if out of range / timeout)
int readUltrasonicCm() {
  digitalWrite(TRIG_PIN, LOW);
  delayMicroseconds(2);
  digitalWrite(TRIG_PIN, HIGH);
  delayMicroseconds(10);
  digitalWrite(TRIG_PIN, LOW);

  // 25,000 us timeout (~425 cm max) prevents blocking the loop
  unsigned long duration = pulseIn(ECHO_PIN, HIGH, 25000);
  if (duration == 0) {
    return 999;
  }
  int cm = (int)(duration * 0.0343 / 2.0);
  if (cm < 2 || cm > 400) {
    return 999;
  }
  return cm;
}

// Handle push-button press with debounce: cycles AUTO -> MANUAL ON -> MANUAL OFF
void handleButton() {
  bool reading = digitalRead(BUTTON_PIN);

  if (reading != lastButtonReading) {
    lastDebounce = millis();
  }

  if ((millis() - lastDebounce) > DEBOUNCE_MS) {
    if (reading != stableButtonState) {
      stableButtonState = reading;

      // Trigger on button press (active-LOW)
      if (stableButtonState == LOW) {
        if (currentMode == MODE_AUTO) {
          currentMode = MODE_MANUAL_ON;
          Serial.println("[MODE] Switched to MANUAL ON");
        } else if (currentMode == MODE_MANUAL_ON) {
          currentMode = MODE_MANUAL_OFF;
          Serial.println("[MODE] Switched to MANUAL OFF");
        } else {
          currentMode = MODE_AUTO;
          Serial.println("[MODE] Switched to AUTO");
        }
      }
    }
  }
  lastButtonReading = reading;
}

// Dual-sensor occupancy & load control logic
void updateSystemLogic() {
  unsigned long now = millis();

  // 1. Read PIR continuously
  pirRaw = (digitalRead(PIR_PIN) == HIGH);
  if (pirRaw) {
    lastPirTime = now;
  }
  pirRecent = (lastPirTime > 0) && ((now - lastPirTime) <= PIR_LATCH_MS);

  // 2. Read Ultrasonic periodically
  if (now - lastUltrasonicRead >= ULTRASONIC_INTERVAL_MS) {
    lastUltrasonicRead = now;
    distanceCm = readUltrasonicCm();
    ultrasonicNear = (distanceCm <= distanceThresholdCm);
  }

  // 3. Apply Operating Mode
  if (currentMode == MODE_MANUAL_ON) {
    loadIsOn = true;
    digitalWrite(WHITE_LED_PIN, HIGH);
    digitalWrite(RED_LED_PIN, LOW);
    return;
  }

  if (currentMode == MODE_MANUAL_OFF) {
    loadIsOn = false;
    digitalWrite(WHITE_LED_PIN, LOW);
    digitalWrite(RED_LED_PIN, LOW);
    return;
  }

  // MODE_AUTO: Dual-Sensor Occupancy Logic
  if (!roomOccupied) {
    // ENTRY CONDITION: Requires BOTH PIR motion AND Ultrasonic near
    if (pirRecent && ultrasonicNear) {
      roomOccupied = true;
      lastOccupiedTime = now;
      Serial.println("[AUTO] Dual-sensor verified -> ROOM OCCUPIED, LOAD ON");
    }
  } else {
    // HOLD CONDITION: Either new PIR motion OR Ultrasonic still near keeps room occupied
    // (Prevents light turning off when a person sits/stands still)
    if (pirRaw || ultrasonicNear) {
      lastOccupiedTime = now;
    }

    // VACANCY TIMEOUT: Both sensors clear for vacancyTimeoutMs
    if ((now - lastOccupiedTime) >= vacancyTimeoutMs) {
      roomOccupied = false;
      Serial.println("[AUTO] Vacancy timeout -> ROOM EMPTY, ENERGY SAVING MODE");
    }
  }

  loadIsOn = roomOccupied;
  digitalWrite(WHITE_LED_PIN, loadIsOn ? HIGH : LOW);
  digitalWrite(RED_LED_PIN, loadIsOn ? LOW : HIGH); // Red ON during monitoring/empty
}

// Draw startup splash screen
void showStartupScreen() {
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);

  display.setTextSize(2);
  display.setCursor(4, 6);
  display.println("ECO-WATT");

  display.setTextSize(1);
  display.setCursor(44, 26);
  display.println("VERSION 2.0");

  display.drawLine(0, 38, 127, 38, SSD1306_WHITE);

  display.setCursor(6, 44);
  display.println("SMART ENERGY SYSTEM");
  display.setCursor(18, 55);
  display.println("INITIALIZING...");
  display.display();
}

// Update main OLED status screen
void updateOled() {
  unsigned long now = millis();
  if (now - lastOledUpdate < OLED_INTERVAL_MS) {
    return;
  }
  lastOledUpdate = now;

  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);

  // Header bar
  display.setCursor(0, 0);
  if (currentMode == MODE_AUTO) {
    display.print("ECO-WATT 2.0   [AUTO]");
  } else if (currentMode == MODE_MANUAL_ON) {
    display.print("ECO-WATT 2.0 [MAN ON]");
  } else {
    display.print("ECO-WATT 2.0[MAN OFF]");
  }
  display.drawLine(0, 10, 127, 10, SSD1306_WHITE);

  // Room & Load status
  display.setCursor(0, 15);
  if (currentMode == MODE_AUTO) {
    display.print("ROOM : ");
    display.println(roomOccupied ? "OCCUPIED" : "EMPTY");
  } else {
    display.println("MODE : MANUAL OVERRIDE");
  }

  display.setCursor(0, 27);
  display.print("LIGHT: ");
  display.println(loadIsOn ? "ON" : "OFF");

  // Live sensor readings (proves both sensors are active)
  display.setCursor(0, 39);
  display.print("PIR:");
  display.print(pirRecent ? "YES " : "NO  ");
  display.print("US:");
  if (distanceCm < 400) {
    display.print(distanceCm);
    display.print("cm");
  } else {
    display.print("FAR");
  }

  // Bottom status / countdown line
  display.setCursor(0, 53);
  if (currentMode == MODE_MANUAL_ON) {
    display.print("STATUS: FORCED ON");
  } else if (currentMode == MODE_MANUAL_OFF) {
    display.print("STATUS: FORCED OFF");
  } else if (!roomOccupied) {
    display.print("ENERGY SAVING MODE");
  } else if (pirRaw || ultrasonicNear) {
    display.print("STATUS: PRESENCE OK");
  } else {
    unsigned long elapsed = now - lastOccupiedTime;
    unsigned long remainSec = (elapsed < vacancyTimeoutMs)
                                ? ((vacancyTimeoutMs - elapsed + 999) / 1000)
                                : 0;
    display.print("AUTO OFF IN: ");
    display.print(remainSec);
    display.print("s");
  }

  display.display();
}

// ===================== WEB SERIAL DASHBOARD =====================
unsigned long lastTelemetryTime = 0;
const unsigned long TELEMETRY_INTERVAL_MS = 300;
String serialCmdBuffer = "";

void handleSerialCommands() {
  while (Serial.available() > 0) {
    char c = (char)Serial.read();
    if (c == '\n' || c == '\r') {
      serialCmdBuffer.trim();
      if (serialCmdBuffer == "AUTO") {
        currentMode = MODE_AUTO;
        Serial.println("[DASHBOARD] Switched to AUTO");
      } else if (serialCmdBuffer == "MAN_ON") {
        currentMode = MODE_MANUAL_ON;
        Serial.println("[DASHBOARD] Switched to MANUAL ON");
      } else if (serialCmdBuffer == "MAN_OFF") {
        currentMode = MODE_MANUAL_OFF;
        Serial.println("[DASHBOARD] Switched to MANUAL OFF");
      } else if (serialCmdBuffer.startsWith("THRESH:")) {
        int val = serialCmdBuffer.substring(7).toInt();
        if (val >= 20 && val <= 200) {
          distanceThresholdCm = val;
          Serial.print("[DASHBOARD] Threshold updated to ");
          Serial.println(distanceThresholdCm);
        }
      } else if (serialCmdBuffer.startsWith("TIMEOUT:")) {
        int sec = serialCmdBuffer.substring(8).toInt();
        if (sec >= 2 && sec <= 30) {
          vacancyTimeoutMs = (unsigned long)sec * 1000UL;
          Serial.print("[DASHBOARD] Timeout updated to ");
          Serial.println(sec);
        }
      }
      serialCmdBuffer = "";
    } else if (serialCmdBuffer.length() < 24) {
      serialCmdBuffer += c;
    }
  }
}

void sendTelemetry() {
  unsigned long now = millis();
  if (now - lastTelemetryTime < TELEMETRY_INTERVAL_MS) {
    return;
  }
  lastTelemetryTime = now;

  int remainSec = -1;
  if (currentMode == MODE_AUTO && roomOccupied && !pirRaw && !ultrasonicNear) {
    unsigned long elapsed = now - lastOccupiedTime;
    remainSec = (elapsed < vacancyTimeoutMs)
                  ? (int)((vacancyTimeoutMs - elapsed + 999) / 1000)
                  : 0;
  }

  const char* modeStr = (currentMode == MODE_AUTO) ? "AUTO" :
                        (currentMode == MODE_MANUAL_ON) ? "MAN_ON" : "MAN_OFF";

  Serial.print("DATA:{\"mode\":\"");
  Serial.print(modeStr);
  Serial.print("\",\"occupied\":");
  Serial.print(roomOccupied ? 1 : 0);
  Serial.print(",\"load\":");
  Serial.print(loadIsOn ? 1 : 0);
  Serial.print(",\"pir\":");
  Serial.print(pirRecent ? 1 : 0);
  Serial.print(",\"pirRaw\":");
  Serial.print(pirRaw ? 1 : 0);
  Serial.print(",\"dist\":");
  Serial.print(distanceCm);
  Serial.print(",\"near\":");
  Serial.print(ultrasonicNear ? 1 : 0);
  Serial.print(",\"countdown\":");
  Serial.print(remainSec);
  Serial.print(",\"thresh\":");
  Serial.print(distanceThresholdCm);
  Serial.print(",\"timeout\":");
  Serial.print((int)(vacancyTimeoutMs / 1000UL));
  Serial.println("}");
}

// ===================== SETUP & LOOP =====================
void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.println("\n=== ECO-WATT 2.0 STARTING ===");

  pinMode(PIR_PIN, INPUT);
  pinMode(TRIG_PIN, OUTPUT);
  pinMode(ECHO_PIN, INPUT);
  pinMode(BUTTON_PIN, INPUT_PULLUP);
  pinMode(RED_LED_PIN, OUTPUT);
  pinMode(WHITE_LED_PIN, OUTPUT);

  digitalWrite(TRIG_PIN, LOW);
  digitalWrite(WHITE_LED_PIN, LOW);
  digitalWrite(RED_LED_PIN, HIGH);

  // Initialize I2C OLED
  Wire.begin(OLED_SDA, OLED_SCL);
  if (!display.begin(SSD1306_SWITCHCAPVCC, OLED_ADDRESS)) {
    Serial.println("ERROR: SSD1306 OLED not found! Check SDA(21), SCL(22), VCC(3.3V), GND.");
  } else {
    showStartupScreen();
  }

  delay(2500);
  Serial.println("System ready. Entering AUTO monitoring mode.");
}

void loop() {
  handleButton();
  handleSerialCommands();
  updateSystemLogic();
  updateOled();
  sendTelemetry();
}
