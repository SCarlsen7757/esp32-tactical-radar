#pragma once

#include "../IRadarMode.h"
#include <display_config.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

// One data point per forecast hour (up to MAX_WEATHER_POINTS).
struct WeatherPoint {
    float precipProbability;  // 0.0–1.0
    float precipMm;           // mm
    int   weatherCode;        // WMO weather code
};

// Renders hourly precipitation forecast as radar blips around the clock face.
// Hour 0 (midnight) = north, progressing clockwise. Distance from centre
// scales with precipitation probability. Colour shifts from sky-blue to red.
class WeatherMode : public IRadarMode {
public:
    WeatherMode(float lat, float lon);
    ~WeatherMode() override;

    void begin()                              override;
    void update(unsigned long nowMs)          override;
    void draw(RenderEngine& gfx)              override;
    void onDataReady(const JsonDocument& doc) override;
    const char* name() const                  override { return "Weather"; }

    // Writes the Open-Meteo hourly forecast URL for the given location into buf.
    static void buildUrl(float lat, float lon, char* buf, size_t len);

private:
    float         _lat, _lon;
    float         _sweepAngle    = 0.0f;  // compass degrees, 0=north, +clockwise
    unsigned long _lastUpdateMs  = 0;

    WeatherPoint      _data[MAX_WEATHER_POINTS];
    int               _dataCount = 0;
    SemaphoreHandle_t _mutex     = nullptr;

    // Colour palette
    static constexpr uint32_t COLOR_PRIMARY = 0x00BFFF;  // deep sky blue
    static constexpr uint32_t COLOR_DIM     = 0x003366;
    static constexpr uint32_t COLOR_BG      = 0x000A14;
    static constexpr uint32_t COLOR_GRID    = 0x001A2E;
    static constexpr uint32_t COLOR_ALERT   = 0xFF2200;

    void     _drawBlips(RenderEngine& gfx);
    uint32_t _precipColor(float prob, float mm) const;
};
