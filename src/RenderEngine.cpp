#include "RenderEngine.h"
#include <cmath>

// ── Color helper macros ───────────────────────────────────────────────────────
#define _R(c) (uint8_t)(((c) >> 16) & 0xFF)
#define _G(c) (uint8_t)(((c) >>  8) & 0xFF)
#define _B(c) (uint8_t)( (c)        & 0xFF)

// Angle convention: 0° = north (up), positive clockwise.
// Screen math: x = cx + r*sin(rad),  y = cy - r*cos(rad)
static const float DEG2RAD = M_PI / 180.0f;

// ── Public ────────────────────────────────────────────────────────────────────

void RenderEngine::begin() {
    _display.init();
    _display.setRotation(0);
    _display.setBrightness(200);
    _display.fillScreen(TFT_BLACK);

    for (int i = 0; i < 2; i++) {
        _sprites[i].setPsram(true);  // allocate in PSRAM (requires BOARD_HAS_PSRAM build flag)
        _sprites[i].setColorDepth(16);
        if (!_sprites[i].createSprite(DISPLAY_WIDTH, DISPLAY_HEIGHT)) {
            Serial.printf("[Render] ERROR: sprite %d allocation failed (PSRAM available?)\n", i);
        }
    }
    Serial.printf("[Render] Ready — %dx%d, %d sprites\n",
                  DISPLAY_WIDTH, DISPLAY_HEIGHT, 2);
}

void RenderEngine::flip() {
    _sprites[_activeSprite].pushSprite(&_display, 0, 0);
    _activeSprite ^= 1;
}

LGFX_Sprite& RenderEngine::canvas() {
    return _sprites[_activeSprite];
}

// ── Shared primitives ─────────────────────────────────────────────────────────

void RenderEngine::drawSweepLine(float angleDeg, uint32_t color, float fadeTrailDeg) {
    auto& spr      = canvas();
    const int cx   = DISPLAY_CENTER_X;
    const int cy   = DISPLAY_CENTER_Y;
    const int r    = DISPLAY_RADIUS - 2;

    // Draw the trail in steps from oldest (dim) to newest (bright).
    const int STEPS = 40;
    for (int i = 0; i <= STEPS; i++) {
        float t   = (float)i / STEPS;          // 0 = trail end, 1 = leading edge
        float a   = t * t;                      // quadratic fade
        float deg = angleDeg - fadeTrailDeg * (1.0f - t);
        float rad = deg * DEG2RAD;

        uint8_t R = (uint8_t)(_R(color) * a);
        uint8_t G = (uint8_t)(_G(color) * a);
        uint8_t B = (uint8_t)(_B(color) * a);

        int x2 = cx + (int)(r * sinf(rad));
        int y2 = cy - (int)(r * cosf(rad));
        spr.drawLine(cx, cy, x2, y2, spr.color888(R, G, B));
    }
}

void RenderEngine::drawBlip(int cx, int cy, int radius, uint32_t color, uint8_t alpha) {
    float a  = alpha / 255.0f;
    uint8_t R = (uint8_t)(_R(color) * a);
    uint8_t G = (uint8_t)(_G(color) * a);
    uint8_t B = (uint8_t)(_B(color) * a);
    canvas().fillCircle(cx, cy, radius, canvas().color888(R, G, B));
}

void RenderEngine::drawGlow(int cx, int cy, uint32_t color, uint8_t intensity, int maxRadius) {
    auto& spr = canvas();
    for (int r = maxRadius; r >= 1; r--) {
        float t  = 1.0f - (float)r / maxRadius;  // 0 at rim, 1 at centre
        float a  = t * t * (intensity / 255.0f);
        uint8_t R = (uint8_t)(_R(color) * a);
        uint8_t G = (uint8_t)(_G(color) * a);
        uint8_t B = (uint8_t)(_B(color) * a);
        spr.drawCircle(cx, cy, r, spr.color888(R, G, B));
    }
}

void RenderEngine::drawTrail(const int16_t* xs, const int16_t* ys, int count, uint32_t color) {
    if (count < 2) return;
    auto& spr = canvas();
    for (int i = 1; i < count; i++) {
        float a   = (float)i / (count - 1);  // older segments are more transparent
        uint8_t R = (uint8_t)(_R(color) * a);
        uint8_t G = (uint8_t)(_G(color) * a);
        uint8_t B = (uint8_t)(_B(color) * a);
        spr.drawLine(xs[i-1], ys[i-1], xs[i], ys[i], spr.color888(R, G, B));
    }
}

void RenderEngine::drawRadarGrid(uint32_t color, int ringSpacing) {
    auto& spr      = canvas();
    uint32_t c     = spr.color888(_R(color), _G(color), _B(color));
    for (int r = ringSpacing; r <= DISPLAY_RADIUS; r += ringSpacing) {
        spr.drawCircle(DISPLAY_CENTER_X, DISPLAY_CENTER_Y, r, c);
    }
    spr.drawLine(DISPLAY_CENTER_X, DISPLAY_CENTER_Y - DISPLAY_RADIUS + 2,
                 DISPLAY_CENTER_X, DISPLAY_CENTER_Y + DISPLAY_RADIUS - 2, c);
    spr.drawLine(DISPLAY_CENTER_X - DISPLAY_RADIUS + 2, DISPLAY_CENTER_Y,
                 DISPLAY_CENTER_X + DISPLAY_RADIUS - 2, DISPLAY_CENTER_Y, c);
}

void RenderEngine::drawRadarRing(uint32_t color) {
    auto& spr = canvas();
    spr.drawCircle(DISPLAY_CENTER_X, DISPLAY_CENTER_Y, DISPLAY_RADIUS - 1,
                   spr.color888(_R(color), _G(color), _B(color)));
    spr.drawCircle(DISPLAY_CENTER_X, DISPLAY_CENTER_Y, DISPLAY_RADIUS - 2,
                   spr.color888(_R(color) / 2, _G(color) / 2, _B(color) / 2));
}

inline uint32_t RenderEngine::_blendColor(uint32_t rgb888, uint8_t alpha) const {
    float a = alpha / 255.0f;
    uint8_t R = (uint8_t)(_R(rgb888) * a);
    uint8_t G = (uint8_t)(_G(rgb888) * a);
    uint8_t B = (uint8_t)(_B(rgb888) * a);
    return ((uint32_t)R << 16) | ((uint32_t)G << 8) | B;
}
