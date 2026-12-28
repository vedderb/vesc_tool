uint8_t rx[20];
uint8_t tx[4];

// A frame of four bytes: a start byte, two bytes of data and the sum of those three
void send_frame(int value) {
    tx[0] = 0xAA;
    bufset_u16(tx, 1, value);
    tx[3] = (0xAA + tx[1] + tx[2]) % 256;
    uart_write(tx);
}

// In a thread of its own, as reading waits for the bytes
void read_loop(void) {
    while (1) {
        int num = uart_read(rx, 20, 0, 10, 0.5); // At most 20 bytes, until a line feed, which is 10, or for 0.5 seconds
        if (num > 0) {
            printf("Received %d bytes, the first is %d\n", num, rx[0]);
        } else {
            sleep(0.01);
        }
    }
}

void main(void) {
    uart_start(115200); // On the COMM port. Writing gives an error before this.
    spawn(150, read_loop); // Starts the function as a thread with a stack of 150
    while (1) {
        send_frame((int)(get_vin() * 10.0));
        sleep(0.1);
    }
}
