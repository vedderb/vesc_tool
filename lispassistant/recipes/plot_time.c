void main(void) {
    plot_init("Time (s)", "Value");
    plot_add_graph("Voltage");
    plot_add_graph("Temperature");

    uint32_t start = systime();
    while (secs_since(start) < 5.0) { // Use 1 instead of the condition to plot until the code is stopped
        float time = secs_since(start);
        plot_set_graph(0);
        plot_send_points(time, get_vin());
        plot_set_graph(1);
        plot_send_points(time, get_temp_fet());
        sleep(0.05);
    }
}
