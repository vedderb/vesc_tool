// The font of the file library, in which each character is 16 wide and 26 high
lbm_value font = import("pkg::font_16_26@://vesc_packages/lib_files/files.vescpkg");

int disp_w = 320; // The size of the display in pixels
int disp_h = 240;
int esc_id = 10;  // The CAN ID of the motor controller, which has to send its status messages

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

// Other values of the status messages: canget_current(esc_id) is the motor current in A, canget_current_in(esc_id)
// the current from the battery, canget_duty(esc_id) the duty cycle and canget_temp_motor(esc_id) the temperature
// of the motor.

// A text is 16 times its length wide and 26 high. This writes one with its middle at cx and cy.
void text_middle(int cx, int cy, int color, char *txt) {
    img_text(img, cx - 8 * strlen(txt), cy - 13, color, 0, font, txt);
}

// And this one with its right end at x and its top at y
void text_right(int x, int y, int color, char *txt) {
    img_text(img, x - 16 * strlen(txt), y, color, 0, font, txt);
}

void main(void) {
    while (1) {
        img_clear(img);
        // With its top left corner at x 0 and y 0, in color 1 on color 0
        char volts[16];
        sprintf(volts, "%.1f V", canget_vin(esc_id));
        img_text(img, 0, 0, 1, 0, font, volts);
        // The temperature of the motor controller in the top right corner
        char temp[16];
        sprintf(temp, "%.0f C", canget_temp_fet(esc_id));
        text_right(disp_w, 0, 1, temp);
        img_text(img, 0, disp_h - 26, 1, 0, font, "Ready"); // In the bottom left corner
        // The speed in the middle, in color 2 or in color 3 when it is fast, and its unit as a second line 30 below it
        float kmh = speed_kmh();
        char speed[16];
        sprintf(speed, "%.0f", kmh);
        text_middle(disp_w / 2, disp_h / 2, kmh > 45.0 ? 3 : 2, speed);
        text_middle(disp_w / 2, disp_h / 2 + 30, 1, "km/h");
        disp_render(img, 0, 0, colors); // Show the image with its top left corner at x 0 and y 0 of the display
        sleep(0.2);
    }
}
