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

// Dash35B: 480x320 with 18 bits per pixel, on an 8-bit bus that the CPU drives. The control lines are on an I/O
// expander. The loops are the ones of the firmware, as they decide how long drawing takes.

// The bus with the write line in bit 0
#define BUS(x) asm volatile("csrw 0x805, %0" : : "r"(x))
#define BUS_BYTE(x) bus_data = (x) & 0xFC; BUS(bus_data); BUS(bus_data); bus_data |= 1; BUS(bus_data)
#define BUS_COLOR(c) BUS_BYTE((c) >> 16); BUS_BYTE((c) >> 8); BUS_BYTE(c)

static void d35b_command_start(uint8_t cmd) {
    hc1(H_BUS, 3);
    hc3(H_PANEL, cmd, NULL, 0);
    hc1(H_BUS, 3);
}

static void d35b_command(uint8_t cmd, const uint8_t *args, int argn) {
    d35b_command_start(cmd);
    hc3(H_PANEL, 0x100, args, argn);
    hc1(H_BUS, 3);
}

#define BLAST_START() \
    d35b_command_start(0x2C); \
    hc0(H_PIN_SETUP); \
    uint32_t bus_data = 1; \
    BUS(bus_data)

static void d35b_indexed2(image_buffer_t *img, color_t *colors) {
    BLAST_START();
    uint8_t *data = img->data;
    int num_pix = img->width * img->height;
    for (int i = 0; i < num_pix; i++) {
        int byte = i >> 3;
        int bit = 7 - (i & 0x7);
        int color_ind = (data[byte] & (1 << bit)) >> bit;
        uint32_t color = COLOR_TO_RGB888(colors[color_ind], i % img->width, i / img->width);
        BUS_COLOR(color);
    }
    hc0(H_PIN_SETUP);
}

static void d35b_indexed4(image_buffer_t *img, color_t *colors) {
    BLAST_START();
    uint8_t *data = img->data;
    int num_pix = img->width * img->height;
    for (int i = 0; i < num_pix; i++) {
        int byte = i >> 2;
        int bit = (3 - (i & 0x03)) * 2;
        int color_ind = (data[byte] & (0x03 << bit)) >> bit;
        uint32_t color = COLOR_TO_RGB888(colors[color_ind], i % img->width, i / img->width);
        BUS_COLOR(color);
    }
    hc0(H_PIN_SETUP);
}

static void d35b_indexed16(image_buffer_t *img, color_t *colors) {
    BLAST_START();
    uint8_t *data = img->data;
    int num_pix = img->width * img->height;
    for (int i = 0; i < num_pix; i++) {
        int byte = i >> 1;
        int bit = (1 - (i & 0x01)) * 4;
        int color_ind = (data[byte] & (0x0F << bit)) >> bit;
        uint32_t color = COLOR_TO_RGB888(colors[color_ind], i % img->width, i / img->width);
        BUS_COLOR(color);
    }
    hc0(H_PIN_SETUP);
}

// The colors of rgb332 and rgb565 are not scaled up, so these images are almost black as on the display
static void d35b_rgb332(uint8_t *data, uint32_t num_pix) {
    BLAST_START();
    for (uint32_t i = 0; i < num_pix; i++) {
        uint8_t pix = data[i];
        uint32_t r = (uint32_t)((pix >> 5) & 0x7);
        uint32_t g = (uint32_t)((pix >> 2) & 0x7);
        uint32_t b = (uint32_t)(pix & 0x3);
        BUS_BYTE(r);
        BUS_BYTE(g);
        BUS_BYTE(b);
    }
    hc0(H_PIN_SETUP);
}

static void d35b_rgb565(uint8_t *data, uint32_t num_pix) {
    BLAST_START();
    for (uint32_t i = 0; i < num_pix; i++) {
        uint16_t pix = (uint16_t)((((uint16_t)data[2 * i]) << 8) | ((uint16_t)data[2 * i + 1]));
        uint32_t r = (uint32_t)(pix >> 11);
        uint32_t g = (uint32_t)((pix >> 5) & 0x3F);
        uint32_t b = (uint32_t)(pix & 0x1F);
        BUS_BYTE(r);
        BUS_BYTE(g);
        BUS_BYTE(b);
    }
    hc0(H_PIN_SETUP);
}

