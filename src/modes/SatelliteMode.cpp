#include "SatelliteMode.h"
#include "../RenderEngine.h"
#include <cmath>
#include <cstring>

static constexpr float EARTH_R_KM = 6371.0f;
static constexpr float DEG2RAD    = M_PI / 180.0f;
static constexpr float RAD2DEG    = 180.0f / M_PI;

SatelliteMode::SatelliteMode(float lat, float lon, const char* apiKey)
    : _lat(lat), _lon(lon), _hasCredentials(apiKey && apiKey[0] != '\0') {
    _mutex = xSemaphoreCreateMutex();
    if (!_hasCredentials) {
        Serial.println("[Satellite] No N2YO API key — mode disabled");
    }
}

SatelliteMode::~SatelliteMode() {
    if (_mutex) vSemaphoreDelete(_mutex);
}

void SatelliteMode::buildUrl(float lat, float lon, const char* apiKey,
                              char* buf, size_t len) {
    // N2YO "above" endpoint: satellites above 10° elevation, all categories (0).
    snprintf(buf, len,
        "https://api.n2yo.com/rest/v1/satellite/above"
        "/%.4f/%.4f/0/10/0/&apiKey=%s",
        lat, lon, apiKey);
}

void SatelliteMode::begin() {
    _sweepAngle   = 0.0f;
    _lastUpdateMs = 0;
    Serial.println("[Satellite] begin()");
}

void SatelliteMode::update(unsigned long nowMs) {
    if (_lastUpdateMs > 0) {
        float dtSec  = (nowMs - _lastUpdateMs) / 1000.0f;
        _sweepAngle += 36.0f * dtSec;
        if (_sweepAngle >= 360.0f) _sweepAngle -= 360.0f;
    }
    _lastUpdateMs = nowMs;
}

void SatelliteMode::draw(RenderEngine& gfx) {
    auto& spr = gfx.canvas();
    spr.fillScreen(spr.color888(
        (COLOR_BG >> 16) & 0xFF, (COLOR_BG >> 8) & 0xFF, COLOR_BG & 0xFF));

    gfx.drawRadarGrid(COLOR_GRID);
    _drawTargets(gfx);
    gfx.drawSweepLine(_sweepAngle, COLOR_PRIMARY, 120.0f);
    gfx.drawRadarRing(COLOR_DIM);
}

void SatelliteMode::_drawTargets(RenderEngine& gfx) {
    if (xSemaphoreTake(_mutex, 0) != pdTRUE) return;

    int       count = _targetCount;
    SatTarget local[MAX_SATELLITES];
    memcpy(local, _targets, count * sizeof(SatTarget));

    xSemaphoreGive(_mutex);

    for (int i = 0; i < count; i++) {
        const SatTarget& t = local[i];

        // Elevation 90° → centre, 0° → rim.
        float radialFrac = 1.0f - (t.elevationDeg / 90.0f);
        float radialDist = radialFrac * (float)(DISPLAY_RADIUS - 6);

        float azRad = t.azimuthDeg * DEG2RAD;
        int   px    = DISPLAY_CENTER_X + (int)(radialDist * sinf(azRad));
        int   py    = DISPLAY_CENTER_Y - (int)(radialDist * cosf(azRad));

        if (px < 2 || px >= DISPLAY_WIDTH - 2 || py < 2 || py >= DISPLAY_HEIGHT - 2) continue;

        // Higher satellites (larger altitude) get a subtle brightness boost.
        float brightFrac = (t.altitudeKm > 1000.0f) ? 1.0f : t.altitudeKm / 1000.0f;
        uint8_t alpha    = (uint8_t)(140 + brightFrac * 115.0f);

        gfx.drawBlip(px, py, 2, COLOR_PRIMARY, alpha);
        gfx.drawGlow(px, py, COLOR_PRIMARY, (uint8_t)(brightFrac * 120.0f), 4);
    }
}

// Simplified azimuth/elevation from observer to satellite using flat-Earth
// approximation (error < 1° for altitudes > 200 km, which covers all LEO+).
// Note: the N2YO "above" endpoint returns satlat/satlng/satalt (sub-point),
// NOT observer-relative azimuth/elevation — so we compute them here.
void SatelliteMode::_computeAzEl(float obsLat, float obsLon,
                                  float satLat, float satLon, float satAltKm,
                                  float& azOut, float& elOut) {
    float obsLatR = obsLat * DEG2RAD;

    // Equirectangular delta (km)
    float dxKm = (satLon - obsLon) * DEG2RAD * EARTH_R_KM * cosf(obsLatR);
    float dyKm = (satLat - obsLat) * DEG2RAD * EARTH_R_KM;
    float dzKm = satAltKm;  // altitude above observer (approximate; ignores Earth curvature)

    float horizDist = sqrtf(dxKm * dxKm + dyKm * dyKm);

    elOut = atan2f(dzKm, horizDist) * RAD2DEG;

    // Azimuth: 0=north, clockwise.
    azOut = atan2f(dxKm, dyKm) * RAD2DEG;
    if (azOut < 0.0f) azOut += 360.0f;
}

void SatelliteMode::onDataReady(const JsonDocument& doc) {
    JsonArrayConst above = doc["above"].as<JsonArrayConst>();
    if (above.isNull()) {
        Serial.println("[Satellite] onDataReady: no 'above' array");
        return;
    }

    int       count = 0;
    SatTarget buf[MAX_SATELLITES];

    for (JsonObjectConst sat : above) {
        if (count >= MAX_SATELLITES) break;

        float satLat = sat["satlat"].as<float>();
        float satLon = sat["satlng"].as<float>();
        float satAlt = sat["satalt"].as<float>();

        SatTarget& t = buf[count];
        _computeAzEl(_lat, _lon, satLat, satLon, satAlt,
                     t.azimuthDeg, t.elevationDeg);

        if (t.elevationDeg < 0.0f) continue;  // below horizon

        t.altitudeKm = satAlt;
        t.satId      = sat["satid"].as<int>();
        const char* nm = sat["satname"].as<const char*>();
        strlcpy(t.name, nm ? nm : "", sizeof(t.name));
        count++;
    }

    xSemaphoreTake(_mutex, portMAX_DELAY);
    memcpy(_targets, buf, count * sizeof(SatTarget));
    _targetCount = count;
    xSemaphoreGive(_mutex);

    Serial.printf("[Satellite] Updated: %d satellites\n", count);
}
