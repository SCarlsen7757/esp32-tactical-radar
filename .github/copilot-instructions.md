# Copilot Instructions — ESP32 Tactical Radar Display

## Project overview

A desk-mounted tactical radar display built on an ESP32-S3. It pulls live data from
internet APIs and renders animated radar-style visuals on a 1.28" round TFT display.
The visual style is military radar / submarine sonar / retro CRT / sci-fi tactical.

The device supports multiple display modes (Weather, Air, Marine, Satellite). The user
switches modes by tapping a button, but the mode classes themselves are fully decoupled
from how the switch is triggered.

---

## Hardware

### Production target

| Component | Details |
|---|---|
| **MCU** | FireBeetle 2 ESP32-S3 N16R8 (DFRobot) |
| **CPU** | Dual-core Xtensa LX7 @ 240 MHz |
| **RAM** | 512 KB SRAM + 8 MB PSRAM |
| **Flash** | 16 MB |
| **Display** | 1.28" round TFT, GC9A01 driver, 240×240 px |
| **Framework** | PlatformIO + Arduino |
| **Language** | C++ |

### Development / testing board

| Component | Details |
|---|---|
| **Board** | ESP32-S3-EYE v2.2 (Espressif) |
| **CPU** | Dual-core Xtensa LX7 @ 240 MHz |
| **RAM** | 512 KB SRAM + 8 MB OPI PSRAM |
| **Flash** | 8 MB |
| **Display** | 1.3" LCD, **ST7789** driver, 240×240 px (square) |

The EYE has the same resolution and PSRAM profile as the production board. Switching
from EYE to FireBeetle + GC9A01 requires only a **LovyanGFX display config change** —
all rendering, mode, and data code is identical. The onboard camera and microphone are
unused and can be ignored. The square display means radar circle corners are visible
during development; this is expected and acceptable.

To swap display targets, change the `LovyanGFX` setup struct in `include/display_config.h`
(driver class, pin assignments, and rotation). No other files should need changes.

The display resolution is **240×240** at project start, with a future upgrade path to
~440×440 (e.g. RM67162 AMOLED). All rendering code **must use `DISPLAY_WIDTH` and
`DISPLAY_HEIGHT` constants** — never hardcode pixel dimensions.

---

## Architecture

### Core assignment

| Core | Responsibility |
|---|---|
| **Core 0** | `DataFetcher` — HTTP polling, JSON parsing, writing shared data buffers |
| **Core 1** | `RenderEngine` + active mode `update()` / `draw()` — all display work |

Data is exchanged between cores via a mutex-protected shared buffer per mode.

### Key classes

#### `IRadarMode` (interface)

Every display mode implements this interface:

```cpp
class IRadarMode {
public:
    virtual void begin() = 0;                           // called when mode becomes active
    virtual void end() {}                               // called when mode becomes inactive (default: no-op)
    virtual void update(unsigned long nowMs) = 0;
    virtual void draw(RenderEngine& gfx) = 0;
    virtual void onDataReady(const JsonDocument& doc) = 0;
    virtual const char* name() const = 0;
    virtual bool isAvailable() const { return true; }  // return false if required credentials are missing
    bool isActive() const;                              // managed by ModeController
    void setActive(bool active);                        // called by ModeController only
    virtual ~IRadarMode() = default;
};
```

- `begin()` — called once when the mode becomes active; reset state, start timers,
  allocate any large (PSRAM) buffers
- `end()` — called when mode becomes inactive; free PSRAM buffers allocated in `begin()`
- `update(nowMs)` — called every loop tick; advance animation state (no drawing here)
- `draw(gfx)` — render current frame to the sprite buffer via `RenderEngine`;
  must call `canvas().fillScreen()` at the start
- `onDataReady(doc)` — called by `DataFetcher` (Core 0) when fresh JSON arrives; copy
  only what the mode needs into its own fixed-size buffer; **do not store the JsonDocument**
- `isAvailable()` — `ModeController` skips modes that return `false` (e.g. missing API key)
- `isActive()` / `setActive()` — `DataFetcher` skips HTTP fetches for inactive modes

#### `ModeController`

Owns the list of modes and the currently active one. Exposes a single `switchToNext()`
method. Callers (button ISR, timer, REST endpoint) call `switchToNext()` — modes are
completely unaware of what triggered the switch.

