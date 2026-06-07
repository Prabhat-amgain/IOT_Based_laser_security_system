# Wiring Guide

| Component        | ESP32 GPIO | Notes                  |
|------------------|------------|------------------------|
| Laser Sensor OUT | GPIO 34    | Input-only pin         |
| Laser Sensor VCC | 3.3V/5V    | Check module specs     |
| Laser Sensor GND | GND        |                        |
| Red LED (+)      | GPIO 26    | Via 220Ω resistor      |
| Red LED (-)      | GND        |                        |
| Buzzer (+)       | GPIO 25    | Passive buzzer         |
| Buzzer (-)       | GND        |                        |
