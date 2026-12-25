uint32_t last_warn = 0;
bool warned = false;

void main(void) {
    while (1) {
        if (get_temp_fet() > 70.0 && (!warned || secs_since(last_warn) > 5.0)) {
            printf("The controller is hot\n");
            last_warn = systime();
            warned = true;
        }
        sleep(0.1);
    }
}
