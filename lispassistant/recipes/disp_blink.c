int disp_w = 320; // The size of the display in pixels
int disp_h = 240;
int pin_sw = 5;   // The switch connects this pin to GND, so the pin reads 0 while the switch is on

// Everything is drawn in one image as large as the display, which is then shown. With four colors it takes
// disp_w * disp_h / 4 bytes. A color in the image is its number in this list, and 0 is the background.
lbm_value img = img_buffer(INDEXED4, disp_w, disp_h);
lbm_value colors[] = {0x000000, 0xffffff, 0x00c000, 0xff0000}; // The four of INDEXED4: 0 black, 1 white, 2 green, 3 red

// An arrow that points to the left with its tip at x and y: a triangle and a bar. It is 55 wide and 40 high.
void draw_arrow_left(int x, int y, int color) {
    img_triangle(img, x, y, x + 25, y - 20, x + 25, y + 20, color, FILLED);
    img_rectangle(img, x + 25, y - 8, 30, 16, color, FILLED);
}

bool lit = false; // Whether the arrow is shown now

void main(void) {
    gpio_configure(pin_sw, PIN_MODE_IN_PU);
    while (1) {
        // Shown every other time while the switch is on, and never while it is off
        lit = gpio_read(pin_sw) == 0 && !lit;
        img_clear(img);
        if (lit) {
            draw_arrow_left(10, 30, 2); // In the top left corner, in color 2
        }
        disp_render(img, 0, 0, colors); // Show the image with its top left corner at x 0 and y 0 of the display
        sleep(0.4); // 0.4 s on and 0.4 s off
    }
}
