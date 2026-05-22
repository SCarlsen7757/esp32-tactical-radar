#include "RenderEngine.h"
#include <cmath>
#include <cstdlib>

// ── Color helper macros ───────────────────────────────────────────────────────
#define _R8(c) (uint8_t)(((c) >> 16) & 0xFF)
#define _G8(c) (uint8_t)(((c) >>  8) & 0xFF)
#define _B8(c) (uint8_t)( (c)        & 0xFF)

// Angle convention: 0° = north (up), positive clockwise.
// Screen math: x = cx + r*sin(rad),  y = cy - r*cos(rad)
static const float DEG2RAD = M_PI / 180.0f;

// ── Visual style constants (tune here) ───────────────────────────────────────
static constexpr int   SWEEP_WIDTH        = 6;    // half-width of leading-edge wedge (px)
static constexpr int   SWEEP_PEAK_ALPHA   = 110;  // leading-edge brightness cap (0-255); ~43%
static constexpr int   BLIP_RADIUS_MIN    = 6;    // minimum blip fill radius (px)
static constexpr int   RING_THICKNESS     = 1;    // extra circles drawn per range ring
static constexpr int   TICK_LEN           = 16;   // bearing tick length inward from rim (px)
static constexpr int   TICK_WIDTH         = 3;    // bearing tick width (parallel lines, odd)
static constexpr int   TRAIL_DOT_R        = 3;    // trail step dot radius (px)
static constexpr int   LINE_HALF_WIDTH    = 1;    // half-width for crosshair/sweep lines (±px)
static constexpr int   TRAIL_DASH_START    = 6;    // px from centre before first dot (avoids clutter)
static constexpr int   TRAIL_DASH_STEP_MIN = 5;    // min dot spacing per radial (px)
static constexpr int   TRAIL_DASH_STEP_MAX = 10;   // max dot spacing per radial (px)
static constexpr int   TRAIL_DOT_SKIP_PROB = 25;   // % chance any individual dot is omitted
static constexpr float TRAIL_TAIL_MIN_FRAC = 0.5f; // tail-end lines reach this fraction of full radius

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

void RenderEngine::drawSweepLine(float angleDeg, uint32_t color,
                                  float fadeTrailDeg, int halfWidth) {
    auto& spr      = canvas();
    const int cx   = DISPLAY_CENTER_X;
    const int cy   = DISPLAY_CENTER_Y;
    const int r    = DISPLAY_RADIUS - 3;

    // halfWidth=-1 → use full thick LINE_HALF_WIDTH; 0 → single 1px line
    const int hw   = (halfWidth < 0) ? LINE_HALF_WIDTH : halfWidth;
    const int sw   = (halfWidth < 0) ? SWEEP_WIDTH : 2;  // leading wedge half-width
    // Dot radius for trail: 1px for thin mode, hw for thick mode
    const int dotR = (hw <= 0) ? 1 : hw;

    // Draw trail: uniform 60 angular steps, each rendered as a dotted radial line.
    // Dots add stippled texture to the fade without disturbing the sweep shape.
    const int STEPS = 60;
    for (int i = 0; i < STEPS; i++) {
        float t   = (float)i / STEPS;        // 0 = trail end, 1 = leading edge
        float a   = t * t * (SWEEP_PEAK_ALPHA / 255.0f);  // quadratic fade, capped at SWEEP_PEAK_ALPHA
        if (a < 0.03f) continue;   // skip steps too dim — lower threshold gives a longer visible tail

        float deg = angleDeg - fadeTrailDeg * (1.0f - t);
        float rad = deg * DEG2RAD;
        float s   = sinf(rad);
        float c   = cosf(rad);

        uint8_t R = (uint8_t)(_R8(color) * a);
        uint8_t G = (uint8_t)(_G8(color) * a);
        uint8_t B = (uint8_t)(_B8(color) * a);
        uint32_t col = spr.color888(R, G, B);

        // Taper radial length: tail steps are shorter, leading-edge steps reach full radius.
        // This breaks the perfect-triangle outline of the sweep wedge.
        int lineR = (int)(r * (TRAIL_TAIL_MIN_FRAC + (1.0f - TRAIL_TAIL_MIN_FRAC) * t));

        // Each radial gets its own random step size — different periodicities between
        // adjacent lines prevent comb-pattern alignment regardless of start offset.
        int step   = TRAIL_DASH_STEP_MIN + (rand() % (TRAIL_DASH_STEP_MAX - TRAIL_DASH_STEP_MIN + 1));
        int startR = TRAIL_DASH_START + (rand() % step);
        for (int rr = startR; rr <= lineR; rr += step) {
            if (rand() % 100 < TRAIL_DOT_SKIP_PROB) continue;  // random gap for organic texture
            int px = cx + (int)(rr * s);
            int py = cy - (int)(rr * c);
            spr.fillCircle(px, py, dotR, col);
        }
    }

    // Leading edge: solid line so the bright front stays crisp (not dotted)
    {
        float leadRad = angleDeg * DEG2RAD;
        float ls = sinf(leadRad);
        float lc = cosf(leadRad);
        float a  = SWEEP_PEAK_ALPHA / 255.0f;
        uint8_t R = (uint8_t)(_R8(color) * a);
        uint8_t G = (uint8_t)(_G8(color) * a);
        uint8_t B = (uint8_t)(_B8(color) * a);
        uint32_t col = spr.color888(R, G, B);
        int x2 = cx + (int)(r * ls);
        int y2 = cy - (int)(r * lc);
        if (hw == 0) {
            spr.drawLine(cx, cy, x2, y2, col);
        } else {
            for (int w = -hw; w <= hw; w++) {
                int ox = (int)roundf(w * lc);
                int oy = (int)roundf(w * ls);
                spr.drawLine(cx + ox, cy + oy, x2 + ox, y2 + oy, col);
            }
        }
    }

    // Bright filled wedge at the leading edge
    float leadRad = angleDeg * DEG2RAD;
    float ls = sinf(leadRad);
    float lc = cosf(leadRad);
    int   x2  = cx + (int)(r * ls);
    int   y2  = cy - (int)(r * lc);
    int   bx1 = x2 + (int)(sw * lc);
    int   by1 = y2 + (int)(sw * ls);
    int   bx2 = x2 - (int)(sw * lc);
    int   by2 = y2 - (int)(sw * ls);
    // Bright wedge at the leading edge, dimmed by SWEEP_PEAK_ALPHA for a phosphor feel
    float pa  = SWEEP_PEAK_ALPHA / 255.0f;
    spr.fillTriangle(cx, cy, bx1, by1, bx2, by2,
                     spr.color888(_R8(color)*pa, _G8(color)*pa, _B8(color)*pa));
}

