/*
    Copyright 2026 Benjamin Vedder	benjamin@vedder.se

    This file is part of VESC Tool.

    VESC Tool is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    VESC Tool is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program.  If not, see <http://www.gnu.org/licenses/>.
    */

// Dash35S: 480x320 with 16 bits per pixel. The evaluator converts the images to one of three slots in the external
// memory, and the other core copies them to the frame buffer and sends them to the display.

#define RENDER_SLOTS 3
#define DISPLAY_PIXELS (320 * 480)

static uint16_t job_pixels[RENDER_SLOTS][DISPLAY_PIXELS] BIG __attribute__((aligned(128)));
static lbm_mutex_t display_mutex;

static void d35s_command(uint8_t cmd, const uint8_t *args, int argn) {
    hc3(H_PANEL, cmd, args, argn);
}

static uint16_t d35s_color(uint32_t color) {
    uint16_t pixel = (uint16_t)(((color >> 8) & 0xf800) | ((color >> 5) & 0x07e0) | ((color >> 3) & 0x001f));
    return __builtin_bswap16(pixel);
}

static void d35s_rgb888(const uint8_t *data, uint16_t *pixels, unsigned count) {
    for (unsigned i = 0; i < count; i++) {
        uint16_t pixel = (uint16_t)(((data[3 * i] & 0xf8) << 8) | ((data[3 * i + 1] & 0xfc) << 3) | (data[3 * i + 2] >> 3));
        pixels[i] = __builtin_bswap16(pixel);
    }
}

static void d35s_rgb332(const uint8_t *data, uint16_t *pixels, unsigned count) {
    for (unsigned i = 0; i < count; i++) {
        unsigned r = data[i] >> 5;
        unsigned g = (data[i] >> 2) & 7;
        unsigned b = data[i] & 3;
        r = (r << 2) | (r >> 1);
        g = (g << 3) | g;
        b = b ? 2 * b + 1 : 0;
        b = (b << 2) | (b >> 1);
        uint16_t pixel = (uint16_t)((r << 11) | (g << 5) | b);
        pixels[i] = __builtin_bswap16(pixel);
    }
}

static void d35s_indexed(image_buffer_t *img, color_t *colors, unsigned row, uint16_t *pixels) {
    unsigned bits = img->fmt;
    unsigned mask = (1u << bits) - 1;
    size_t first = row * img->width;

    for (unsigned x = 0; x < img->width; x++) {
        size_t bit = (first + x) * bits;
        unsigned index = (img->data[bit >> 3] >> (8 - bits - (bit & 7))) & mask;
        uint32_t color = COLOR_TO_RGB888(colors[index], x, row);
        pixels[x] = d35s_color(color);
    }
}

static bool d35s_render(image_buffer_t *img, uint16_t x, uint16_t y, color_t *colors) {
    if (!img || !img->data || !img->width || !img->height ||
            (!indexed(img) && img->fmt != rgb332 && img->fmt != rgb565 && img->fmt != rgb888) ||
            (indexed(img) && !colors)) {
        return false;
    }

    lbm_mutex_lock(&display_mutex);
    if (x + img->width > display_width || y + img->height > display_height) {
        lbm_mutex_unlock(&display_mutex);
        return false;
    }

    uint32_t slot = hc0(H_JOB_GET);
    if (img->fmt == rgb565) {
        memcpy(job_pixels[slot], img->data, (size_t)img->width * img->height * 2);
    } else {
        for (unsigned row = 0; row < img->height; row++) {
            size_t first = (size_t)row * img->width;
            uint16_t *pixels = job_pixels[slot] + first;
            switch (img->fmt) {
            case rgb888: d35s_rgb888(img->data + first * 3, pixels, img->width); break;
            case rgb332: d35s_rgb332(img->data + first, pixels, img->width); break;
            default: d35s_indexed(img, colors, row, pixels); break;
            }
        }
    }
    hc6(H_JOB, slot, (uint32_t)x << 16 | y, (uint32_t)img->width << 16 | img->height, 0, U(job_pixels[slot]), 0);
    lbm_mutex_unlock(&display_mutex);
    return true;
}

static void d35s_clear(uint32_t color) {
    lbm_mutex_lock(&display_mutex);
    uint32_t slot = hc0(H_JOB_GET);
    hc6(H_JOB, slot, 0, (uint32_t)display_width << 16 | display_height, 1, d35s_color(color), 0);
    lbm_mutex_unlock(&display_mutex);
}

