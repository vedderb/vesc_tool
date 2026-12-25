// The lowest 8 bits of the sum of the first n bytes
int checksum(uint8_t *buf, int n) {
    int sum = 0;
    for (int i = 0; i < n; i++) sum += buf[i];
    return sum % 256;
}

// crc16(buf, n) gives the CRC of the first n bytes, as the packets of VESC have it at their end
