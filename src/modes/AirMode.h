#pragma once

#include "../IRadarMode.h"
#include <display_config.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

struct AircraftTarget {
    float lat;
    float lon;
    float heading;       // degrees, 0=north, clockwise
    float altitudeM;     // metres above sea level
    char  callsign[10];  // ICAO callsign (8 chars max + null)
    bool  onGround;
};

// Renders live aircraft on a radar centred at the device's GPS location.
// Aircraft are projected via equirectangular approximation.
// Radar range: RADAR_RANGE_KM. Altitude encodes blip brightness.
// Palette: green phosphor on black.
class AirMode : public IRadarMode {
public:
    AirMode(float lat, float lon);
    ~AirMode() override;

    void begin()                              override;
    void update(unsigned long nowMs)          override;
    void draw(RenderEngine& gfx)              override;
    void onDataReady(const JsonDocument& doc) override;
    const char* name() const                  override { return "Air"; }

    // OpenSky Network API URL for a 4° bounding box around the location.
    static void buildUrl(float lat, float lon, char* buf, size_t len);

private:
    float         _lat, _lon;
    float         _sweepAngle   = 0.0f;
    unsigned long _lastUpdateMs = 0;

    AircraftTarget    _targets[MAX_AIR_TARGETS];
    int               _targetCount = 0;
    SemaphoreHandle_t _mutex       = nullptr;

    static constexpr float    RADAR_RANGE_KM = 200.0f;

    // Colour palette — green phosphor
    static constexpr uint32_t COLOR_PRIMARY  = 0x00FF41;
    static constexpr uint32_t COLOR_DIM      = 0x003300;
    static constexpr uint32_t COLOR_BG       = 0x000500;
    static constexpr uint32_t COLOR_GRID     = 0x001200;
    static constexpr uint32_t COLOR_ALERT    = 0xFFFF00;

    void _drawTargets(RenderEngine& gfx);
    void _latLonToPixel(float tLat, float tLon, int& px, int& py) const;
    void _drawHeadingArrow(LGFX_Sprite& spr, int cx, int cy,
                           float headingDeg, uint32_t color);
};
