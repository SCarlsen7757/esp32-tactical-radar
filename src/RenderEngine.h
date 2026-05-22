#pragma once

#include "display_config.h"
#include <LovyanGFX.hpp>

class RenderEngine {
public:
    // Initialises the display and allocates double-buffered PSRAM sprites.
    void begin();

    // Pushes the back-buffer to the display and swaps buffers.
    // Called once per frame at the end of draw().
    void flip();

    // Returns the current back-buffer sprite. Modes draw into this.
    // At the start of every draw() call the mode must clear this canvas.
    LGFX_Sprite& canvas();

    int width()  const { return DISPLAY_WIDTH;  }
    int height() const { return DISPLAY_HEIGHT; }

    // ── Shared rendering primitives ───────────────────────────────────────
    // All coordinates are in sprite (pixel) space.
    // Angles: 0° = north (up), positive = clockwise, matching compass convention.
    // Colors: 0xRRGGBB 24-bit; internally converted to the sprite's color depth.

    // Rotating sweep line with a fading angular trail.
    // fadeTrailDeg: how many degrees behind the sweep the trail extends.
    // halfWidth: -1 = use LINE_HALF_WIDTH constant (thick, default);
    //             0 = single 1px line (thin, used by WeatherMode).
    void drawSweepLine(float angleDeg, uint32_t color,
                       float fadeTrailDeg = 80.0f, int halfWidth = -1);

    // Filled circle blip with alpha dimming (0 = transparent, 255 = full).
    void drawBlip(int cx, int cy, int radius, uint32_t color, uint8_t alpha = 255);

    // Soft glow ring (layered circles) around a point.
    void drawGlow(int cx, int cy, uint32_t color, uint8_t intensity, int maxRadius = 10);

    // Fading polyline trail (older points are more transparent).
    void drawTrail(const int16_t* xs, const int16_t* ys, int count, uint32_t color);

    // Radar grid: concentric range rings + cross-hair + bearing ticks.
    void drawRadarGrid(uint32_t color, int ringSpacing = 30);

    // Thick ring overlay at the radar boundary (chunky bezel effect).
    void drawRadarRing(uint32_t color);

    // WiFi status overlay drawn over the radar when not connected.
    // ssid: the configured network name (may be empty/null).
    void drawWifiOverlay(const char* ssid);

private:
    LGFX        _display;
    LGFX_Sprite _sprites[2];
    int         _activeSprite = 0;

    // Convert 0xRRGGBB + alpha to a native sprite color.
    inline uint32_t _blendColor(uint32_t rgb888, uint8_t alpha) const;
};
