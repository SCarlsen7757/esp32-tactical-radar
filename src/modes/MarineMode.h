#pragma once

#include "../IRadarMode.h"
#include <display_config.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

// AIS vessel type category (derived from NMEA SHIPTYPE field).
enum class VesselCategory : uint8_t {
    Unknown   = 0,
    Cargo     = 1,   // 70–79
    Tanker    = 2,   // 80–89
    Passenger = 3,   // 60–69
    HighSpeed = 4,   // 40–49
    Fishing   = 5,   // 30–39
    Other     = 6,
};

struct MarineTarget {
    float          lat;
    float          lon;
    float          heading;    // degrees, 0=north
    float          sogKnots;   // speed over ground
    VesselCategory category;
    char           name[21];   // NMEA vessel name (max 20 chars + null)
};

// Renders live AIS vessel data (via AISHub) on a nautical radar.
// Vessels are projected the same way as AirMode (equirectangular, ±1° bbox).
// Colour encodes vessel category. Palette: amber/orange on dark navy.
class MarineMode : public IRadarMode {
public:
    MarineMode(float lat, float lon, const char* username);
    ~MarineMode() override;

    void begin()                              override;
    void update(unsigned long nowMs)          override;
    void draw(RenderEngine& gfx)              override;
    void onDataReady(const JsonDocument& doc) override;
    const char* name()        const           override { return "Marine"; }
    bool        isAvailable() const           override { return _hasCredentials; }

    // AISHub JSON API URL (format=1, output=json, 2° bbox).
    static void buildUrl(float lat, float lon, const char* username,
                         char* buf, size_t len);

private:
    float         _lat, _lon;
    bool          _hasCredentials = false;
    float         _sweepAngle   = 0.0f;
    unsigned long _lastUpdateMs = 0;

    MarineTarget      _targets[MAX_MARINE_TARGETS];
    int               _targetCount = 0;
    SemaphoreHandle_t _mutex       = nullptr;

    static constexpr float    RADAR_RANGE_KM = 50.0f;  // nautical range is shorter

    // Colour palette — amber/orange on dark navy
    static constexpr uint32_t COLOR_PRIMARY  = 0xFFAA00;
    static constexpr uint32_t COLOR_DIM      = 0x332200;
    static constexpr uint32_t COLOR_BG       = 0x000510;
    static constexpr uint32_t COLOR_GRID     = 0x001030;
    static constexpr uint32_t COLOR_ALERT    = 0xFF4400;

    void     _drawTargets(RenderEngine& gfx);
    void     _latLonToPixel(float tLat, float tLon, int& px, int& py) const;
    uint32_t _categoryColor(VesselCategory cat) const;

    static VesselCategory _classifyType(int shipType);
};
