// The font of the file library, in which each character is 16 wide and 26 high
lbm_value font = import("pkg::font_16_26@://vesc_packages/lib_files/files.vescpkg");

int disp_w = 320; // The size of the display in pixels
int disp_h = 240;
int esc_id = 10;  // The CAN ID of the motor controller, which has to send its status messages
float val_max = 60.0; // The value at which the gauge is full

// Everything is drawn in one image as large as the display, which is then shown. With four colors it takes
// disp_w * disp_h / 4 bytes. A color in the image is its number in this list, and 0 is the background.
lbm_value img = img_buffer(INDEXED4, disp_w, disp_h);
lbm_value colors[] = {0x000000, 0xffffff, 0x00c000, 0xff0000}; // The four of INDEXED4: 0 black, 1 white, 2 green, 3 red

// VESC Express gets the ERPM of the motor from the status messages and does not have the settings of the motor
// controller, so the speed is calculated from these
float pole_pairs = 15.0;    // Of the motor, which is half the number of its poles
float gear_ratio = 1.0;     // Turns of the motor for one turn of the wheel, 1.0 without gearing
float wheel_diameter = 0.7; // In m

float speed_kmh(void) {
    float wheel_rpm = canget_rpm(esc_id) / pole_pairs / gear_ratio; // Turns of the wheel per minute
    float m_per_min = wheel_rpm * wheel_diameter * 3.14159;         // Times the way around the wheel in m
    return m_per_min * 0.06;                                        // To km/h. For mph it is 0.03728.
}

// A ring around cx and cy with the radius r that is open at the bottom: it goes from 120 to 420 degrees, where 0 is
// to the right and 90 is down. part is how much of it is filled, 0.0 to 1.0, and txt is written in its middle.
void draw_gauge(int cx, int cy, int r, float part, char *txt) {
    if (part < 0.0) part = 0.0;
    if (part > 1.0) part = 1.0;
    img_arc(img, cx, cy, r, 120, 420, 1); // A thin line in color 1
    if (part > 0.0) {
        img_arc(img, cx, cy, r, 120, 120 + part * 300.0, 2, THICKNESS(14)); // In color 2
    }
    img_text(img, cx - 8 * strlen(txt), cy - 13, 1, 0, font, txt);
}

void main(void) {
    while (1) {
        float kmh = speed_kmh();
        char txt[16];
        sprintf(txt, "%.0f", kmh);
        img_clear(img);
        // In the middle of the display and 180 across, as its radius r is 90
        draw_gauge(disp_w / 2, disp_h / 2, 90, kmh / val_max, txt);
        disp_render(img, 0, 0, colors); // Show the image with its top left corner at x 0 and y 0 of the display
        sleep(0.1);
    }
}
