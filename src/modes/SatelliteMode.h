#pragma once

#include "../IRadarMode.h"
#include <display_config.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

struct SatTarget {
    float azimuthDeg;    // 0=north, clockwise
    float elevationDeg;  // 0=horizon, 90=zenith
    float altitudeKm;
    char  name[25];      // satellite name (max 24 chars + null)
    int   satId;         // N2YO satellite ID
};

// Renders satellites currently above the horizon (via N2YO API) as a sky radar.
// Azimuth = compass angle on radar. Elevation maps radially:
//   90° (zenith)  → centre of radar
//   0°  (horizon) → rim of radar
// Palette: purple/white on black.
class SatelliteMode : public IRadarMode {
public:
    SatelliteMode(float lat, float lon, const char* apiKey);
    ~SatelliteMode() override;

    void begin()                              override;
    void update(unsigned long nowMs)          override;
    void draw(RenderEngine& gfx)              override;
    void onDataReady(const JsonDocument& doc) override;
    const char* name()        const           override { return "Satellite"; }
    bool        isAvailable() const           override { return _hasCredentials; }

    // N2YO "above" endpoint — returns satellites above minElevation degrees.
    static void buildUrl(float lat, float lon, const char* apiKey,
                         char* buf, size_t len);

private:
    float         _lat, _lon;
    bool          _hasCredentials = false;
    float         _sweepAngle   = 0.0f;
    unsigned long _lastUpdateMs = 0;

    SatTarget         _targets[MAX_SATELLITES];
    int               _targetCount = 0;
    SemaphoreHandle_t _mutex       = nullptr;

    // Colour palette — purple/white
    static constexpr uint32_t COLOR_PRIMARY  = 0xCC88FF;
    static constexpr uint32_t COLOR_DIM      = 0x440066;
    static constexpr uint32_t COLOR_BG       = 0x000000;
    static constexpr uint32_t COLOR_GRID     = 0x500080;
    static constexpr uint32_t COLOR_ALERT    = 0xFFFFFF;

    void _drawTargets(RenderEngine& gfx);
    // Convert N2YO satLat/satLon/satAlt to azimuth/elevation as seen from observer.
    static void _computeAzEl(float obsLat, float obsLon,
                              float satLat, float satLon, float satAltKm,
                              float& azOut, float& elOut);
};
