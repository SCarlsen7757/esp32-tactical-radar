#include "MarineMode.h"
#include "../RenderEngine.h"
#include <cmath>
#include <cstring>

static constexpr float EARTH_R_KM = 6371.0f;
static constexpr float DEG2RAD    = M_PI / 180.0f;

MarineMode::MarineMode(float lat, float lon, const char* username)
    : _lat(lat), _lon(lon), _hasCredentials(username && username[0] != '\0') {
    _mutex = xSemaphoreCreateMutex();
    if (!_hasCredentials) {
        Serial.println("[Marine] No AISHub username — mode disabled");
    }
}

MarineMode::~MarineMode() {
    if (_mutex) vSemaphoreDelete(_mutex);
}

void MarineMode::buildUrl(float lat, float lon, const char* username,
                           char* buf, size_t len) {
    // AISHub JSON API — 2° bounding box.
    snprintf(buf, len,
        "http://data.aishub.net/ws.php"
        "?username=%s&format=1&output=json&compress=0"
        "&latmin=%.4f&latmax=%.4f&lonmin=%.4f&lonmax=%.4f",
        username,
        lat - 1.0f, lat + 1.0f,
        lon - 1.0f, lon + 1.0f);
}

void MarineMode::begin() {
    _sweepAngle   = 0.0f;
    _lastUpdateMs = 0;
    Serial.println("[Marine] begin()");
}

void MarineMode::update(unsigned long nowMs) {
    if (_lastUpdateMs > 0) {
        float dtSec  = (nowMs - _lastUpdateMs) / 1000.0f;
        _sweepAngle += 36.0f * dtSec;
        if (_sweepAngle >= 360.0f) _sweepAngle -= 360.0f;
    }
    _lastUpdateMs = nowMs;
}

void MarineMode::draw(RenderEngine& gfx) {
    auto& spr = gfx.canvas();
    spr.fillScreen(spr.color888(
        (COLOR_BG >> 16) & 0xFF, (COLOR_BG >> 8) & 0xFF, COLOR_BG & 0xFF));

    gfx.drawRadarGrid(COLOR_GRID);
    _drawTargets(gfx);
    gfx.drawSweepLine(_sweepAngle, COLOR_PRIMARY, 120.0f);
    gfx.drawRadarRing(COLOR_DIM);
}

void MarineMode::_drawTargets(RenderEngine& gfx) {
    if (xSemaphoreTake(_mutex, 0) != pdTRUE) return;

    int          count = _targetCount;
    MarineTarget local[MAX_MARINE_TARGETS];
    memcpy(local, _targets, count * sizeof(MarineTarget));

    xSemaphoreGive(_mutex);

    auto& spr = gfx.canvas();

    for (int i = 0; i < count; i++) {
        const MarineTarget& t = local[i];

        int px, py;
        _latLonToPixel(t.lat, t.lon, px, py);

        if (px < 2 || px >= DISPLAY_WIDTH - 2 || py < 2 || py >= DISPLAY_HEIGHT - 2) continue;

        uint32_t col = _categoryColor(t.category);

        // Speed over ground: faster ships get a bigger blip.
        int blipR = 2 + (int)(t.sogKnots / 15.0f);
        if (blipR > 5) blipR = 5;

        gfx.drawBlip(px, py, blipR, col, 220);
        gfx.drawGlow(px, py, col, 100, 4);

        // Heading indicator
        if (t.heading > 0.0f) {
            float rad = t.heading * DEG2RAD;
            int   x2  = px + (int)(8.0f * sinf(rad));
            int   y2  = py - (int)(8.0f * cosf(rad));
            spr.drawLine(px, py, x2, y2,
                         spr.color888((col>>16)&0xFF, (col>>8)&0xFF, col&0xFF));
        }
    }
}

void MarineMode::_latLonToPixel(float tLat, float tLon, int& px, int& py) const {
    float cosLat = cosf(_lat * DEG2RAD);
    float dxKm   = (tLon - _lon) * DEG2RAD * EARTH_R_KM * cosLat;
    float dyKm   = (tLat - _lat) * DEG2RAD * EARTH_R_KM;

    float scale = (float)DISPLAY_RADIUS / RADAR_RANGE_KM;
    px = DISPLAY_CENTER_X + (int)(dxKm * scale);
    py = DISPLAY_CENTER_Y - (int)(dyKm * scale);
}

uint32_t MarineMode::_categoryColor(VesselCategory cat) const {
    switch (cat) {
        case VesselCategory::Cargo:     return 0xFFAA00;  // amber
        case VesselCategory::Tanker:    return 0xFF4400;  // red-orange
        case VesselCategory::Passenger: return 0xFFDD44;  // yellow
        case VesselCategory::HighSpeed: return 0x88FFFF;  // cyan
        case VesselCategory::Fishing:   return 0x00CC55;  // green
        default:                        return 0xAAAAAA;  // grey
    }
}

VesselCategory MarineMode::_classifyType(int shipType) {
    if (shipType >= 60 && shipType <= 69) return VesselCategory::Passenger;
    if (shipType >= 70 && shipType <= 79) return VesselCategory::Cargo;
    if (shipType >= 80 && shipType <= 89) return VesselCategory::Tanker;
    if (shipType >= 40 && shipType <= 49) return VesselCategory::HighSpeed;
    if (shipType >= 30 && shipType <= 39) return VesselCategory::Fishing;
    if (shipType == 0)                    return VesselCategory::Unknown;
    return VesselCategory::Other;
}

void MarineMode::onDataReady(const JsonDocument& doc) {
    // AISHub format=1 response: [ {metadata}, [ {vessel}, ... ] ]
    // Element 0 is metadata, element 1 is the vessel array.
    if (!doc.is<JsonArrayConst>() || doc.as<JsonArrayConst>().size() < 2) {
        Serial.println("[Marine] onDataReady: unexpected response format");
        return;
    }

    JsonArrayConst vessels = doc[1].as<JsonArrayConst>();
    if (vessels.isNull()) {
        Serial.println("[Marine] onDataReady: no vessel array");
        return;
    }

    int          count = 0;
    MarineTarget buf[MAX_MARINE_TARGETS];

    for (JsonObjectConst v : vessels) {
        if (count >= MAX_MARINE_TARGETS) break;

        MarineTarget& t = buf[count];
        t.lat      = v["LATITUDE"].as<float>();
        t.lon      = v["LONGITUDE"].as<float>();
        t.heading  = v["HEADING"].as<float>();
        t.sogKnots = v["SOG"].as<float>();
        t.category = _classifyType(v["TYPE"].as<int>());
        const char* nm = v["NAME"].as<const char*>();
        strlcpy(t.name, nm ? nm : "", sizeof(t.name));
        count++;
    }

    xSemaphoreTake(_mutex, portMAX_DELAY);
    memcpy(_targets, buf, count * sizeof(MarineTarget));
    _targetCount = count;
    xSemaphoreGive(_mutex);

    Serial.printf("[Marine] Updated: %d vessels\n", count);
}