```cpp
class ModeController {
public:
    void addMode(IRadarMode* mode);
    void begin();
    void switchToNext();
    IRadarMode* active();
};
```

#### `RenderEngine`

Owns the LovyanGFX instance and the double-buffered sprites (allocated in PSRAM).
Modes call drawing primitives through `RenderEngine`; they never touch the display
object directly.

```cpp
class RenderEngine {
public:
    void begin();
    void flip();                          // push back buffer to display
    LGFX_Sprite& canvas();               // back buffer for the active frame
    int width() const;                    // returns DISPLAY_WIDTH
    int height() const;                   // returns DISPLAY_HEIGHT
};
```

#### `DataFetcher`

Runs on Core 0. Each mode registers a fetch descriptor (URL, polling interval).
`DataFetcher` fires HTTP requests on schedule and calls `mode->onDataReady(doc)`.

```cpp
struct FetchDescriptor {
    char          url[256];       // full URL including query parameters
    unsigned long intervalMs;
    IRadarMode*   target;
    unsigned long _lastFetchMs;   // internal — tracks last successful fetch time
};

class DataFetcher {
public:
    void addFetch(const char* url, unsigned long intervalMs, IRadarMode* target);
    void begin();   // spawns Core 0 task
};
```

#### `Config`

Loaded once at boot from LittleFS `/config.json`. Provides:

```cpp
struct Config {
    char wifiSsid[64];
    char wifiPassword[64];
    float locationLat;
    float locationLon;
    char apiKeyN2yo[64];      // Satellite mode (if used)
    // extend as needed
};
```

---

## Display modes

| Mode | Status | Data source | Poll interval | Accent palette |
|---|---|---|---|---|
| **Weather** | ✅ Implemented | Rain Viewer public API (Doppler radar tiles) | 5 min | Light blue (light rain) → deep blue → red (intense rain) |
| **Air** | 🗺️ Roadmap | TBD (OpenSky or similar) | 30 s | Green phosphor on black |
| **Marine** | 🗺️ Roadmap | TBD (AIS or similar) | 60 s | Amber/orange on dark navy |
| **Satellite** | 🗺️ Roadmap | TBD (N2YO or Celestrak) | 30 s | Purple/white on black |

### Weather mode — Rain Viewer API

