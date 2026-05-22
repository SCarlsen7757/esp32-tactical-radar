#include "WeatherMode.h"
#include "../RenderEngine.h"
#include <cmath>
#include <cstring>

WeatherMode::WeatherMode(float lat, float lon) : _lat(lat), _lon(lon) {
    _mutex = xSemaphoreCreateMutex();
}

WeatherMode::~WeatherMode() {
    if (_mutex) vSemaphoreDelete(_mutex);
}

void WeatherMode::buildUrl(float lat, float lon, char* buf, size_t len) {
    snprintf(buf, len,
        "https://api.open-meteo.com/v1/forecast"
        "?latitude=%.4f&longitude=%.4f"
        "&hourly=precipitation_probability,precipitation,weathercode"
        "&forecast_days=1",
        lat, lon);
}

void WeatherMode::begin() {
    _sweepAngle   = 0.0f;
    _lastUpdateMs = 0;
    Serial.println("[Weather] begin()");
}

void WeatherMode::update(unsigned long nowMs) {
    // Sweep rotates 360° in 10 seconds (36°/s).
    if (_lastUpdateMs > 0) {
        float dtSec  = (nowMs - _lastUpdateMs) / 1000.0f;
        _sweepAngle += 36.0f * dtSec;
        if (_sweepAngle >= 360.0f) _sweepAngle -= 360.0f;
    }
    _lastUpdateMs = nowMs;
}

void WeatherMode::draw(RenderEngine& gfx) {
    auto& spr = gfx.canvas();

    // Clear canvas with mode background
    spr.fillScreen(spr.color888(
        (COLOR_BG >> 16) & 0xFF, (COLOR_BG >> 8) & 0xFF, COLOR_BG & 0xFF));

    gfx.drawRadarGrid(COLOR_GRID);
    _drawBlips(gfx);
    gfx.drawSweepLine(_sweepAngle, COLOR_PRIMARY, 80.0f);
    gfx.drawRadarRing(COLOR_DIM);
}

void WeatherMode::_drawBlips(RenderEngine& gfx) {
    // Non-blocking trylock: if Core 0 is writing, skip this frame's blips.
    if (xSemaphoreTake(_mutex, 0) != pdTRUE) return;

    int          count = _dataCount;
    WeatherPoint local[MAX_WEATHER_POINTS];
    memcpy(local, _data, count * sizeof(WeatherPoint));

    xSemaphoreGive(_mutex);

    if (count == 0) return;

    const float angleStep = 360.0f / (float)count;

    for (int i = 0; i < count; i++) {
        const WeatherPoint& wp = local[i];
        if (wp.precipProbability < 0.05f) continue;

        // Hour i maps to angle 0° (north) + i * step, clockwise.
        float angleDeg = (float)i * angleStep;
        float angleRad = angleDeg * (M_PI / 180.0f);

        // Distance: proportional to probability, between 24px and rim.
        float minDist = 24.0f;
        float maxDist = (float)(DISPLAY_RADIUS - 6);
        float dist    = minDist + (maxDist - minDist) * wp.precipProbability;

        int bx = DISPLAY_CENTER_X + (int)(dist * sinf(angleRad));
        int by = DISPLAY_CENTER_Y - (int)(dist * cosf(angleRad));

        uint32_t col   = _precipColor(wp.precipProbability, wp.precipMm);
        int      blipR = 2 + (int)(wp.precipProbability * 3.0f);
        uint8_t  alpha = (uint8_t)(100 + wp.precipProbability * 155.0f);

        gfx.drawBlip(bx, by, blipR, col, alpha);

        if (wp.precipProbability > 0.5f) {
            gfx.drawGlow(bx, by, col, (uint8_t)(wp.precipProbability * 160.0f), 5);
        }
    }
}

uint32_t WeatherMode::_precipColor(float prob, float mm) const {
    if (prob < 0.25f)               return 0x87CEEB;  // light sky blue
    if (prob < 0.50f || mm < 1.0f)  return 0x1E90FF;  // dodger blue
    if (prob < 0.75f || mm < 5.0f)  return 0x0033CC;  // deep blue
    if (mm < 20.0f)                  return 0xFF6600;  // orange (moderate rain)
    return COLOR_ALERT;                                 // red (heavy rain)
}

void WeatherMode::onDataReady(const JsonDocument& doc) {
    const JsonObjectConst hourly = doc["hourly"];
    if (hourly.isNull()) {
        Serial.println("[Weather] onDataReady: no 'hourly' key");
        return;
    }

    JsonArrayConst prob   = hourly["precipitation_probability"].as<JsonArrayConst>();
    JsonArrayConst precip = hourly["precipitation"].as<JsonArrayConst>();
    JsonArrayConst wcode  = hourly["weathercode"].as<JsonArrayConst>();

    if (prob.isNull()) {
        Serial.println("[Weather] onDataReady: no precipitation_probability");
        return;
    }

    int count = (int)prob.size();
    if (count > MAX_WEATHER_POINTS) count = MAX_WEATHER_POINTS;

    xSemaphoreTake(_mutex, portMAX_DELAY);
    for (int i = 0; i < count; i++) {
        _data[i].precipProbability = prob[i].as<float>() / 100.0f;
        _data[i].precipMm          = precip.isNull() ? 0.0f : precip[i].as<float>();
        _data[i].weatherCode       = wcode.isNull()  ? 0    : wcode[i].as<int>();
    }
    _dataCount = count;
    xSemaphoreGive(_mutex);

    Serial.printf("[Weather] Updated: %d hourly points\n", count);
}
