void main(void) {
    plot_init("Duty cycle", "Input current (A)"); // The x axis first
    plot_add_graph("Input current");
    plot_set_graph(0);

    while (1) {
        plot_send_points(get_duty(), get_current_in());
        sleep(0.05);
    }
}