static void d35s_orient(int orientation) {
    static const uint8_t modes[] = {0x48, 0xE8, 0x88, 0x28};
    d35s_command(0x36, &modes[orientation], 1);
    display_size(orientation & 1 ? 480 : 320, orientation & 1 ? 320 : 480);
}

static void d35s_reset(void) {
    lbm_mutex_lock(&display_mutex);
    hc0(H_JOB_SYNC);
    hc3(H_PANEL, 0x01, NULL, 0);
    delay_ms(130);
    d35s_command(0x11, NULL, 0);
    delay_ms(100);
    uint8_t format = 0x05;
    d35s_command(0x3A, &format, 1);
    d35s_orient(display_width >= display_height ? 3 : 0);
    d35s_command(0x21, NULL, 0);
    hc6(H_JOB, hc0(H_JOB_GET), 0, (uint32_t)display_width << 16 | display_height, 1, 0, 0);
    hc0(H_JOB_SYNC);
    d35s_command(0x29, NULL, 0);
    lbm_mutex_unlock(&display_mutex);
}

static lbm_value d35s_set_bl(lbm_value *args, lbm_uint argn) {
    LBM_CHECK_ARGN_NUMBER(1);
    float percent = lbm_dec_as_float(args[0]);
    if (!(percent >= 0.0f && percent <= 100.0f)) {
        return ENC_SYM_EERROR;
    }
    h_set(NULL, "backlight", -1, percent / 100.0f);
    return ENC_SYM_TRUE;
}

static lbm_value d35s_orientation(lbm_value *args, lbm_uint argn) {
    LBM_CHECK_ARGN_NUMBER(1);
    if (lbm_dec_as_u32(args[0]) > 3) {
        return ENC_SYM_EERROR;
    }
    lbm_mutex_lock(&display_mutex);
    hc0(H_JOB_SYNC);
    d35s_orient((int)lbm_dec_as_u32(args[0]));
    lbm_mutex_unlock(&display_mutex);
    return ENC_SYM_TRUE;
}

static lbm_value d35s_cmd(lbm_value *args, lbm_uint argn) {
    LBM_CHECK_NUMBER_ALL();
    lbm_mutex_lock(&display_mutex);
    hc0(H_JOB_SYNC);
    bool ok = panel_cmd_ext(args, argn, 16, d35s_command);
    lbm_mutex_unlock(&display_mutex);
    return ok ? ENC_SYM_TRUE : ENC_SYM_EERROR;
}

static lbm_value d35s_btn_pull_en(lbm_value *args, lbm_uint argn) {
    LBM_CHECK_ARGN(1);
    h_set(NULL, "btn-pull", -1, lbm_is_symbol_nil(args[0]) ? 0.0 : 1.0);
    return ENC_SYM_TRUE;
}

static lbm_value d35s_btn_read(lbm_value *args, lbm_uint argn) {
    LBM_CHECK_ARGN(0);
    float v0 = (float)h_get(NULL, "adc-volts", 0);
    float v1 = (float)h_get(NULL, "adc-volts", 1);
    return lbm_heap_allocate_list_init(2, lbm_enc_float(v0), lbm_enc_float(v1));
}

// The maps are not simulated, which is like a display without a map on its card
static lbm_value nav_nil(lbm_value *args, lbm_uint argn) {
    (void)args; (void)argn;
    return ENC_SYM_NIL;
}

static void dash35s_load(bool main_found) {
    if (!main_found) {
        lbm_add_extension("nav-open", nav_nil);
        lbm_add_extension("nav-close", vx_true);
        lbm_add_extension("nav-render-async", nav_nil);
        lbm_add_extension("nav-render-ready", nav_nil);
    }

    lbm_mutex_init(&display_mutex);
    display_size_restore();
    if (display_width == 0) {
        display_size(480, 320);
    }
    lbm_display_extensions_set_callbacks(d35s_render, d35s_clear, d35s_reset);
    if (main_found) {
        return;
    }
    lbm_add_extension("disp-set-bl", d35s_set_bl);
    lbm_add_extension("disp-orientation", d35s_orientation);
    lbm_add_extension("disp-cmd", d35s_cmd);
    lbm_add_extension("btn-pull-en", d35s_btn_pull_en);
    lbm_add_extension("btn-read", d35s_btn_read);
}
