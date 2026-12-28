#define POINTS 50 // How many values the graph shows

int disp_w = 320; // The size of the display in pixels
int disp_h = 240;
int esc_id = 10;  // The CAN ID of the motor controller, which has to send its status messages
float val_max = 100.0; // The value at the top of the graph. 0 is at the bottom.
float vals[POINTS];

// Everything is drawn in one image as large as the display, which is then shown. With four colors it takes
// disp_w * disp_h / 4 bytes. A color in the image is its number in this list, and 0 is the background.
lbm_value img = img_buffer(INDEXED4, disp_w, disp_h);
lbm_value colors[] = {0x000000, 0xffffff, 0x00c000, 0xff0000}; // The four of INDEXED4: 0 black, 1 white, 2 green, 3 red

// Where the value with the number i is drawn in a graph that has its top at y and is h high
float graph_y(int i, int y, int h) {
    float part = vals[i] / val_max;
    if (part < 0.0) part = 0.0;
    if (part > 1.0) part = 1.0;
    return y + (1.0 - part) * (h - 1); // y is 0 at the top of an image
}

// With its top left corner at x and y, w wide and h high. The newest value is on the right.
void draw_graph(int x, int y, int w, int h) {
    for (int i = 1; i < POINTS; i++) {
        // A line from the last point to this one, in color 2
        img_line(img, x + (i - 1) * w / POINTS, graph_y(i - 1, y, h), x + i * w / POINTS, graph_y(i, y, h), 2);
    }
}

void main(void) {
    while (1) {
        // The newest value comes last and the oldest one goes
        for (int i = 0; i < POINTS - 1; i++) {
            vals[i] = vals[i + 1];
        }
        vals[POINTS - 1] = canget_current(esc_id);
        img_clear(img);
        draw_graph(60, 80, 200, 80);
        disp_render(img, 0, 0, colors); // Show the image with its top left corner at x 0 and y 0 of the display
        sleep(0.1); // 50 values at 10 per second are the last 5 seconds
    }
}
