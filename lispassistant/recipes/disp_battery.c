// The font of the file library, in which each character is 16 wide and 26 high
lbm_value font = import("pkg::font_16_26@://vesc_packages/lib_files/files.vescpkg");

int disp_w = 320; // The size of the display in pixels
int disp_h = 240;
int esc_id = 10;  // The CAN ID of the motor controller, which has to send its status messages

// Everything is drawn in one image as large as the display, which is then shown. With four colors it takes
// disp_w * disp_h / 4 bytes. A color in the image is its number in this list, and 0 is the background.
lbm_value img = img_buffer(INDEXED4, disp_w, disp_h);
lbm_value colors[] = {0x000000, 0xffffff, 0x00c000, 0xff0000}; // The four of INDEXED4: 0 black, 1 white, 2 green, 3 red

// A battery with its top left corner at x and y, 60 wide and 26 high, with its small pole at the right end.
// part is how full it is, 0.0 to 1.0.
void draw_battery(int x, int y, float part) {
    if (part < 0.0) part = 0.0;
    if (part > 1.0) part = 1.0;
    img_rectangle(img, x, y, 60, 26, 1); // The frame in color 1
    img_rectangle(img, x + 60, y + 8, 4, 10, 1, FILLED); // The pole
    img_rectangle(img, x + 3, y + 3, 54 * part, 20, part > 0.2 ? 2 : 3, FILLED); // Filled from the left
}

// A bar that stands up, with the top left corner of its frame at x and y. It fills from the bottom: the filled part
// is fill high and starts that much above the bottom of the frame.
void draw_bar_up(int x, int y, int w, int h, float part, int color) {
    if (part < 0.0) part = 0.0;
    if (part > 1.0) part = 1.0;
    float fill = (h - 6) * part;
    img_rectangle(img, x, y, w, h, 1);
    img_rectangle(img, x + 3, y + h - 3 - fill, w - 6, fill, color, FILLED);
}

void main(void) {
    while (1) {
        float soc = get_bms_val(BMS_SOC); // The charge of the battery from the BMS, 0.0 to 1.0
        char txt[16];
        sprintf(txt, "%.0f%%", soc * 100.0); // In percent. %% in a format is the % sign.
        img_clear(img);
        draw_battery(disp_w - 66, 2, soc); // In the top right corner, with room for the pole
        img_text(img, disp_w - 72 - 16 * strlen(txt), 2, 1, 0, font, txt); // The text ends to the left of the icon
        // The power that the motor controller takes from the battery, up to 2000 W, at the left edge
        float watts = canget_vin(esc_id) * canget_current_in(esc_id);
        draw_bar_up(10, 40, 30, 190, watts / 2000.0, 2);
        disp_render(img, 0, 0, colors); // Show the image with its top left corner at x 0 and y 0 of the display
        sleep(0.5);
    }
}
