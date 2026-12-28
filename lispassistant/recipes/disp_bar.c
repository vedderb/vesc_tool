int disp_w = 320; // The size of the display in pixels
int disp_h = 240;

// Everything is drawn in one image as large as the display, which is then shown. With four colors it takes
// disp_w * disp_h / 4 bytes. A color in the image is its number in this list, and 0 is the background.
lbm_value img = img_buffer(INDEXED4, disp_w, disp_h);
lbm_value colors[] = {0x000000, 0xffffff, 0x00c000, 0xff0000}; // The four of INDEXED4: 0 black, 1 white, 2 green, 3 red

// A frame with its top left corner at x and y that is w wide and h high, filled from the left. part is 0.0 to 1.0.
void draw_bar(int x, int y, int w, int h, float part, int color) {
    if (part < 0.0) part = 0.0;
    if (part > 1.0) part = 1.0;
    img_rectangle(img, x, y, w, h, 1); // The frame in color 1
    img_rectangle(img, x + 3, y + 3, (w - 6) * part, h - 6, color, FILLED);
}

void main(void) {
    while (1) {
        float soc = get_bms_val(BMS_SOC); // The charge of the battery from the BMS, 0.0 to 1.0
        img_clear(img);
        draw_bar(60, 5, 200, 30, soc, soc > 0.3 ? 2 : 3); // At the top in color 2, or in color 3 when it is low
        disp_render(img, 0, 0, colors); // Show the image with its top left corner at x 0 and y 0 of the display
        sleep(0.5);
    }
}
