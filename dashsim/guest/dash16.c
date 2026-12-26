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

// Dash16: 172x320 visible pixels with 16 bits per pixel, over SPI at 40 MHz with three buffers. The loops are the
// ones of the firmware, as they decide how long drawing takes.

#define SPI_BUFFER 1024
#define SPI_BUFFERS 3

static uint8_t spi_buffers[SPI_BUFFERS][SPI_BUFFER];
static int spi_pos[SPI_BUFFERS];
static int spi_active;
static uint8_t *spi_pointer;
static int *spi_pos_pointer;

static void spi_select(int active) {
    spi_active = active;
    spi_pointer = spi_buffers[active];
    spi_pos_pointer = &spi_pos[active];
}

__attribute__((noinline)) static void spi_swap(void) {
    hc3(H_PANEL_DATA, spi_pointer, *spi_pos_pointer, 0);
    *spi_pos_pointer = 0;
    spi_select((spi_active + 1) % SPI_BUFFERS);
}

static inline void spi_write(uint8_t byte) {
    if (*spi_pos_pointer == SPI_BUFFER) {
        spi_swap();
    }
    spi_pointer[(*spi_pos_pointer)++] = byte;
}

static void d16_command(uint8_t cmd, const uint8_t *args, int argn) {
    hc3(H_PANEL, cmd, args, argn);
}

static void d16_stream_start(void) {
    d16_command(0x2C, NULL, 0);
    memset(spi_pos, 0, sizeof(spi_pos));
    spi_select(0);
}

static void d16_stream_finish(void) {
    hc3(H_PANEL_DATA, spi_pointer, *spi_pos_pointer, 1);
}

static uint16_t d16_color(uint32_t rgb) {
    uint8_t b = (uint8_t)rgb;
    uint8_t g = (uint8_t)(rgb >> 8);
    uint8_t r = (uint8_t)(rgb >> 16);
    r >>= 3;
    g >>= 2;
    b >>= 3;
    uint8_t high = (uint8_t)((r << 3) | (g >> 3));
    uint8_t low = (uint8_t)((g << 5) | b);
    return (uint16_t)(high | ((uint16_t)low << 8));
}

#define SPI_COLOR(rgb) { uint16_t c = d16_color(rgb); spi_write((uint8_t)c); spi_write((uint8_t)(c >> 8)); }

static void d16_indexed2(image_buffer_t *img, color_t *colors) {
    d16_stream_start();
    uint8_t *data = img->data;
    int num_pix = img->width * img->height;
    for (int i = 0; i < num_pix; i++) {
        int byte = i >> 3;
        int bit = 7 - (i & 0x7);
        int color_ind = (data[byte] & (1 << bit)) >> bit;
        SPI_COLOR(COLOR_TO_RGB888(colors[color_ind], i % img->width, i / img->width));
    }
    d16_stream_finish();
}

static void d16_indexed4(image_buffer_t *img, color_t *colors) {
    d16_stream_start();
    uint8_t *data = img->data;
    int num_pix = img->width * img->height;
    for (int i = 0; i < num_pix; i++) {
        int byte = i >> 2;
        int bit = (3 - (i & 0x03)) * 2;
        int color_ind = (data[byte] & (0x03 << bit)) >> bit;
        SPI_COLOR(COLOR_TO_RGB888(colors[color_ind], i % img->width, i / img->width));
    }
    d16_stream_finish();
}

static void d16_indexed16(image_buffer_t *img, color_t *colors) {
    d16_stream_start();
    uint8_t *data = img->data;
    int num_pix = img->width * img->height;
    for (int i = 0; i < num_pix; i++) {
        int byte = i >> 1;
        int bit = (1 - (i & 0x01)) * 4;
        int color_ind = (data[byte] & (0x0F << bit)) >> bit;
        SPI_COLOR(COLOR_TO_RGB888(colors[color_ind], i % img->width, i / img->width));
    }
    d16_stream_finish();
}

static void d16_rgb332(uint8_t *data, uint32_t num_pix) {
    d16_stream_start();
    for (uint32_t i = 0; i < num_pix; i++) {
        uint8_t pix = data[i];
        uint32_t r = (uint32_t)((pix >> 5) & 0x7);
        uint32_t g = (uint32_t)((pix >> 2) & 0x7);
        uint32_t b = (uint32_t)(pix & 0x3);
        SPI_COLOR(r << (16 + 5) | g << (8 + 5) | b << 6);
    }
    d16_stream_finish();
}