The Weather mode is a **Doppler radar display**, not a forecast widget. It fetches live
composite radar imagery from the [Rain Viewer public API](https://www.rainviewer.com/api.html):

1. **Metadata request** — `GET https://api.rainviewer.com/public/weather-maps.json`
   returns a list of available radar-frame timestamps and a host base URL.
2. **Tile request** — a 256×256 PNG tile is fetched for the current location at zoom 6
   using slippy-map coordinates:
   `GET {host}/v2/radar/{timestamp}/256/{zoom}/{tileX}/{tileY}/2/1_1.png`
3. The PNG is decoded and drawn centered on the 240×240 display, with range rings and
   a thin sweep line overlaid.
4. No API key is required for Rain Viewer.

`WeatherMode::buildUrl()` builds the metadata URL; `onDataReady()` parses the JSON
and stores the latest tile URL. The DataFetcher then fetches the PNG binary separately
and delivers it via a second `onDataReady()` call (raw bytes, not JSON).

---

## Visual design

### Shared rendering rules

- **Radar sweep** — rotating line with a bright leading edge and a fading trail
  (angular fade, not a sharp cutoff). Rendered every frame.
- **Target persistence** — blips remain visible for several sweep rotations, fading
  from full brightness to transparent over time (phosphor decay effect).
- **Glow** — bright elements have a soft outer glow (drawn as concentric circles with
  decreasing alpha or a Gaussian-like approximation using layered circles).
- **Anti-aliased lines** — use LovyanGFX's `drawLine` with AA, or manually blend
  endpoints for thin diagonal lines.
- **Motion trails** — moving targets leave a short trail showing recent path.

### Optional effects (implement if performance allows)

- CRT scanlines — every other row slightly dimmed
- Phosphor bloom — overexposed highlights bleed into neighbours

### Color palette rules

- Each mode defines its own `primaryColor`, `dimColor`, `backgroundColor`, and
  `alertColor` constants at the top of its `.cpp` file.
- Use 16-bit RGB565 color values (LovyanGFX default).
- The radar sweep itself always uses the `primaryColor` of the active mode.

### Frame budget

Target **30 fps** minimum (33 ms per frame). Double-buffering via PSRAM sprites
eliminates screen tearing. Keep `draw()` under 25 ms to leave headroom for `update()`
and overhead.

---

## Configuration and storage

WiFi credentials, API keys, and location are stored in **LittleFS** at `/config.json`.
The file is loaded once in `setup()` before WiFi connect. The device uses **DHCP**.

Example `/config.json`:
```json
{
  "wifi_ssid": "MyNetwork",
  "wifi_password": "secret",
  "location_lat": 55.6761,
  "location_lon": 12.5683,
  "api_key_n2yo": ""
}
```

Never hardcode credentials in source files. Config keys that are not yet needed should
be present but empty.

---

## Project layout

```
radar-display/
├── src/
│   ├── main.cpp               # setup(), loop(), core task spawns
│   ├── Config.cpp / .h        # LittleFS config loader
│   ├── RenderEngine.cpp / .h  # LovyanGFX wrapper, sprite double-buffer
│   ├── ModeController.cpp / .h
│   ├── DataFetcher.cpp / .h
│   ├── IRadarMode.h           # interface only, no .cpp
│   ├── IService.h             # interface for optional peripheral services (LEDs, WebServer, etc.)
│   └── modes/
│       ├── WeatherMode.cpp / .h   # ✅ implemented — Rain Viewer Doppler radar
│       ├── AirMode.cpp / .h       # 🗺️ roadmap — stub only
│       ├── MarineMode.cpp / .h    # 🗺️ roadmap — stub only
│       └── SatelliteMode.cpp / .h # 🗺️ roadmap — stub only
├── include/
│   └── display_config.h       # DISPLAY_WIDTH, DISPLAY_HEIGHT, LovyanGFX board config
├── data/
│   └── config.json            # uploaded to LittleFS, not committed (add to .gitignore)
└── platformio.ini
```

---

## C++ conventions

- **Class names:** PascalCase (`RenderEngine`, `WeatherMode`)
- **Method names:** camelCase (`draw()`, `onDataReady()`)
- **Private fields and methods:** underscore prefix (`_sweepAngle`, `_fetchData()`)
- **Constants:** `UPPER_SNAKE_CASE` (`DISPLAY_WIDTH`, `MAX_TARGETS`)
- **No heap allocation after `setup()` completes.** Allocate all buffers (PSRAM or SRAM)
  during `begin()` calls. Use fixed-size arrays, not `std::vector` or `String` in the
  render/update loop.
- **No `String` class in hot paths.** Use `char[]` and `snprintf`.
- **Thread safety:** data shared between Core 0 and Core 1 must be guarded by a
  `SemaphoreHandle_t` mutex. Each mode owns its own mutex for its data buffer.
- **No blocking calls in `draw()` or `update()`.** Network and file I/O only in
  `DataFetcher` tasks on Core 0.

---

## Libraries (PlatformIO)

| Library | Purpose |
|---|---|
| `lovyan03/LovyanGFX` | Display driver + sprite rendering |
| `bblanchon/ArduinoJson` | JSON parsing for API responses |
| `arduino-libraries/ArduinoHttpClient` or `ESP32 HTTPClient` | HTTP GET requests |
| `lorol/LittleFS_esp32` | Filesystem for config storage (built-in on ESP32-S3 Arduino core) |

---

## Key constraints to respect

1. **Resolution independence** — `DISPLAY_WIDTH` / `DISPLAY_HEIGHT` everywhere.
2. **PSRAM for large buffers** — allocate sprite buffers with `ps_malloc()` or via
   LovyanGFX's PSRAM sprite allocation. Never allocate >16 KB on the stack.
3. **Mode isolation** — a mode must not access another mode's data or the display
   object directly. All rendering goes through `RenderEngine`.
4. **Decoupled mode switching** — `IRadarMode` has no knowledge of buttons, timers, or
   network triggers. Mode transitions happen only via `ModeController::switchToNext()`.
5. **Non-blocking fetch** — `DataFetcher` runs on Core 0 as a FreeRTOS task; it must
   never block Core 1. Use `xSemaphoreGive` / `xSemaphoreTake` for handoff.
