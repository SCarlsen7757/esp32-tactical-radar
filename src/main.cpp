#include <Arduino.h>
#include <WiFi.h>

#include "display_config.h"
#include "Config.h"
#include "IService.h"
#include "RenderEngine.h"
#include "ModeController.h"
#include "DataFetcher.h"

#ifdef ENABLE_WEATHER_MODE
#include "modes/WeatherMode.h"
#endif
#ifdef ENABLE_AIR_MODE
#include "modes/AirMode.h"
#endif
#ifdef ENABLE_MARINE_MODE
#include "modes/MarineMode.h"
#endif
#ifdef ENABLE_SATELLITE_MODE
#include "modes/SatelliteMode.h"
#endif

// ── Static storage for mode objects ─────────────────────────────────────────
// Modes are constructed with placement-new in setup() after config is loaded,
// so the correct lat/lon is available. No heap is used for these objects.
#ifdef ENABLE_WEATHER_MODE
static alignas(WeatherMode) uint8_t _wmStorage[sizeof(WeatherMode)];
static WeatherMode* weatherMode = nullptr;
#endif
#ifdef ENABLE_AIR_MODE
static alignas(AirMode) uint8_t _amStorage[sizeof(AirMode)];
static AirMode* airMode = nullptr;
#endif
#ifdef ENABLE_MARINE_MODE
static alignas(MarineMode) uint8_t _mmStorage[sizeof(MarineMode)];
static MarineMode* marineMode = nullptr;
#endif
#ifdef ENABLE_SATELLITE_MODE
static alignas(SatelliteMode) uint8_t _smStorage[sizeof(SatelliteMode)];
static SatelliteMode* satelliteMode = nullptr;
#endif

// Core singletons — plain static instances (no PSRAM needed for these).
static RenderEngine   renderEngine;
static ModeController modeController;
static DataFetcher    dataFetcher;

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
#ifdef ENABLE_WEATHER_MODE
    weatherMode = new (_wmStorage) WeatherMode(appConfig.locationLat, appConfig.locationLon);
#endif
#ifdef ENABLE_AIR_MODE
    airMode = new (_amStorage) AirMode(appConfig.locationLat, appConfig.locationLon);
#endif
#ifdef ENABLE_MARINE_MODE
    marineMode = new (_mmStorage) MarineMode(appConfig.locationLat, appConfig.locationLon, appConfig.aishubUsername);
#endif
#ifdef ENABLE_SATELLITE_MODE
    satelliteMode = new (_smStorage) SatelliteMode(appConfig.locationLat, appConfig.locationLon, appConfig.apiKeyN2yo);
#endif

    // 4. Register modes (first registered = default on boot)
#ifdef ENABLE_WEATHER_MODE
    modeController.addMode(weatherMode);
#endif
#ifdef ENABLE_AIR_MODE
    modeController.addMode(airMode);
#endif
#ifdef ENABLE_MARINE_MODE
    modeController.addMode(marineMode);
#endif
#ifdef ENABLE_SATELLITE_MODE
    modeController.addMode(satelliteMode);
#endif
    modeController.begin();

    // 5. Build fetch URLs and register with DataFetcher
    {
        char url[256];

#ifdef ENABLE_WEATHER_MODE
        WeatherMode::buildUrl(appConfig.locationLat, appConfig.locationLon,
                              url, sizeof(url));
        dataFetcher.addFetch(url, 5UL * 60 * 1000, weatherMode);   // 5 min
#endif

#ifdef ENABLE_AIR_MODE
        AirMode::buildUrl(appConfig.locationLat, appConfig.locationLon,
                          url, sizeof(url));
        dataFetcher.addFetch(url, 30UL * 1000, airMode);            // 30 s
#endif

#ifdef ENABLE_MARINE_MODE
        if (marineMode->isAvailable()) {
            MarineMode::buildUrl(appConfig.locationLat, appConfig.locationLon,
                                 appConfig.aishubUsername, url, sizeof(url));
            dataFetcher.addFetch(url, 60UL * 1000, marineMode);     // 60 s
        }
#endif

#ifdef ENABLE_SATELLITE_MODE
        if (satelliteMode->isAvailable()) {
            SatelliteMode::buildUrl(appConfig.locationLat, appConfig.locationLon,
                                    appConfig.apiKeyN2yo, url, sizeof(url));
            dataFetcher.addFetch(url, 30UL * 1000, satelliteMode);  // 30 s
        }
#endif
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
        if (WiFi.status() != WL_CONNECTED) {
            renderEngine.drawWifiOverlay(appConfig.wifiSsid);
        }
        renderEngine.flip();
    }

    // Frame pacing — target 30 fps (33 ms budget)
    unsigned long elapsed = millis() - frameStart;
    if (elapsed < 33) {
        delay(33 - elapsed);
    }
}