static void d16_rgb565(uint8_t *data, uint32_t num_pix) {
    d16_stream_start();
    for (uint32_t i = 0; i < num_pix; i++) {
        uint16_t pix = (uint16_t)((((uint16_t)data[2 * i]) << 8) | ((uint16_t)data[2 * i + 1]));
        uint32_t r = (uint32_t)(pix >> 11);
        uint32_t g = (uint32_t)((pix >> 5) & 0x3F);
        uint32_t b = (uint32_t)(pix & 0x1F);
        SPI_COLOR(r << (16 + 3) | g << (8 + 2) | b << 3);
    }
    d16_stream_finish();
}

static void d16_rgb888(uint8_t *data, uint32_t num_pix) {
    d16_stream_start();
    for (uint32_t i = 0; i < num_pix; i++) {
        uint32_t r = data[3 * i];
        uint32_t g = data[3 * i + 1];
        uint32_t b = data[3 * i + 2];
        SPI_COLOR(r << 16 | g << 8 | b);
    }
    d16_stream_finish();
}

static bool d16_render(image_buffer_t *img, uint16_t x, uint16_t y, color_t *colors) {
    if (x + img->width > display_width || y + img->height > display_height) {
        return false;
    }
    panel_window(x, y, img->width, img->height, d16_command);
    if (indexed(img) && !colors) {
        return false;
    }

    uint32_t num_pix = img->width * img->height;
    switch (img->fmt) {
    case indexed2: d16_indexed2(img, colors); break;
    case indexed4: d16_indexed4(img, colors); break;
    case indexed16: d16_indexed16(img, colors); break;
    case rgb332: d16_rgb332(img->data, num_pix); break;
    case rgb565: d16_rgb565(img->data, num_pix); break;
    case rgb888: d16_rgb888(img->data, num_pix); break;
    default: break;
    }
    return true;
}

static void d16_clear(uint32_t color) {
    uint16_t c = d16_color(color);
    panel_window(0, 0, display_width, display_height, d16_command);
    d16_stream_start();
    for (int i = 0; i < display_width * display_height; i++) {
        spi_write((uint8_t)c);
        spi_write((uint8_t)(c >> 8));
    }
    d16_stream_finish();
}

static void d16_orient(int orientation) {
    static const uint8_t modes[] = {0x00, 0x60, 0xC0, 0xA0};
    d16_command(0x36, &modes[orientation], 1);
    display_size(orientation & 1 ? 320 : 240, orientation & 1 ? 240 : 320);
}

static void d16_reset(void) {
    hc3(H_PANEL, 0x01, NULL, 0);
    delay_ms(125);
    d16_orient(1);
    uint8_t format = 0x55;
    d16_command(0x3A, &format, 1);
    d16_command(0x21, NULL, 0);
    d16_command(0x11, NULL, 0);
    delay_ms(120);
    d16_command(0x29, NULL, 0);
    delay_ms(120);
    d16_clear(0);
}

static lbm_value d16_cmd(lbm_value *args, lbm_uint argn) {
    LBM_CHECK_NUMBER_ALL();
    return panel_cmd_ext(args, argn, 12, d16_command) ? ENC_SYM_TRUE : ENC_SYM_TERROR;
}

static lbm_value d16_orientation(lbm_value *args, lbm_uint argn) {
    LBM_CHECK_ARGN_NUMBER(1);
    if (lbm_dec_as_u32(args[0]) > 3) {
        return ENC_SYM_EERROR;
    }
    d16_orient((int)lbm_dec_as_u32(args[0]));
    return ENC_SYM_TRUE;
}

static lbm_value d16_init(lbm_value *args, lbm_uint argn) {
    (void)args; (void)argn;
    lbm_add_extension("ext-disp-cmd", d16_cmd);
    lbm_add_extension("ext-disp-orientation", d16_orientation);
    lbm_display_extensions_set_callbacks(d16_render, d16_clear, d16_reset);
    d16_reset();
    return ENC_SYM_TRUE;
}

static lbm_value d16_bt1(lbm_value *args, lbm_uint argn) {
    (void)args; (void)argn;
    return h_get(NULL, "button", 0) > 0.5 ? ENC_SYM_TRUE : ENC_SYM_NIL;
}

static lbm_value d16_bt2(lbm_value *args, lbm_uint argn) {
    (void)args; (void)argn;
    return h_get(NULL, "button", 1) > 0.5 ? ENC_SYM_TRUE : ENC_SYM_NIL;
}

static void dash16_load(bool main_found) {
    display_size_restore();
    if (main_found) {
        return;
    }
    lbm_add_extension("disp-init", d16_init);
    lbm_add_extension("bt1-pressed", d16_bt1);
    lbm_add_extension("bt2-pressed", d16_bt2);
}
