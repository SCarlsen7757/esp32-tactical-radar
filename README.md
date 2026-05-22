# ESP32 Tactical Radar Display

A desk-mounted tactical radar display built on an ESP32-S3. It pulls live data from
internet APIs and renders animated radar-style visuals on a round 1.28" TFT display.
The visual style is inspired by military radar, submarine sonar, retro CRT, and sci-fi
tactical screens.

---

## Features

- **Animated radar sweep** with a glowing leading edge and phosphor-decay trail
- **Multiple display modes**, each with its own colour palette and data source:
  | Mode | Status | Data | Palette |
  |---|---|---|---|
  | **Weather** | ✅ Implemented | Rain Viewer (live Doppler radar tiles) | Blue → red (rain intensity) |
  | **Air** | 🗺️ Roadmap | ADS-B / flight traffic | Green phosphor on black |
  | **Marine** | 🗺️ Roadmap | AIS vessel traffic | Amber on dark navy |
  | **Satellite** | 🗺️ Roadmap | N2YO / Celestrak orbital passes | Purple / white on black |
- **Target persistence** — blips fade out over several sweep rotations (phosphor decay)
- **Motion trails** — moving targets leave a short path showing recent history
- **Soft glow** on bright elements
- **Double-buffered rendering** via PSRAM sprites — no screen tearing at 30 fps
- **Mode switching** via button tap (decoupled from mode logic)
- **WiFi credentials & API keys** stored in LittleFS `/config.json` — never in source

---

## Hardware

### Production board

| Component | Details |
| --- | --- |
| MCU | FireBeetle 2 ESP32-S3 N16R8 (DFRobot) |
| CPU | Dual-core Xtensa LX7 @ 240 MHz |
| RAM | 512 KB SRAM + 8 MB PSRAM |
| Flash | 16 MB |
| Display | 1.28" round TFT, GC9A01 driver, 240×240 px |

### Development / test board

| Component | Details |
| --- | --- |
| Board | ESP32-S3-EYE v2.2 (Espressif) |
| Display | 1.3" LCD, ST7789 driver, 240×240 px (square) |

Swapping between boards only requires changing the `LovyanGFX` setup struct in
`include/display_config.h`. All rendering, mode, and data code is identical.

---

## Weather mode — Doppler radar

The Weather mode is a **live Doppler rain radar display**, not a forecast widget. It
uses the free [Rain Viewer public API](https://www.rainviewer.com/api.html) (no API key
required):

1. Fetches `weather-maps.json` metadata to get the latest radar frame timestamp and host
2. Downloads a 256×256 PNG composite radar tile for the configured location (zoom 6)
3. Decodes and draws the tile centered on the 240×240 display
4. Overlays range rings and a rotating sweep line

Rain intensity is colour-mapped: light blue (drizzle) → deep blue → red (heavy rain).

> **Air, Marine, and Satellite modes** — the class stubs and architecture are in place,
> but data fetching and rendering are not yet implemented. They are on the roadmap.

## Project structure

```
radar-display/
├── src/
│   ├── main.cpp                # setup(), loop(), FreeRTOS task spawns
│   ├── Config.cpp / .h         # LittleFS config loader
│   ├── RenderEngine.cpp / .h   # LovyanGFX wrapper, PSRAM sprite double-buffer
│   ├── ModeController.cpp / .h # Mode list, active mode, switchToNext()
│   ├── DataFetcher.cpp / .h    # Core 0 HTTP polling task
│   ├── IRadarMode.h            # Interface: begin / end / update / draw / onDataReady
│   ├── IService.h              # Interface for optional peripheral services
│   └── modes/
│       ├── WeatherMode.cpp / .h    # ✅ Rain Viewer Doppler radar
│       ├── AirMode.cpp / .h        # 🗺️ Roadmap
│       ├── MarineMode.cpp / .h     # 🗺️ Roadmap
│       └── SatelliteMode.cpp / .h  # 🗺️ Roadmap
├── include/
│   └── display_config.h        # DISPLAY_WIDTH/HEIGHT, board-specific LovyanGFX setup
├── data/
│   └── config.json             # WiFi / API keys — upload to LittleFS, not committed
└── platformio.ini
```

---

## Getting started

### Prerequisites

- [PlatformIO](https://platformio.org/) (VS Code extension or CLI)
- ESP32-S3 board (FireBeetle 2 or ESP32-S3-EYE)

### 1. Clone & configure

```bash
git clone https://github.com/SCarlsen7757/esp32-tactical-radar.git
cd esp32-tactical-radar
```

Copy the example config and fill in your details:

```bash
cp data/config.json.example data/config.json
```

`data/config.json`:
```json
{
  "wifi_ssid": "YourNetwork",
  "wifi_password": "YourPassword",
  "location_lat": 35.2721,
  "location_lon": 09.8683,
  "api_key_n2yo": ""
}
```

### 2. Build & upload

Select your environment (`esp32-s3-eye` or `dfrobot_firebeetle2_esp32s3`):

```bash
# Build and flash firmware
pio run -e esp32-s3-eye -t upload

# Upload config to LittleFS
pio run -e esp32-s3-eye -t uploadfs
```

### 3. Monitor

```bash
pio device monitor -e esp32-s3-eye
```

---

## Architecture

| Core | Responsibility |
| --- | --- |
| **Core 0** | `DataFetcher` — HTTP polling, JSON parsing, writing shared data buffers |
| **Core 1** | `RenderEngine` + active mode `update()` / `draw()` — all display work |

Data is exchanged between cores via a per-mode mutex-protected buffer.
Modes implement the `IRadarMode` interface and are completely decoupled from each other,
from the button, and from network triggers.

---

## Libraries

| Library | Purpose |
| --- | --- |
| [LovyanGFX](https://github.com/lovyan03/LovyanGFX) | Display driver + PSRAM sprite rendering |
| [ArduinoJson](https://arduinojson.org/) | JSON parsing for API responses |
| ESP32 HTTPClient (built-in) | HTTP GET requests |
| LittleFS (built-in) | Config storage |

---
