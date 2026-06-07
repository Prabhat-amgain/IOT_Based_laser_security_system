# 🔴 Laser Intruder Detection System

A home security project using **ESP32**, laser sensor, LED, and buzzer.

## Components
- ESP32 Dev Module
- Laser sensor module
- Red LED + 220Ω resistor
- Passive buzzer
- Breadboard + jumper wires

## Pin Wiring
| Component   | ESP32 Pin |
|-------------|-----------|
| Sensor OUT  | GPIO 34   |
| LED +       | GPIO 26   |
| Buzzer +    | GPIO 25   |
| VCC         | 3.3V/5V   |
| GND         | GND       |

## Getting Started
1. Open `firmware/src/main.ino` in Arduino IDE
2. Select **ESP32 Dev Module** + correct COM port
3. Upload and open Serial Monitor at 115200 baud

## Dashboard
Open `dashboard/index.html` in a browser for live UI.
