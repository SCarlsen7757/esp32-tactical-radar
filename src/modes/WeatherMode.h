#pragma once

#include "../IRadarMode.h"
#include <display_config.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

// Renders live Doppler radar imagery from the Rain Viewer public API.
// A 256×256 PNG tile is downloaded every 5 minutes and drawn centered on the
// display, with range rings and a thin sweep line overlaid on top.
class WeatherMode : public IRadarMode {
public:
    WeatherMode(float lat, float lon);
    ~WeatherMode() override;

    void begin()                              override;
    void end()                                override;
    void update(unsigned long nowMs)          override;
    void draw(RenderEngine& gfx)              override;
    void onDataReady(const JsonDocument& doc) override;
    const char* name() const                  override { return "Weather"; }

    // Returns the Rain Viewer weather-maps metadata JSON URL.
    static void buildUrl(float lat, float lon, char* buf, size_t len);

private:
    static constexpr size_t MAX_PNG_SIZE = 65536;  // 64 KB — ample for 256×256 tile

    float         _lat, _lon;
    int           _tileX = 0, _tileY = 0;  // Slippy-map tile coords at zoom 6
    float         _sweepAngle   = 0.0f;
    unsigned long _lastUpdateMs = 0;

    uint8_t*          _pngBuf      = nullptr;  // PSRAM; allocated in begin(), freed in end()
    size_t            _pngSize     = 0;
    bool              _hasRadarData = false;
    SemaphoreHandle_t _mutex        = nullptr;

    // Colour palette
    static constexpr uint32_t COLOR_PRIMARY = 0x00BFFF;  // deep sky blue (sweep)
    static constexpr uint32_t COLOR_DIM     = 0x004488;
    static constexpr uint32_t COLOR_BG      = 0x000000;
    static constexpr uint32_t COLOR_GRID    = 0x005A78;
};
