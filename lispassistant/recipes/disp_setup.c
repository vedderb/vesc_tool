// The font of the file library, in which each character is 16 wide and 26 high
lbm_value font = import("pkg::font_16_26@://vesc_packages/lib_files/files.vescpkg");

int disp_w = 240; // The size of the display in pixels
int disp_h = 320;

// What is drawn in the image is shown with disp_render. A color in the image is its number in the list, and 0 is
// the background, which is all of the image at first. A display with one color, such as an SSD1306 with 128 x 64
// pixels, takes an INDEXED2 image and the colors {0x000000, 0xffffff}, and has room for 8 characters in a row.
lbm_value img = img_buffer(INDEXED4, disp_w, disp_h);
lbm_value colors[] = {0x0000ff, 0xffffff, 0x00c000, 0xff0000}; // The four of INDEXED4: 0 blue, 1 white, 2 green, 3 red

void main(void) {
    // The pins for SD0 (data), clock, CS, reset and DC, and the speed of the SPI in MHz. Each kind of display has
    // its own function with its own arguments.
    disp_load_st7789(7, 6, 10, 20, 8, 40);
    disp_reset();          // Once after disp_load
    disp_clear(0x0000ff);  // Fill the display with a color, here blue

    // A text is 16 times its length wide and 26 high. This one has its middle in the middle of the display.
    char *txt = "Hello";
    img_text(img, disp_w / 2 - 8 * strlen(txt), disp_h / 2 - 13, 1, 0, font, txt); // In color 1 on color 0
    img_rectangle(img, 20, 30, 100, 50, 2, ROUNDED(8)); // With its top left corner at x 20 and y 30, in color 2
    disp_render(img, 0, 0, colors); // Show the image with its top left corner at x 0 and y 0 of the display
}
