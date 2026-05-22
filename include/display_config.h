#pragma once

// ── Display resolution ──────────────────────────────────────────────────────
// Never use literal 240 in rendering code — always use these constants.
#define DISPLAY_WIDTH    240
#define DISPLAY_HEIGHT   240
#define DISPLAY_CENTER_X (DISPLAY_WIDTH  / 2)
#define DISPLAY_CENTER_Y (DISPLAY_HEIGHT / 2)
#define DISPLAY_RADIUS   (DISPLAY_WIDTH  / 2)

// GPIO that enables the onboard NS4168 speaker amplifier on the ESP32-S3-EYE.
// Must be pulled LOW immediately to prevent a loud boot beep caused by the
// amplifier floating-high and picking up I2S line noise during reset.
#define PIN_SPEAKER_PA_EN  46

// ── Fixed buffer sizes ───────────────────────────────────────────────────────
#define MAX_MODES            8
#define MAX_FETCHERS         8
#define MAX_AIR_TARGETS      32
#define MAX_MARINE_TARGETS   32
#define MAX_SATELLITES       20
#define MAX_WEATHER_POINTS   24
#define MAX_TRAIL_POINTS     8

// ── LovyanGFX display configuration ─────────────────────────────────────────
// One board is active per build environment (set via build_flags in platformio.ini).
// To swap targets: change build_flags, verify VERIFY-marked pin assignments below.
// All rendering code is shared — only this file changes between boards.

#include <LovyanGFX.hpp>

#if defined(BOARD_ESP32S3_EYE)
// ── ESP32-S3-EYE v2.2 (development) ─────────────────────────────────────────
// Driver: ST7789  |  Interface: SPI  |  Resolution: 240×240
// Pin assignments from Espressif ESP32-S3-EYE v2.2 BSP (esp-bsp/esp32_s3_eye).
class LGFX : public lgfx::LGFX_Device {
    lgfx::Panel_ST7789 _panel;
    lgfx::Bus_SPI      _bus;
    lgfx::Light_PWM    _light;
public:
    LGFX() {
        {
            auto cfg       = _bus.config();
            cfg.spi_host   = SPI2_HOST;
            cfg.spi_mode   = 0;
            cfg.freq_write = 40000000;
            cfg.freq_read  = 16000000;
            cfg.spi_3wire  = false;
            cfg.use_lock   = true;
            cfg.dma_channel= SPI_DMA_CH_AUTO;
            cfg.pin_sclk   = 21;
            cfg.pin_mosi   = 47;
            cfg.pin_miso   = -1;
            cfg.pin_dc     = 43;
            _bus.config(cfg);
            _panel.setBus(&_bus);
        }
        {
            auto cfg          = _panel.config();
            cfg.pin_cs        = 44;
            cfg.pin_rst       = -1;   // no reset pin on EYE — tied to power
            cfg.pin_busy      = -1;
            cfg.memory_width  = 240;
            cfg.memory_height = 240;
            cfg.panel_width   = 240;
            cfg.panel_height  = 240;
            cfg.offset_x      = 0;
            cfg.offset_y      = 0;
            cfg.offset_rotation = 0;
            cfg.readable      = false;
            cfg.invert        = true;  // ST7789 requires colour inversion
            cfg.rgb_order     = false;
            cfg.dlen_16bit    = false;
            cfg.bus_shared    = false;
            _panel.config(cfg);
        }
        {
            auto cfg      = _light.config();
            cfg.pin_bl    = 48;
            cfg.invert    = false;
            cfg.freq      = 44100;
            cfg.pwm_channel = 7;
            _light.config(cfg);
            _panel.setLight(&_light);
        }
        setPanel(&_panel);
    }
};

#elif defined(BOARD_FIREBEETLE2_ESP32S3)
// ── DFRobot FireBeetle 2 ESP32-S3 (production) ──────────────────────────────
// Driver: GC9A01  |  Interface: SPI  |  Resolution: 240×240 (round)
// VERIFY all pin numbers against your wiring / display breakout board.
class LGFX : public lgfx::LGFX_Device {
    lgfx::Panel_GC9A01 _panel;
    lgfx::Bus_SPI      _bus;
    lgfx::Light_PWM    _light;
public:
    LGFX() {
        {
            auto cfg       = _bus.config();
            cfg.spi_host   = SPI2_HOST;
            cfg.spi_mode   = 0;
            cfg.freq_write = 80000000;
            cfg.freq_read  = 16000000;
            cfg.spi_3wire  = false;
            cfg.use_lock   = true;
            cfg.dma_channel= SPI_DMA_CH_AUTO;
            cfg.pin_sclk   = 36;   // VERIFY
            cfg.pin_mosi   = 35;   // VERIFY
            cfg.pin_miso   = -1;
            cfg.pin_dc     = 38;   // VERIFY (D/C, RS)
            _bus.config(cfg);
            _panel.setBus(&_bus);
        }
        {
            auto cfg          = _panel.config();
            cfg.pin_cs        = 37;   // VERIFY
            cfg.pin_rst       = 39;   // VERIFY (or -1)
            cfg.pin_busy      = -1;
            cfg.memory_width  = 240;
            cfg.memory_height = 240;
            cfg.panel_width   = 240;
            cfg.panel_height  = 240;
            cfg.offset_x      = 0;
            cfg.offset_y      = 0;
            cfg.offset_rotation = 0;
            cfg.readable      = false;
            cfg.invert        = false;
            cfg.rgb_order     = false;
            cfg.dlen_16bit    = false;
            cfg.bus_shared    = false;
            _panel.config(cfg);
        }
        {
            auto cfg        = _light.config();
            cfg.pin_bl      = 40;   // VERIFY (or -1 if always-on via hardware)
            cfg.invert      = false;
            cfg.freq        = 44100;
            cfg.pwm_channel = 7;
            _light.config(cfg);
            _panel.setLight(&_light);
        }
        setPanel(&_panel);
    }
};

#else
#error "No board defined. Set -DBOARD_ESP32S3_EYE or -DBOARD_FIREBEETLE2_ESP32S3 in platformio.ini build_flags."
#endif
