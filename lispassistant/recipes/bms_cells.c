void main(void) {
    while (1) {
        float v_min = 10.0;
        float v_max = 0.0;
        int cells = get_bms_val(BMS_CELL_NUM);
        for (int i = 0; i < cells; i++) {
            float v = get_bms_val(BMS_V_CELL, i); // The cells count from 0
            if (v < v_min) v_min = v;
            if (v > v_max) v_max = v;
        }
        // BMS_SOC is 0.0 to 1.0
        printf("%.1f V, %.1f A, %.0f percent, cells %.3f to %.3f V\n", get_bms_val(BMS_V_TOT),
               get_bms_val(BMS_I_IN_IC), 100.0 * get_bms_val(BMS_SOC), v_min, v_max);
        sleep(1.0);
    }
}
