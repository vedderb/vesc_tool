int disp_w = 320; // The size of the display in pixels
int disp_h = 240;

// Everything is drawn in one image as large as the display, which is then shown. With four colors it takes
// disp_w * disp_h / 4 bytes. A color in the image is its number in this list, and 0 is the background.
lbm_value img = img_buffer(INDEXED4, disp_w, disp_h);
lbm_value colors[] = {0x000000, 0xffffff, 0x00c000, 0xff0000}; // The four of INDEXED4: 0 black, 1 white, 2 green, 3 red

void main(void) {
    // x is 0 at the left of the image and y is 0 at its top
    img_clear(img);
    img_circle(img, 160, 120, 50, 1, THICKNESS(4));              // The center, the radius and the color: only the edge
    img_circle(img, 160, 120, 20, 3, FILLED);                    // All of it
    img_line(img, 40, 200, 280, 200, 1, THICKNESS(2));           // From x and y to x and y
    img_triangle(img, 30, 120, 60, 100, 60, 140, 2, FILLED);     // Three corners: an arrow that points to the left
    img_rectangle(img, 230, 100, 60, 40, 2, FILLED, ROUNDED(6)); // The top left corner, the width and the height
    disp_render(img, 0, 0, colors); // Show the image with its top left corner at x 0 and y 0 of the display
}
