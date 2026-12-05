# Smart Eco-Cooler Box (Solar–Archimedes Hybrid + XIAO ESP32-S3)

Offline-first, energy-autonomous fish cooling system built around a retrofitted 100L DC 12V R290 inverter compressor (~45W), powered by a hybrid **200Wp Flexible Solar Panel + 50–100W Archimedes Screw Buoy Turbine** and **12.8V 50Ah LiFePO4** battery bank.

## Key Features
- **Hysteresis Compressor Control:** Automated DC 12V compressor relay/MOSFET regulation based on `DS18B20` (1-Wire) temperature feedback.
- **Power & Energy Telemetry:** Real-time bus voltage, current, and power monitoring via `INA219` (I2C).
- **Offline-First Datalogger:** Logs CSV telemetry every 30 seconds to internal `SPIFFS` flash and auto-syncs when harbor/TPI WiFi is detected.
- **Surplus Energy Utilization:** Drives a 35W 525 nm green underwater LED fish-attractor lamp via MOSFET PWM when battery voltage exceeds 13.2V.
- **On-Device UI:** Hardware SPI TFT display for live status and diagnostics.

## Repository Contents
- `firmware_xiao_esp32s3.ino` — Production firmware for Seeed Studio XIAO ESP32-S3
- `schematics/` — EasyEDA/Proteus system schematic & 3-phase charger schematic
