// The font of the file library, in which each character is 16 wide and 26 high
lbm_value font = import("pkg::font_16_26@://vesc_packages/lib_files/files.vescpkg");

int disp_w = 320; // The size of the display in pixels
int disp_h = 240;
int esc_id = 10;  // The CAN ID of the motor controller, which has to send its status messages
int page = 0;
int pages = 2;
char *titles[] = {"Motor", "Battery"}; // The name of each page
bool pressed_last = false;

// Everything is drawn in one image as large as the display, which is then shown. With four colors it takes
// disp_w * disp_h / 4 bytes. A color in the image is its number in this list, and 0 is the background.
lbm_value img = img_buffer(INDEXED4, disp_w, disp_h);
lbm_value colors[] = {0x000000, 0xffffff, 0x00c000, 0xff0000}; // The four of INDEXED4: 0 black, 1 white, 2 green, 3 red

void main(void) {
    gpio_configure(9, PIN_MODE_IN_PU); // Pull up, so pressed reads 0
    while (1) {
        bool pressed = gpio_read(9) == 0;
        if (pressed && !pressed_last) {
            page = (page + 1) % pages;
        }
        pressed_last = pressed;

        img_clear(img);
        img_text(img, 20, 20, 1, 0, font, titles[page]); // The name of the page from the list, where the first is 0
        char txt[16];
        if (page == 0) {
            sprintf(txt, "%.0f C", canget_temp_motor(esc_id));
        }
        if (page == 1) {
            sprintf(txt, "%.1f V", canget_vin(esc_id));
        }
        img_text(img, 20, 60, 2, 0, font, txt);
        disp_render(img, 0, 0, colors); // Show the image with its top left corner at x 0 and y 0 of the display
        sleep(0.05); // Also debounces the button
    }
}
