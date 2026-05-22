#include "AirMode.h"
#include "../RenderEngine.h"
#include <cmath>
#include <cstring>

// Earth radius for equirectangular projection (km).
static constexpr float EARTH_R_KM = 6371.0f;
static constexpr float DEG2RAD    = M_PI / 180.0f;

AirMode::AirMode(float lat, float lon) : _lat(lat), _lon(lon) {
    _mutex = xSemaphoreCreateMutex();
}

AirMode::~AirMode() {
    if (_mutex) vSemaphoreDelete(_mutex);
}

void AirMode::buildUrl(float lat, float lon, char* buf, size_t len) {
    // 4° bounding box centred on the device location.
    snprintf(buf, len,
        "https://opensky-network.org/api/states/all"
        "?lamin=%.4f&lomin=%.4f&lamax=%.4f&lomax=%.4f",
        lat - 2.0f, lon - 2.0f,
        lat + 2.0f, lon + 2.0f);
}

void AirMode::begin() {
    _sweepAngle   = 0.0f;
    _lastUpdateMs = 0;
    Serial.println("[Air] begin()");
}

void AirMode::update(unsigned long nowMs) {
    if (_lastUpdateMs > 0) {
        float dtSec  = (nowMs - _lastUpdateMs) / 1000.0f;
        _sweepAngle += 36.0f * dtSec;
        if (_sweepAngle >= 360.0f) _sweepAngle -= 360.0f;
    }
    _lastUpdateMs = nowMs;
}

void AirMode::draw(RenderEngine& gfx) {
    auto& spr = gfx.canvas();
    spr.fillScreen(spr.color888(
        (COLOR_BG >> 16) & 0xFF, (COLOR_BG >> 8) & 0xFF, COLOR_BG & 0xFF));

    gfx.drawRadarGrid(COLOR_GRID);
    _drawTargets(gfx);
    gfx.drawSweepLine(_sweepAngle, COLOR_PRIMARY, 120.0f);
    gfx.drawRadarRing(COLOR_DIM);
}

void AirMode::_drawTargets(RenderEngine& gfx) {
    if (xSemaphoreTake(_mutex, 0) != pdTRUE) return;

    int            count = _targetCount;
    AircraftTarget local[MAX_AIR_TARGETS];
    memcpy(local, _targets, count * sizeof(AircraftTarget));

    xSemaphoreGive(_mutex);

    auto& spr = gfx.canvas();

    for (int i = 0; i < count; i++) {
        const AircraftTarget& t = local[i];
        if (t.onGround) continue;  // hide ground traffic

        int px, py;
        _latLonToPixel(t.lat, t.lon, px, py);

        // Clamp to display area
        if (px < 2 || px >= DISPLAY_WIDTH - 2 || py < 2 || py >= DISPLAY_HEIGHT - 2) continue;

        // Brightness encodes altitude: 0 m = dim, 12000 m = full bright
        float altFrac = t.altitudeM / 12000.0f;
        if (altFrac > 1.0f) altFrac = 1.0f;
        uint8_t alpha = (uint8_t)(80 + altFrac * 175.0f);

        gfx.drawBlip(px, py, 2, COLOR_PRIMARY, alpha);
        gfx.drawGlow(px, py, COLOR_PRIMARY, (uint8_t)(altFrac * 120.0f), 4);
        _drawHeadingArrow(spr, px, py, t.heading, COLOR_PRIMARY);
    }
}

void AirMode::_latLonToPixel(float tLat, float tLon, int& px, int& py) const {
    // Equirectangular projection scaled to RADAR_RANGE_KM → DISPLAY_RADIUS pixels.
    float cosLat = cosf(_lat * DEG2RAD);
    float dxKm   = (tLon - _lon) * DEG2RAD * EARTH_R_KM * cosLat;
    float dyKm   = (tLat - _lat) * DEG2RAD * EARTH_R_KM;

    float scale = (float)DISPLAY_RADIUS / RADAR_RANGE_KM;
    px = DISPLAY_CENTER_X + (int)(dxKm * scale);
    py = DISPLAY_CENTER_Y - (int)(dyKm * scale);  // screen y inverted
}

void AirMode::_drawHeadingArrow(LGFX_Sprite& spr, int cx, int cy,
                                float headingDeg, uint32_t color) {
    const int LEN = 7;
    float rad = headingDeg * DEG2RAD;
    int   x2  = cx + (int)(LEN * sinf(rad));
    int   y2  = cy - (int)(LEN * cosf(rad));
    spr.drawLine(cx, cy, x2, y2,
                 spr.color888((color>>16)&0xFF, (color>>8)&0xFF, color&0xFF));
}

void AirMode::onDataReady(const JsonDocument& doc) {
    // OpenSky states array: each element is an array of fields.
    // [0]=icao24 [1]=callsign [5]=lon [6]=lat [7]=baro_alt [8]=on_ground [10]=heading
    JsonArrayConst states = doc["states"].as<JsonArrayConst>();
    if (states.isNull()) {
        Serial.println("[Air] onDataReady: no 'states' array");
        return;
    }

    int count = 0;
    AircraftTarget buf[MAX_AIR_TARGETS];

    for (JsonArrayConst state : states) {
        if (count >= MAX_AIR_TARGETS) break;
        if (state.size() < 11) continue;

        // Skip if lat/lon are null
        if (state[6].isNull() || state[5].isNull()) continue;

        AircraftTarget& t = buf[count];
        t.lat       = state[6].as<float>();
        t.lon       = state[5].as<float>();
        t.heading   = state[10].isNull() ? 0.0f : state[10].as<float>();
        t.altitudeM = state[7].isNull()  ? 0.0f : state[7].as<float>();
        t.onGround  = state[8].as<bool>();
        const char* cs = state[1].as<const char*>();
        strlcpy(t.callsign, cs ? cs : "", sizeof(t.callsign));
        count++;
    }

    xSemaphoreTake(_mutex, portMAX_DELAY);
    memcpy(_targets, buf, count * sizeof(AircraftTarget));
    _targetCount = count;
    xSemaphoreGive(_mutex);

    Serial.printf("[Air] Updated: %d aircraft\n", count);
}
