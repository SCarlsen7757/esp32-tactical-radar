#include <Arduino.h>
#include <WiFi.h>

#include "display_config.h"
#include "Config.h"
#include "IService.h"
#include "RenderEngine.h"
#include "ModeController.h"
#include "DataFetcher.h"
#include "modes/WeatherMode.h"
#include "modes/AirMode.h"
#include "modes/MarineMode.h"
#include "modes/SatelliteMode.h"

// ── Static storage for mode objects ─────────────────────────────────────────
// Modes are constructed with placement-new in setup() after config is loaded,
// so the correct lat/lon is available. No heap is used for these objects.
static alignas(WeatherMode)   uint8_t _wmStorage[sizeof(WeatherMode)];
static alignas(AirMode)       uint8_t _amStorage[sizeof(AirMode)];
static alignas(MarineMode)    uint8_t _mmStorage[sizeof(MarineMode)];
static alignas(SatelliteMode) uint8_t _smStorage[sizeof(SatelliteMode)];

// Core singletons — plain static instances (no PSRAM needed for these).
static RenderEngine   renderEngine;
static ModeController modeController;
static DataFetcher    dataFetcher;

// Mode pointers — set in setup().
static WeatherMode*   weatherMode   = nullptr;
static AirMode*       airMode       = nullptr;
static MarineMode*    marineMode    = nullptr;
static SatelliteMode* satelliteMode = nullptr;

// ── Auto-switch timer ────────────────────────────────────────────────────────
static constexpr unsigned long MODE_SWITCH_INTERVAL_MS = 60UL * 1000;  // 60 s

// ── WiFi helper ──────────────────────────────────────────────────────────────
static bool connectWiFi(const char* ssid, const char* password,
                         unsigned long timeoutMs = 20000) {
    if (ssid[0] == '\0') {
        Serial.println("[WiFi] No SSID configured — skipping");
        return false;
    }
    Serial.printf("[WiFi] Connecting to %s", ssid);
    WiFi.mode(WIFI_STA);
    WiFi.begin(ssid, password);

    unsigned long start = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - start < timeoutMs) {
        delay(500);
        Serial.print(".");
    }
    if (WiFi.status() == WL_CONNECTED) {
        Serial.printf("\n[WiFi] Connected — IP: %s\n",
                      WiFi.localIP().toString().c_str());
        return true;
    }
    Serial.println("\n[WiFi] Connection failed — fetches will retry later");
    return false;
}

// ── setup ────────────────────────────────────────────────────────────────────
void setup() {
#ifdef BOARD_ESP32S3_EYE
    // Silence the onboard speaker amplifier immediately to prevent boot beep.
    // The NS4168 PA enable floats high during reset, driving the speaker from I2S noise.
    pinMode(PIN_SPEAKER_PA_EN, OUTPUT);
    digitalWrite(PIN_SPEAKER_PA_EN, LOW);
#endif

    Serial.begin(115200);
    delay(500);
    Serial.println("\n[Boot] === Radar Display ===");

    // 1. Load config from LittleFS /config.json
    if (!appConfig.load()) {
        Serial.println("[Boot] Config load failed — running with empty credentials");
    }

    // 2. Initialise display and allocate PSRAM sprite buffers
    renderEngine.begin();

    // 3. Construct mode objects with the loaded location
    weatherMode   = new (_wmStorage) WeatherMode  (appConfig.locationLat, appConfig.locationLon);
    airMode       = new (_amStorage) AirMode       (appConfig.locationLat, appConfig.locationLon);
    marineMode    = new (_mmStorage) MarineMode    (appConfig.locationLat, appConfig.locationLon, appConfig.aishubUsername);
    satelliteMode = new (_smStorage) SatelliteMode (appConfig.locationLat, appConfig.locationLon, appConfig.apiKeyN2yo);

    // 4. Register modes (first registered = default on boot)
    modeController.addMode(weatherMode);
    modeController.addMode(airMode);
    modeController.addMode(marineMode);
    modeController.addMode(satelliteMode);
    modeController.begin();

    // 5. Build fetch URLs and register with DataFetcher
    {
        char url[256];

        WeatherMode::buildUrl(appConfig.locationLat, appConfig.locationLon,
                              url, sizeof(url));
        dataFetcher.addFetch(url, 5UL * 60 * 1000, weatherMode);   // 5 min

        AirMode::buildUrl(appConfig.locationLat, appConfig.locationLon,
                          url, sizeof(url));
        dataFetcher.addFetch(url, 30UL * 1000, airMode);            // 30 s

        if (marineMode->isAvailable()) {
            MarineMode::buildUrl(appConfig.locationLat, appConfig.locationLon,
                                 appConfig.aishubUsername, url, sizeof(url));
            dataFetcher.addFetch(url, 60UL * 1000, marineMode);     // 60 s
        }

        if (satelliteMode->isAvailable()) {
            SatelliteMode::buildUrl(appConfig.locationLat, appConfig.locationLon,
                                    appConfig.apiKeyN2yo, url, sizeof(url));
            dataFetcher.addFetch(url, 30UL * 1000, satelliteMode);  // 30 s
        }
    }

    // 6. Connect WiFi (non-blocking failure — device renders without data)
    connectWiFi(appConfig.wifiSsid, appConfig.wifiPassword);

    // 7. Start DataFetcher task on Core 0
    dataFetcher.begin();

    // EXTENSION POINT ─ Future IService instances (LEDs, WebServer, REST API)
    // Each service should allocate static storage, then:
    //   static alignas(LedService) uint8_t _lsStorage[sizeof(LedService)];
    //   static LedService* ledService = new (_lsStorage) LedService();
    //   ledService->begin();  // starts its own FreeRTOS task on Core 0

    Serial.println("[Boot] Setup complete — entering render loop");
}

// ── loop ─────────────────────────────────────────────────────────────────────
// Runs exclusively on Core 1. Only rendering and animation here — no I/O.
void loop() {
    unsigned long frameStart = millis();
    static unsigned long lastModeSwitch = 0;

    // Auto-switch mode every MODE_SWITCH_INTERVAL_MS
    if (frameStart - lastModeSwitch >= MODE_SWITCH_INTERVAL_MS) {
        lastModeSwitch = frameStart;
        modeController.switchToNext();
    }

    // Render frame
    IRadarMode* mode = modeController.active();
    if (mode) {
        mode->update(frameStart);
        mode->draw(renderEngine);
        renderEngine.flip();
    }

    // Frame pacing — target 30 fps (33 ms budget)
    unsigned long elapsed = millis() - frameStart;
    if (elapsed < 33) {
        delay(33 - elapsed);
    }
}