void RenderEngine::drawBlip(int cx, int cy, int radius, uint32_t color, uint8_t alpha) {
    int r    = (radius < BLIP_RADIUS_MIN) ? BLIP_RADIUS_MIN : radius;
    float a  = alpha / 255.0f;
    uint8_t R = (uint8_t)(_R8(color) * a);
    uint8_t G = (uint8_t)(_G8(color) * a);
    uint8_t B = (uint8_t)(_B8(color) * a);
    canvas().fillCircle(cx, cy, r, canvas().color888(R, G, B));
}

void RenderEngine::drawGlow(int cx, int cy, uint32_t color, uint8_t intensity, int maxRadius) {
    auto& spr = canvas();
    for (int r = maxRadius; r >= 1; r--) {
        float t  = 1.0f - (float)r / maxRadius;  // 0 at rim, 1 at centre
        float a  = t * t * (intensity / 255.0f);
        uint8_t R = (uint8_t)(_R8(color) * a);
        uint8_t G = (uint8_t)(_G8(color) * a);
        uint8_t B = (uint8_t)(_B8(color) * a);
        spr.drawCircle(cx, cy, r, spr.color888(R, G, B));
    }
}

void RenderEngine::drawTrail(const int16_t* xs, const int16_t* ys, int count, uint32_t color) {
    if (count < 2) return;
    auto& spr = canvas();
    for (int i = 0; i < count; i++) {
        float a   = (float)(i + 1) / count;  // older points more transparent
        uint8_t R = (uint8_t)(_R8(color) * a);
        uint8_t G = (uint8_t)(_G8(color) * a);
        uint8_t B = (uint8_t)(_B8(color) * a);
        spr.fillCircle(xs[i], ys[i], TRAIL_DOT_R, spr.color888(R, G, B));
    }
}

