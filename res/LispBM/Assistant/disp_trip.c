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

lbm_value start_time = systime(); // When the script started. secs_since(start_time) is how long ago that was, in seconds.
lbm_value last_time = systime();  // When the loop ran the last time
float dist = 0.0;                 // The distance in m
float top_kmh = 0.0;              // The highest speed in km/h

void main(void) {
    while (1) {
        float kmh = speed_kmh();
        if (kmh > top_kmh) top_kmh = kmh;
        // The way since the last time is the speed in m/s times the seconds since then
        dist += kmh / 3.6 * secs_since(last_time);
        last_time = systime();

        // The time since the start as minutes and seconds with two digits each, such as 02:05
        int secs = secs_since(start_time);
        char txt[16];
        sprintf(txt, "%02d:%02d", secs / 60, secs % 60);

        img_clear(img);
        img_text(img, 0, 0, 1, 0, font, txt); // In the top left corner
        char way[16];
        sprintf(way, "%.0f m", dist);
        img_text(img, 0, 30, 1, 0, font, way); // Under it, as a line of text is 26 high
        char top[24];
        sprintf(top, "max %.0f km/h", top_kmh);
        img_text(img, 0, 60, 1, 0, font, top);
        disp_render(img, 0, 0, colors); // Show the image with its top left corner at x 0 and y 0 of the display
        sleep(0.2);
    }
}
