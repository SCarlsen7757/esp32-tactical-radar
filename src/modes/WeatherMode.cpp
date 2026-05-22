#include "WeatherMode.h"
#include "../RenderEngine.h"
#include <Arduino.h>
#include <HTTPClient.h>
#include <WiFiClient.h>
#include <cmath>
#include <cstring>

// Radar tile opacity (0 = invisible, 255 = full brightness).
// Low value keeps no-rain areas near-black while still showing heavy rain.
static constexpr uint8_t RADAR_PNG_OPACITY = 70;

WeatherMode::WeatherMode(float lat, float lon) : _lat(lat), _lon(lon) {
    _mutex = xSemaphoreCreateMutex();

    // Compute Slippy-map tile coordinates at zoom 6
    const int zoom = 6;
    _tileX = (int)((lon + 180.0) / 360.0 * (1 << zoom));
    double lr = lat * M_PI / 180.0;
    _tileY = (int)((1.0 - log(tan(lr) + 1.0 / cos(lr)) / M_PI) / 2.0 * (1 << zoom));
    Serial.printf("[Weather] Tile coords: zoom=%d x=%d y=%d\n", zoom, _tileX, _tileY);
}

WeatherMode::~WeatherMode() {
    if (_pngBuf) { free(_pngBuf); _pngBuf = nullptr; }
    if (_mutex)  vSemaphoreDelete(_mutex);
}

void WeatherMode::buildUrl(float /*lat*/, float /*lon*/, char* buf, size_t len) {
    strncpy(buf, "https://api.rainviewer.com/public/weather-maps.json", len - 1);
    buf[len - 1] = '\0';
}

void WeatherMode::begin() {
    _sweepAngle   = 0.0f;
    _lastUpdateMs = 0;
    if (!_pngBuf) {
        _pngBuf = (uint8_t*)ps_malloc(MAX_PNG_SIZE);
        if (!_pngBuf) {
            Serial.println("[Weather] ERROR: PNG buffer alloc failed (PSRAM unavailable?)");
        }
    }
    _hasRadarData = false;
    _pngSize      = 0;
    Serial.println("[Weather] begin()");
}

void WeatherMode::end() {
    if (_pngBuf) {
        free(_pngBuf);
        _pngBuf = nullptr;
    }
    _hasRadarData = false;
    _pngSize      = 0;
    Serial.println("[Weather] end()");
}

void WeatherMode::update(unsigned long nowMs) {
    if (_lastUpdateMs > 0) {
        float dtSec  = (nowMs - _lastUpdateMs) / 1000.0f;
        _sweepAngle += 36.0f * dtSec;
        if (_sweepAngle >= 360.0f) _sweepAngle -= 360.0f;
    }
    _lastUpdateMs = nowMs;
}

void WeatherMode::draw(RenderEngine& gfx) {
    auto& spr = gfx.canvas();
    spr.fillScreen(spr.color888(0, 0, 0));

    // Draw Doppler radar PNG behind the grid
    if (xSemaphoreTake(_mutex, 0) == pdTRUE) {
        if (_hasRadarData && _pngSize > 0 && _pngBuf) {
            // Center the 256×256 tile on the 240×240 display: offset = 120 - 128 = -8
            spr.drawPng(_pngBuf, _pngSize,
                        DISPLAY_CENTER_X - 128, DISPLAY_CENTER_Y - 128);

            // Dim the entire tile in-place so no-rain areas stay near-black.
            // Scales both bytes of each RGB565 pixel uniformly — byte-order safe.
            uint16_t* buf = (uint16_t*)spr.getBuffer();
            const uint32_t f = RADAR_PNG_OPACITY;
            for (int i = 0, n = DISPLAY_WIDTH * DISPLAY_HEIGHT; i < n; ++i) {
                uint16_t c = buf[i];
                uint8_t hi = (uint8_t)((c >> 8)   * f >> 8);
                uint8_t lo = (uint8_t)((c & 0xFF) * f >> 8);
                buf[i] = ((uint16_t)hi << 8) | lo;
            }
        }
        xSemaphoreGive(_mutex);
    }

    // Rings at 36/72/108 px ≈ 50/100/150 km at zoom 6 (~1.4 km/px at 55°N)
    gfx.drawRadarGrid(COLOR_GRID, 36);
    // Thin 1px sweep with short trail so it doesn't obscure the radar image
    gfx.drawSweepLine(_sweepAngle, COLOR_PRIMARY, 45.0f, 0);
    gfx.drawRadarRing(COLOR_DIM);
}

void WeatherMode::onDataReady(const JsonDocument& doc) {
    if (!_pngBuf) return;  // mode is inactive — skip

    // Step 1: parse metadata
    const char* host = doc["host"];
    if (!host || host[0] == '\0') {
        Serial.println("[Weather] onDataReady: missing 'host'");
        return;
    }
    JsonArrayConst past = doc["radar"]["past"].as<JsonArrayConst>();
    if (past.isNull() || past.size() == 0) {
        Serial.println("[Weather] onDataReady: no radar.past frames");
        return;
    }
    const char* path = past[past.size() - 1]["path"];
    if (!path || path[0] == '\0') {
        Serial.println("[Weather] onDataReady: missing frame path");
        return;
    }

    // Step 2: build and fetch tile PNG
    char tileUrl[256];
    snprintf(tileUrl, sizeof(tileUrl),
             "%s%s/256/6/%d/%d/6/1.png",
             host, path, _tileX, _tileY);
    Serial.printf("[Weather] Fetching tile: %s\n", tileUrl);

    HTTPClient http;
    if (!http.begin(tileUrl)) {
        Serial.println("[Weather] Tile http.begin() failed");
        return;
    }
    http.setTimeout(15000);
    http.useHTTP10(true);
    int code = http.GET();
    if (code != HTTP_CODE_OK) {
        Serial.printf("[Weather] Tile HTTP %d\n", code);
        http.end();
        return;
    }

    int contentLen = http.getSize();
    WiFiClient* stream = http.getStreamPtr();
    size_t toRead = (contentLen > 0 && contentLen <= (int)MAX_PNG_SIZE)
                    ? (size_t)contentLen : MAX_PNG_SIZE;
    size_t bytesRead = stream->readBytes((char*)_pngBuf, toRead);
    http.end();

    if (bytesRead == 0) {
        Serial.println("[Weather] Tile read returned 0 bytes");
        return;
    }

    xSemaphoreTake(_mutex, portMAX_DELAY);
    _pngSize      = bytesRead;
    _hasRadarData = true;
    xSemaphoreGive(_mutex);

    Serial.printf("[Weather] Tile stored: %zu bytes\n", bytesRead);
}