void RenderEngine::drawRadarGrid(uint32_t color, int ringSpacing) {
    auto& spr      = canvas();
    const int cx   = DISPLAY_CENTER_X;
    const int cy   = DISPLAY_CENTER_Y;
    uint32_t c     = spr.color888(_R8(color), _G8(color), _B8(color));

    // Range rings — RING_THICKNESS extra circles per ring for bold look
    for (int r = ringSpacing; r < DISPLAY_RADIUS - 1; r += ringSpacing) {
        for (int t = 0; t <= RING_THICKNESS; t++) {
            spr.drawCircle(cx, cy, r + t, c);
        }
    }

    // Crosshair lines — LINE_HALF_WIDTH parallel lines each axis for bold look
    for (int w = -LINE_HALF_WIDTH; w <= LINE_HALF_WIDTH; w++) {
        spr.drawLine(cx + w, cy - DISPLAY_RADIUS + 2, cx + w, cy + DISPLAY_RADIUS - 2, c);
        spr.drawLine(cx - DISPLAY_RADIUS + 2, cy + w, cx + DISPLAY_RADIUS - 2, cy + w, c);
    }

    // Bearing ticks every 30° — drawn as TICK_WIDTH parallel lines
    const int outerR = DISPLAY_RADIUS - 3;
    const int innerR = outerR - TICK_LEN;
    for (int deg = 0; deg < 360; deg += 30) {
        float rad = deg * DEG2RAD;
        float sinA = sinf(rad);
        float cosA = cosf(rad);
        for (int w = -(TICK_WIDTH / 2); w <= (TICK_WIDTH / 2); w++) {
            int ox = (int)roundf(w * cosA);
            int oy = (int)roundf(w * sinA);
            spr.drawLine(cx + (int)(innerR * sinA) + ox,
                         cy - (int)(innerR * cosA) + oy,
                         cx + (int)(outerR * sinA) + ox,
                         cy - (int)(outerR * cosA) + oy, c);
        }
    }
}

void RenderEngine::drawRadarRing(uint32_t color) {
    auto& spr      = canvas();
    const int cx   = DISPLAY_CENTER_X;
    const int cy   = DISPLAY_CENTER_Y;
    // Eight concentric circles for a bold, chunky mechanical-bezel look
    uint32_t c1 = spr.color888(_R8(color),        _G8(color),        _B8(color));
    uint32_t c2 = spr.color888(_R8(color)*3/4,    _G8(color)*3/4,    _B8(color)*3/4);
    uint32_t c3 = spr.color888(_R8(color)/2,      _G8(color)/2,      _B8(color)/2);
    const int r = DISPLAY_RADIUS - 2;  // outermost safe pixel for 240px canvas
    spr.drawCircle(cx, cy, r + 0, c3);
    spr.drawCircle(cx, cy, r - 1, c2);
    spr.drawCircle(cx, cy, r - 2, c1);
    spr.drawCircle(cx, cy, r - 3, c1);
    spr.drawCircle(cx, cy, r - 4, c1);
    spr.drawCircle(cx, cy, r - 5, c1);
    spr.drawCircle(cx, cy, r - 6, c2);
    spr.drawCircle(cx, cy, r - 7, c3);
}

void RenderEngine::drawWifiOverlay(const char* ssid) {
    auto& spr      = canvas();
    const int cx   = DISPLAY_CENTER_X;
    const int cy   = DISPLAY_CENTER_Y;

    // Dark box centred in the disc.
    // Width 200px: at y±28 from centre the chord is ~229px, so 200px is safe.
    const int boxW = 200;
    const int boxH = 56;
    const int boxX = cx - boxW / 2;
    const int boxY = cy - boxH / 2;

    spr.fillRect(boxX, boxY, boxW, boxH, spr.color888(0x00, 0x00, 0x00));
    spr.drawRect(boxX,     boxY,     boxW,     boxH,     spr.color888(0xCC, 0x00, 0x00));
    spr.drawRect(boxX + 1, boxY + 1, boxW - 2, boxH - 2, spr.color888(0x88, 0x00, 0x00));

    spr.setTextDatum(lgfx::middle_center);

    spr.setTextSize(2);
    spr.setTextColor(spr.color888(0xFF, 0x44, 0x44));
    spr.drawString("No WiFi", cx, cy - 12);

    if (ssid && ssid[0] != '\0') {
        spr.setTextSize(1);
        spr.setTextColor(spr.color888(0xAA, 0xAA, 0xAA));
        spr.drawString(ssid, cx, cy + 12);
    }

    spr.setTextDatum(lgfx::top_left);
}

inline uint32_t RenderEngine::_blendColor(uint32_t rgb888, uint8_t alpha) const {
    float a = alpha / 255.0f;
    uint8_t R = (uint8_t)(_R8(rgb888) * a);
    uint8_t G = (uint8_t)(_G8(rgb888) * a);
    uint8_t B = (uint8_t)(_B8(rgb888) * a);
    return ((uint32_t)R << 16) | ((uint32_t)G << 8) | B;
}