static void d35b_rgb888(uint8_t *data, uint32_t num_pix) {
    BLAST_START();
    for (uint32_t i = 0; i < num_pix; i++) {
        uint32_t r = data[3 * i];
        uint32_t g = data[3 * i + 1];
        uint32_t b = data[3 * i + 2];
        BUS_BYTE(r);
        BUS_BYTE(g);
        BUS_BYTE(b);
    }
    hc0(H_PIN_SETUP);
}

static bool d35b_render(image_buffer_t *img, uint16_t x, uint16_t y, color_t *colors) {
    if (x + img->width > display_width || y + img->height > display_height) {
        return false;
    }
    panel_window(x, y, img->width, img->height, d35b_command);
    if (indexed(img) && !colors) {
        return false;
    }

    uint32_t num_pix = img->width * img->height;
    switch (img->fmt) {
    case indexed2: d35b_indexed2(img, colors); break;
    case indexed4: d35b_indexed4(img, colors); break;
    case indexed16: d35b_indexed16(img, colors); break;
    case rgb332: d35b_rgb332(img->data, num_pix); break;
    case rgb565: d35b_rgb565(img->data, num_pix); break;
    case rgb888: d35b_rgb888(img->data, num_pix); break;
    default: break;
    }
    hc1(H_BUS, 3);
    return true;
}

static void d35b_clear(uint32_t color) {
    panel_window(0, 0, display_width, display_height, d35b_command);
    BLAST_START();
    for (int i = 0; i < display_width * display_height; i++) {
        BUS_COLOR(color);
    }
    hc0(H_PIN_SETUP);
    hc1(H_BUS, 3);
}

static void d35b_orient(int orientation) {
    static const uint8_t modes[] = {0x48, 0xE8, 0x88, 0x28};
    d35b_command(0x36, &modes[orientation], 1);
    display_size(orientation & 1 ? 480 : 320, orientation & 1 ? 320 : 480);
}

static void d35b_reset(void) {
    delay_ms(100);
    hc3(H_PANEL, 0x01, NULL, 0);
    delay_ms(220);
    d35b_command(0x11, NULL, 0);
    delay_ms(220);
    d35b_orient(3);
    uint8_t format = 0x06;
    d35b_command(0x3A, &format, 1);
    d35b_command(0x21, NULL, 0);
    delay_ms(120);
    d35b_command(0x29, NULL, 0);
}

static lbm_value d35b_set_bl(lbm_value *args, lbm_uint argn) {
    LBM_CHECK_ARGN_NUMBER(1);
    uint32_t val = lbm_dec_as_u32(args[0]);
    hc1(H_BUS, 3);
    h_set(NULL, "backlight", -1, val <= 7 ? val / 7.0 : 0.0);
    return ENC_SYM_TRUE;
}

static lbm_value d35b_cmd(lbm_value *args, lbm_uint argn) {
    LBM_CHECK_NUMBER_ALL();
    return panel_cmd_ext(args, argn, 12, d35b_command) ? ENC_SYM_TRUE : ENC_SYM_TERROR;
}

static lbm_value d35b_orientation(lbm_value *args, lbm_uint argn) {
    LBM_CHECK_ARGN_NUMBER(1);
    if (lbm_dec_as_u32(args[0]) > 3) {
        return ENC_SYM_TERROR;
    }
    d35b_orient((int)lbm_dec_as_u32(args[0]));
    return ENC_SYM_TRUE;
}

static lbm_value d35b_btn_pull_en(lbm_value *args, lbm_uint argn) {
    LBM_CHECK_ARGN(1);
    hc1(H_BUS, 3);
    hc1(H_BUS, 3);
    h_set(NULL, "btn-pull", -1, lbm_is_symbol_nil(args[0]) ? 0.0 : 1.0);
    return ENC_SYM_TRUE;
}

static void dash35b_load(bool main_found) {
    hc1(H_BUS, 3);
    hc1(H_BUS, 3);
    display_size_restore();
    lbm_display_extensions_set_callbacks(d35b_render, d35b_clear, d35b_reset);
    if (main_found) {
        return;
    }
    lbm_add_extension("disp-set-bl", d35b_set_bl);
    lbm_add_extension("disp-cmd", d35b_cmd);
    lbm_add_extension("disp-orientation", d35b_orientation);
    lbm_add_extension("btn-pull-en", d35b_btn_pull_en);
    lbm_add_extension("i2c-start", vx_true);
    lbm_add_extension("i2c-tx-rx", vg_i2c_tx_rx);
    lbm_add_extension("i2c-detect-addr", vg_i2c_detect_addr);
}
