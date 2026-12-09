# ECO-WATT 2.0 — Smart Occupancy-Based Energy Conservation System

An ESP32-based dual-sensor smart energy management prototype that combines **PIR motion detection** and **Ultrasonic proximity sensing** to automatically control room lighting loads, prevent false triggers, handle stationary occupants, and stream real-time telemetry to a live Web Serial IoT dashboard.

**Live Real-Time Dashboard (GitHub Pages):**  
👉 https://vijayragav-jr.github.io/Room_occup_system/

*(Open in Google Chrome or Microsoft Edge, close Arduino Serial Monitor, and click **Connect ESP32 (USB)** to stream live hardware telemetry and control the ESP32 in real time.)*

---

## Dual-Sensor Occupancy Logic

1. **AND-Gate Entry (Turns Load ON):** Requires **both** PIR motion (`HW-416A`) **and** Ultrasonic proximity (`HC-SR04 <= 80 cm`) to mark the room `OCCUPIED` — eliminating false triggers from distant movement or static furniture.
2. **OR-Gate Hold (Prevents Premature Shutoff):** While occupied, **either** continued PIR motion **or** Ultrasonic presence keeps the room light ON (handles a person sitting still).
3. **Configurable Vacancy Auto-Off:** Once both sensors are clear for the configured timeout (default **3 seconds**, live-tunable from the dashboard), the load automatically switches OFF and enters **Energy Saving Mode**.
4. **Manual Override:** Physical push button (`GPIO 32`) or dashboard buttons cycle `AUTO` → `MANUAL ON` → `MANUAL OFF`.

---

## Hardware Architecture & ESP32 Pinout (38-Pin DevKit)

| Component | Module Pin | ESP32 Pin | Notes |
|---|---|---|---|
| **0.96" OLED (SSD1306 I2C)** | `VCC` / `GND` / `SDA` / `SCL` | `3.3V` / `GND` / `GPIO 21` / `GPIO 22` | I2C address `0x3C` |
| **PIR Motion Sensor (HW-416A)** | `VCC` / `OUT` / `GND` | `5V` / `GPIO 27` / `GND` | 3.3V logic output |
| **Ultrasonic Sensor (HC-SR04)** | `VCC` / `TRIG` / `ECHO` / `GND` | `3.3V` / `GPIO 25` / `GPIO 33` / `GND` | Safe 3.3V operation |
| **Push Button (Manual Override)** | Leg 1 / Diagonal Leg 2 | `GPIO 32` / `GND` | Uses internal `INPUT_PULLUP` |
| **Red LED (Monitoring / Standby)** | Anode (`+`) via `220Ω` / Cathode (`−`) | `GPIO 26` / `GND` | ON in Energy Saving Mode |
| **White LED (Room Load)** | Anode (`+`) via `220Ω` / Cathode (`−`) | `GPIO 14` / `GND` | Represents room lighting load |

---

## Firmware Setup (Arduino IDE)

1. Install **ESP32** board support and select **ESP32 Dev Module**.
2. Install libraries via **Library Manager**:
   - `Adafruit SSD1306`
   - `Adafruit GFX Library`
3. Open `ECO_WATT_2_0/ECO_WATT_2_0.ino` and upload at `115200` baud.
4. Close Arduino Serial Monitor and open the live dashboard in Chrome/Edge to connect over USB.
