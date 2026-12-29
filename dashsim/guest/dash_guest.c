/*
    Copyright 2026 Benjamin Vedder	benjamin@vedder.se

    This file is part of VESC Tool.

    VESC Tool is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    VESC Tool is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program.  If not, see <http://www.gnu.org/licenses/>.
    */

/*
 * The program that runs on the simulated chip of a display: LispBM as in vesc_express with the same memory, start
 * and functions, and the display drivers. What is outside of the chip is in the simulator, see dash_host.h.
 */

#define VL_GUEST
#define VL_NO_RENAME
#define VL_PFX vg
#define RMSG_SLOTS 8
#include "../../lispBM/vl_node.c"
#include "dash_host.h"

#define MBOX ((volatile dash_mbox_t*)DASH_MBOX)
#define MBOX_DATA ((uint8_t*)DASH_MBOX + sizeof(dash_mbox_t))

// Same as in lispif.c
#define GC_STACK_SIZE 160
#define PRINT_STACK_SIZE 128
#define EXTENSION_STORAGE_SIZE (461 + 50)
#ifdef DASH_S31
#define MAX_CELLS 32768
#define MAX_MEMORY_KB 2048
#define BIG __attribute__((section(".psram")))
#else
#define MAX_CELLS 5120
#define MAX_MEMORY_KB 86
#define BIG
#endif

#define EVAL_STACK 3584
// Below the stack of the evaluator, so that code that needs too much is reported and not stopped
#define EVAL_STACK_EXTRA 8192
#define COMMAND_STACK 8192

static lbm_cons_t heap[MAX_CELLS] BIG __attribute__((aligned(8)));
static uint32_t memory_array[LBM_MEMORY_SIZE_64BYTES_TIMES_X(MAX_MEMORY_KB * 16)] BIG;
static uint32_t bitmap_array[LBM_MEMORY_BITMAP_SIZE(MAX_MEMORY_KB * 16)] BIG;
static lbm_extension_t extension_storage[EXTENSION_STORAGE_SIZE];
static uint8_t eval_stack[EVAL_STACK_EXTRA + EVAL_STACK] __attribute__((aligned(16)));
static uint8_t command_stack[COMMAND_STACK] __attribute__((aligned(16)));

static uint32_t hw;
static volatile uint32_t tick;
static lbm_uint *image_ptr;
static int image_max_ind;
static char *code_data;
static int32_t code_len;
static bool running;
static uint32_t repl_time;
static lbm_uint sym_hw_express, sym_size;

// Lisp code waits for the next message
static volatile lbm_cid recv_sid_cid = -1, recv_eid_cid = -1, recv_data_cid = -1;

static inline uint32_t hc6(uint32_t n, uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t e, uint32_t f) {
    register uint32_t a0 asm("a0") = a;
    register uint32_t a1 asm("a1") = b;
    register uint32_t a2 asm("a2") = c;
    register uint32_t a3 asm("a3") = d;
    register uint32_t a4 asm("a4") = e;
    register uint32_t a5 asm("a5") = f;
    register uint32_t a7 asm("a7") = n;
    asm volatile("ecall" : "+r"(a0) : "r"(a1), "r"(a2), "r"(a3), "r"(a4), "r"(a5), "r"(a7) : "memory");
    return a0;
}
#define U(x) ((uint32_t)(x))
#define hc0(n) hc6(n, 0, 0, 0, 0, 0, 0)
#define hc1(n, a) hc6(n, U(a), 0, 0, 0, 0, 0)
#define hc2(n, a, b) hc6(n, U(a), U(b), 0, 0, 0, 0)
#define hc3(n, a, b, c) hc6(n, U(a), U(b), U(c), 0, 0, 0)
#define hc4(n, a, b, c, d) hc6(n, U(a), U(b), U(c), U(d), 0, 0)
#define hc5(n, a, b, c, d, e) hc6(n, U(a), U(b), U(c), U(d), U(e), 0)

// Platform

bool lbm_mutex_init(lbm_mutex_t *m) {
    m->handle = 0;
    return true;
}

__attribute__((noinline)) void lbm_mutex_lock(lbm_mutex_t *m) {
    hc1(H_LOCK, m);
}

__attribute__((noinline)) void lbm_mutex_unlock(lbm_mutex_t *m) {
    hc1(H_UNLOCK, m);
}

__attribute__((noinline)) uint32_t xTaskGetTickCount(void) {
    return tick;
}

static void delay_ms(uint32_t ms) {
    hc2(H_SLEEP, ms, 0);
}

static void sleep_callback(uint32_t us) {
    uint32_t t = us / 1000;
    hc2(H_SLEEP, t == 0 ? 1 : t, 1);
}

// Used by vl_node.c
void vl_sleep_us(uint32_t us) {
    delay_ms(us < 1000 ? 1 : us / 1000);
}

uint64_t vl_time_us(void) {
    return 1000ull * tick;
}

// What the functions in vl_node.c use

static void h_print(void *h, const char *str) {
    (void)h;
    hc1(H_PRINT, str);
}

static void h_send(void *h, const char *what, int id, int arg, const uint8_t *data, int len) {
    (void)h;
    hc5(H_SEND, what, id, arg, data, len);
}

static double h_get(void *h, const char *what, int id) {
    (void)h;
    double res = NAN;
    hc3(H_GET, what, id, &res);
    return res;
}

static void h_set(void *h, const char *what, int id, double value) {
    (void)h;
    hc3(H_SET, what, id, &value);
}

static bool h_conf(void *h, const char *name, double *value, bool set, bool def) {
    (void)h;
    return hc4(H_CONF, name, value, set, def);
}

static bool h_eeprom(void *h, int addr, uint32_t *value, bool store) {
    (void)h;
    return hc3(H_EEPROM, addr, value, store);
}

static const vl_host_t host_fns = {h_print, h_send, h_get, h_set, h_conf, h_eeprom, NULL, NULL};

// Functions that differ from the ones for the controllers, named vg_ and their name in LispBM

static const char *string_pin_invalid = "Invalid pin";
static const char *err_invalid_chan = "Invalid PWM channel";

static bool pin_valid(int pin) {
#ifdef DASH_S31
    return pin >= 0 && pin < 62 && pin != 29 && pin != 41;
#else
    return pin >= 0 && pin < 22;
#endif
}

static bool is_sym(lbm_value v, const char *name) {
    return lbm_is_symbol(v) && strcmp(lbm_get_name_by_symbol(lbm_dec_sym(v)), name) == 0;
}

// The display restarts here
void __assert_func(const char *file, int line, const char *func, const char *expr) {
    (void)file;
    print_cb("Assert failed: %s, line %d, %s", func ? func : "", line, expr);
    __builtin_trap();
}

static lbm_value vg_print(lbm_value *args, lbm_uint argn) {
    const int str_len = 256;
    char *buffer = lbm_malloc_reserve(str_len + 1);
    if (!buffer) {
        return ENC_SYM_MERROR;
    }
    buffer[str_len] = '\0';
    for (lbm_uint i = 0; i < argn; i++) {
        lbm_print_value(buffer, str_len, args[i]);
        print_cb("%s", buffer);
    }
    lbm_free(buffer);
    return ENC_SYM_TRUE;
}

static lbm_value vg_systime(lbm_value *args, lbm_uint argn) {
    (void)args; (void)argn;
    return lbm_enc_u32(xTaskGetTickCount());
}

static lbm_value vg_secs_since(lbm_value *args, lbm_uint argn) {
    LBM_CHECK_ARGN_NUMBER(1);
    return lbm_enc_float((float)(xTaskGetTickCount() - lbm_dec_as_u32(args[0])) / 1000.0f);
}

// Binds one of the files that were uploaded with the code
static lbm_value vg_import(lbm_value *args, lbm_uint argn) {
    if (argn != 2 || !lbm_is_array_r(args[0]) || !lbm_is_symbol(args[1])) {
        return ENC_SYM_TERROR;
    }

    lbm_uint sym_id = lbm_dec_sym(args[1]);
    const char *sym_name = lbm_get_name_by_symbol(sym_id);
    if (!sym_name) {
        lbm_set_error_reason("import: could not look up the name of the destination symbol");
        return ENC_SYM_EERROR;
    }

    const char *data = (const char*)DASH_LISP + 8;
    int32_t len = DASH_LISP_SIZE - 8;
    int32_t chars = (int32_t)strnlen(data, (size_t)len);
    if (len <= chars + 3) {
        lbm_set_error_reason("No bundled imports found");
        return ENC_SYM_EERROR;
    }

    int32_t ind = chars + 1;
    uint16_t num = buffer_get_uint16((uint8_t*)data, &ind);
    if (num == 0 || num >= 500) {
        lbm_set_error_reason("No bundled imports found");
        return ENC_SYM_EERROR;
    }

    for (int i = 0; i < num; i++) {
        const char *name = data + ind;
        ind += (int32_t)strnlen(name, (size_t)(len - ind)) + 1;
        int32_t offset = buffer_get_int32((uint8_t*)data, &ind);
        int32_t size = buffer_get_int32((uint8_t*)data, &ind);
        if (strcmp(name, sym_name) != 0) {
            continue;
        }

        if (offset < 0 || size < 0 || (int64_t)offset + size > (int64_t)len) {
            lbm_set_error_reason("Bundled import has an invalid offset/length");
            return ENC_SYM_EERROR;
        }

        lbm_value val;
        if (!lbm_share_array_const(&val, (char*)(data + offset), (lbm_uint)size)) {
            return ENC_SYM_MERROR;
        }

        lbm_uint ix_key = sym_id & GLOBAL_ENV_MASK;
        lbm_value *env = lbm_get_global_env();
        lbm_value entry = lbm_env_set(env[ix_key], args[1], val);
        if (lbm_is_symbol_merror(entry)) {
            return ENC_SYM_MERROR;
        }
        if (lbm_is_symbol(entry)) {
            lbm_set_error_reason("import: could not bind the destination symbol");
            return ENC_SYM_EERROR;
        }
        env[ix_key] = entry;
        return ENC_SYM_TRUE;
    }

    lbm_set_error_reason("Symbol not found among bundled imports");
    return ENC_SYM_EERROR;
}

static bool main_in_image(void) {
    lbm_uint main_sym = ENC_SYM_NIL;
    lbm_value binding;
    return lbm_get_symbol_by_name("main", &main_sym) && lbm_global_env_lookup(&binding, lbm_enc_sym(main_sym)) &&
            ((lbm_is_cons(binding) && lbm_car(binding) == ENC_SYM_CLOSURE) || lbm_is_bytecode(binding));
}

static lbm_value vg_image_save(lbm_value *args, lbm_uint argn) {
    (void)args; (void)argn;
    bool r = lbm_image_save_global_env();
    if (!main_in_image()) {
        lbm_set_error_reason("No main function in image\n");
        return ENC_SYM_EERROR;
    }
    r = r && lbm_image_save_extensions();
    r = r && lbm_image_save_constant_heap_ix();
    return r ? ENC_SYM_TRUE : ENC_SYM_NIL;
}

static lbm_value recv_block(volatile lbm_cid *cid, lbm_value *args, lbm_uint argn) {
    float timeout = argn == 1 ? lbm_dec_as_float(args[0]) : -1.0f;
    *cid = lbm_get_current_cid();
    if (timeout > 0.0f) {
        lbm_block_ctx_from_extension_timeout(timeout);
    } else {
        lbm_block_ctx_from_extension();
    }
    return ENC_SYM_TRUE;
}

static lbm_value vg_can_recv_sid(lbm_value *args, lbm_uint argn) { return recv_block(&recv_sid_cid, args, argn); }
static lbm_value vg_can_recv_eid(lbm_value *args, lbm_uint argn) { return recv_block(&recv_eid_cid, args, argn); }
static lbm_value vg_recv_data(lbm_value *args, lbm_uint argn) { return recv_block(&recv_data_cid, args, argn); }

static lbm_value vg_sysinfo(lbm_value *args, lbm_uint argn) {
    if (argn != 1 || !lbm_is_symbol(args[0])) {
        return ENC_SYM_EERROR;
    }

    const char *str = NULL;
    if (is_sym(args[0], "hw-name")) {
        str = hw == DASH_35B ? "VDisp 900" : (hw == DASH_35S ? "Dash35S" : "Dash16");
    } else if (is_sym(args[0], "hw-target")) {
#ifdef DASH_S31
        str = "esp32s31";
#else
        str = "esp32c3";
#endif
    } else if (is_sym(args[0], "part-running")) {
        str = "ota_0";
    } else if (is_sym(args[0], "git-branch") || is_sym(args[0], "git-hash")) {
        str = "simulated";
    } else if (is_sym(args[0], "hw-type")) {
        return lbm_enc_sym(sym_hw_express);
    } else if (is_sym(args[0], "cpu-freq")) {
#ifdef DASH_S31
        return lbm_enc_i(320);
#else
        return lbm_enc_i(160);
#endif
    } else if (is_sym(args[0], "fw-ver")) {
        return vx_sysinfo(args, argn);
    } else {
        return ENC_SYM_EERROR;
    }

    lbm_value res;
    if (!lbm_create_array(&res, strlen(str) + 1)) {
        return ENC_SYM_MERROR;
    }
    strcpy((char*)((lbm_array_header_t*)lbm_car(res))->data, str);
    return res;
}

static lbm_value vg_get_adc(lbm_value *args, lbm_uint argn) {
    LBM_CHECK_NUMBER_ALL();
    int channel = argn == 0 ? 0 : lbm_dec_as_i32(args[0]);
    if (argn > 1 || channel < 0 || channel > 4) {
        return ENC_SYM_EERROR;
    }
    double v = h_get(NULL, "adc-volts", channel);
    return lbm_enc_float(isnan(v) ? -1.0f : (float)v);
}

static lbm_value vg_gpio_configure(lbm_value *args, lbm_uint argn) {
    LBM_CHECK_ARGN(2);
    if (!lbm_is_number(args[0]) || !lbm_is_symbol(args[1])) {
        return ENC_SYM_EERROR;
    }
    if (!pin_valid(lbm_dec_as_i32(args[0]))) {
        lbm_set_error_reason((char*)string_pin_invalid);
        return ENC_SYM_EERROR;
    }

    static const char *modes[] = {"pin-mode-out", "pin-mode-od", "pin-mode-od-pu", "pin-mode-od-pd", "pin-mode-in",
                                  "pin-mode-in-pu", "pin-mode-in-pd", "pin-mode-analog"};
    for (unsigned int i = 0; i < sizeof(modes) / sizeof(modes[0]); i++) {
        if (is_sym(args[1], modes[i])) {
            h_set(NULL, "gpio-mode", lbm_dec_as_i32(args[0]), i);
            return ENC_SYM_TRUE;
        }
    }
    lbm_set_error_reason("Invalid pin mode");
    return ENC_SYM_EERROR;
}

static lbm_value vg_gpio_read(lbm_value *args, lbm_uint argn) {
    LBM_CHECK_ARGN_NUMBER(1);
    if (!pin_valid(lbm_dec_as_i32(args[0]))) {
        lbm_set_error_reason((char*)string_pin_invalid);
        return ENC_SYM_EERROR;
    }
    return lbm_enc_i((lbm_int)h_get(NULL, "gpio", lbm_dec_as_i32(args[0])));
}

static lbm_value vg_gpio_write(lbm_value *args, lbm_uint argn) {
    LBM_CHECK_ARGN_NUMBER(2);
    if (!pin_valid(lbm_dec_as_i32(args[0]))) {
        lbm_set_error_reason((char*)string_pin_invalid);
        return ENC_SYM_EERROR;
    }
    h_set(NULL, "gpio", lbm_dec_as_i32(args[0]), lbm_dec_as_i32(args[1]) != 0);
    return ENC_SYM_TRUE;
}

static float pwm_max[4];

static lbm_value vg_pwm_start(lbm_value *args, lbm_uint argn) {
    if (argn != 4 && argn != 5) {
        lbm_set_error_reason((char*)lbm_error_str_num_args);
        return ENC_SYM_TERROR;
    }
    LBM_CHECK_NUMBER_ALL();

    uint32_t chan = lbm_dec_as_u32(args[2]);
    int bits = argn >= 5 ? lbm_dec_as_i32(args[4]) : 10;
    if (chan >= 4) {
        lbm_set_error_reason((char*)err_invalid_chan);
        return ENC_SYM_TERROR;
    } else if (!pin_valid(lbm_dec_as_i32(args[3]))) {
        lbm_set_error_reason((char*)string_pin_invalid);
        return ENC_SYM_TERROR;
    } else if (bits < 2 || bits > 14) {
        lbm_set_error_reason("Invalid number of bits");
        return ENC_SYM_TERROR;
    }

    pwm_max[chan] = (float)(1 << bits);
    h_set(NULL, "pwm-pin", (int)chan, lbm_dec_as_i32(args[3]));
    h_set(NULL, "pwm-duty", (int)chan, fminf(fmaxf(lbm_dec_as_float(args[1]), 0.0f), 1.0f));
    return lbm_enc_i(lbm_dec_as_i32(args[0]));
}

static lbm_value vg_pwm_set_duty(lbm_value *args, lbm_uint argn) {
    LBM_CHECK_ARGN_NUMBER(2);
    uint32_t chan = lbm_dec_as_u32(args[1]);
    if (chan >= 4) {
        lbm_set_error_reason((char*)err_invalid_chan);
        return ENC_SYM_TERROR;
    }
    if (pwm_max[chan] == 0.0f) {
        return ENC_SYM_EERROR;
    }
    float duty = floorf(fminf(fmaxf(lbm_dec_as_float(args[0]), 0.0f), 1.0f) * pwm_max[chan]) / pwm_max[chan];
    h_set(NULL, "pwm-duty", (int)chan, duty);
    return lbm_enc_float(duty);
}

static lbm_value vg_pwm_stop(lbm_value *args, lbm_uint argn) {
    LBM_CHECK_ARGN_NUMBER(1);
    if (lbm_dec_as_u32(args[0]) >= 4) {
        lbm_set_error_reason((char*)err_invalid_chan);
        return ENC_SYM_TERROR;
    }
    h_set(NULL, "pwm-duty", lbm_dec_as_i32(args[0]), 0.0);
    return ENC_SYM_TRUE;
}

static lbm_value vg_i2c_tx_rx(lbm_value *args, lbm_uint argn) {
    if ((argn != 2 && argn != 3) || !lbm_is_number(args[0])) {
        return ENC_SYM_EERROR;
    }

    uint8_t to_send[20];
    const uint8_t *tx = to_send;
    uint8_t *rx = NULL;
    size_t tx_len = 0, rx_len = 0;

    if (lbm_is_array_r(args[1])) {
        lbm_array_header_t *array = (lbm_array_header_t*)lbm_car(args[1]);
        tx = (uint8_t*)array->data;
        tx_len = array->size;
    } else {
        for (lbm_value curr = args[1]; lbm_is_cons(curr) && tx_len < sizeof(to_send); curr = lbm_cdr(curr)) {
            if (!lbm_is_number(lbm_car(curr))) {
                return ENC_SYM_EERROR;
            }
            to_send[tx_len++] = (uint8_t)lbm_dec_as_u32(lbm_car(curr));
        }
    }
    if (argn >= 3 && lbm_is_array_rw(args[2])) {
        lbm_array_header_t *array = (lbm_array_header_t*)lbm_car(args[2]);
        rx = (uint8_t*)array->data;
        rx_len = array->size;
    }
    return lbm_enc_i((lbm_int)hc5(H_I2C, lbm_dec_as_u32(args[0]), tx, tx_len, rx, rx_len));
}

static lbm_value vg_i2c_detect_addr(lbm_value *args, lbm_uint argn) {
    LBM_CHECK_ARGN_NUMBER(1);
    return hc5(H_I2C, lbm_dec_as_u32(args[0]), NULL, 0, NULL, 0) == 0 ? ENC_SYM_TRUE : ENC_SYM_NIL;
}

static lbm_value vg_reboot(lbm_value *args, lbm_uint argn) {
    (void)args; (void)argn;
    delay_ms(50);
    h_set(NULL, "reboot", -1, 0.0);
    delay_ms(1000000); // The simulator stops the chip
    return ENC_SYM_TRUE;
}

static lbm_value vg_conf_store(lbm_value *args, lbm_uint argn) {
    (void)args; (void)argn;
    h_set(NULL, "conf-store", -1, 0.0);
    return ENC_SYM_TRUE;
}

static lbm_value vg_lbm_set_quota(lbm_value *args, lbm_uint argn) {
    LBM_CHECK_ARGN_NUMBER(1);
    uint32_t q = lbm_dec_as_u32(args[0]);
    if (q < 1) {
        return ENC_SYM_EERROR;
    }
    lbm_set_eval_time_quota(q);
    return ENC_SYM_TRUE;
}

static lbm_value vg_lbm_set_gc_stack_size(lbm_value *args, lbm_uint argn) {
    LBM_CHECK_ARGN_NUMBER(1);
    uint32_t n = lbm_dec_as_u32(args[0]);
    lbm_uint *stack = lbm_malloc(n * sizeof(lbm_uint));
    if (!stack) {
        return ENC_SYM_MERROR;
    }
    lbm_free(lbm_heap_state.gc_stack.data);
    lbm_heap_state.gc_stack.data = stack;
    lbm_heap_state.gc_stack.size = n;
    lbm_heap_state.gc_stack.sp = 0;
    return ENC_SYM_TRUE;
}

static lbm_value vg_rand(lbm_value *args, lbm_uint argn) {
    if (argn > 1) {
        lbm_set_error_reason((char*)lbm_error_str_num_args);
        return ENC_SYM_TERROR;
    }
    LBM_CHECK_NUMBER_ALL();
    if (argn == 1) {
        srand(lbm_dec_as_u32(args[0]));
    }
    return lbm_enc_i32(rand());
}

static lbm_value vg_rand_max(lbm_value *args, lbm_uint argn) {
    (void)args; (void)argn;
    return lbm_enc_i32(RAND_MAX);
}

static lbm_value vg_can_ping(lbm_value *args, lbm_uint argn) {
    LBM_CHECK_ARGN_NUMBER(1);
    int id = lbm_dec_as_i32(args[0]);
    if (id < 0 || id > 253) {
        return ENC_SYM_TERROR;
    }
    double type = h_get(NULL, "can-ping", id);
    if (isnan(type)) {
        delay_ms(10);
        return ENC_SYM_NIL;
    }
    return lbm_enc_i((lbm_int)type);
}

static lbm_value vg_can_scan(lbm_value *args, lbm_uint argn) {
    (void)args; (void)argn;
    lbm_value res = ENC_SYM_NIL;
    for (int i = 253; i >= 0; i--) {
        if (!isnan(h_get(NULL, "can-ping", i))) {
            res = lbm_cons(lbm_enc_i(i), res);
        } else {
            delay_ms(10);
        }
    }
    return res;
}

static lbm_value vg_connected_usb(lbm_value *args, lbm_uint argn) {
    (void)args; (void)argn;
    return h_get(NULL, "connected-usb", 0) > 0.5 ? ENC_SYM_TRUE : ENC_SYM_NIL;
}

// Without a receiver, an IMU or a connection on the display
static lbm_value vx_nil(lbm_value *args, lbm_uint argn) {
    (void)args; (void)argn;
    return ENC_SYM_NIL;
}
#define vg_connected_wifi vx_nil
#define vg_connected_ble vx_nil
#define vg_connected_hub vx_nil

static lbm_value gnss(const char *name) {
    double v = h_get(NULL, name, 0);
    return lbm_enc_float(isnan(v) ? 0.0f : (float)v);
}

static lbm_value vg_gnss_speed(lbm_value *args, lbm_uint argn) { (void)args; (void)argn; return gnss("gnss-speed"); }
static lbm_value vg_gnss_height(lbm_value *args, lbm_uint argn) { (void)args; (void)argn; return gnss("gnss-height"); }
static lbm_value vg_gnss_hdop(lbm_value *args, lbm_uint argn) { (void)args; (void)argn; return gnss("gnss-hdop"); }
static lbm_value vg_gnss_age(lbm_value *args, lbm_uint argn) {
    (void)args; (void)argn;
    double v = h_get(NULL, "gnss-age", 0);
    return lbm_enc_float(isnan(v) ? (float)xTaskGetTickCount() / 1000.0f : (float)v);
}

static lbm_value number_list(const char *name, int num, bool is_int, bool is_double) {
    lbm_value res = ENC_SYM_NIL;
    for (int i = num - 1; i >= 0; i--) {
        double v = h_get(NULL, name, i);
        v = isnan(v) ? 0.0 : v;
        res = lbm_cons(is_int ? lbm_enc_i((lbm_int)v) : (is_double ? lbm_enc_double(v) : lbm_enc_float((float)v)), res);
    }
    return res;
}

#define L(n, name, num, i, d) \
    static lbm_value vg_##n(lbm_value *args, lbm_uint argn) { (void)args; (void)argn; return number_list(name, num, i, d); }
L(gnss_lat_lon, "gnss-lat-lon", 2, false, true)
L(gnss_date_time, "gnss-date-time", 7, true, false)
L(get_imu_rpy, "imu-rpy", 3, false, false)
L(get_imu_acc, "imu-acc", 3, false, false)
L(get_imu_acc_derot, "imu-acc", 3, false, false)
L(get_imu_gyro, "imu-gyro", 3, false, false)
L(get_imu_gyro_derot, "imu-gyro", 3, false, false)
L(get_imu_mag, "imu-mag", 3, false, false)
L(get_imu_quat, "imu-quat", 4, false, false)
#undef L

static lbm_value vg_buf_resize(lbm_value *args, lbm_uint argn) {
    if (argn < 2 || argn > 4) {
        lbm_set_error_reason((char*)lbm_error_str_num_args);
        return ENC_SYM_TERROR;
    }

    bool copy = argn > 2 && is_sym(args[argn - 1], "copy");
    if (argn > 2 && lbm_is_symbol(args[argn - 1]) && !copy && !is_sym(args[argn - 1], "mut")) {
        lbm_set_error_suspect(args[argn - 1]);
        return ENC_SYM_TERROR;
    }
    if (copy ? !lbm_is_array_r(args[0]) : !lbm_is_array_rw(args[0])) {
        lbm_set_error_suspect(args[0]);
        return ENC_SYM_TERROR;
    }

    bool has_delta = !lbm_is_symbol_nil(args[1]);
    bool has_size = argn > 2 && lbm_is_number(args[2]);
    if ((has_delta && !lbm_is_number(args[1])) || (argn == 4 && !has_size)) {
        lbm_set_error_suspect(args[has_delta ? 1 : 2]);
        return ENC_SYM_TERROR;
    }
    if (!has_delta && !has_size) {
        lbm_set_error_reason("delta-size (arg 2) was nil while new-size wasn't provided (arg 3)");
        return ENC_SYM_EERROR;
    }

    lbm_array_header_t *header = (lbm_array_header_t*)lbm_car(args[0]);
    int32_t size = has_delta ? (int32_t)header->size + lbm_dec_as_i32(args[1]) : lbm_dec_as_i32(args[2]);
    if (size < 0) {
        lbm_set_error_reason("resulting size was negative");
        return ENC_SYM_EERROR;
    }

    uint32_t old = header->size;
    uint32_t new_size = (uint32_t)size;
    if (!copy && new_size <= old) {
        if (new_size < old) {
            lbm_memory_shrink((lbm_uint*)header->data, new_size == 0 ? 1 : (new_size + 3) / 4);
            header->size = new_size;
        }
        return args[0];
    }

    uint8_t *buffer = lbm_malloc(new_size);
    if (!buffer) {
        return ENC_SYM_MERROR;
    }
    memcpy(buffer, header->data, old < new_size ? old : new_size);
    if (new_size > old) {
        memset(buffer + old, 0, new_size - old);
    }

    if (copy) {
        lbm_value result;
        return lbm_lift_array(&result, (char*)buffer, new_size) ? result : ENC_SYM_MERROR;
    }
    lbm_memory_free(header->data);
    header->data = (lbm_uint*)buffer;
    header->size = new_size;
    return args[0];
}

// Display controller

static int display_width, display_height;

// The display keeps its settings when only the code restarts
static void display_size(int width, int height) {
    display_width = width;
    display_height = height;
    MBOX->display = (uint32_t)width << 16 | (uint32_t)height;
}

static void display_size_restore(void) {
    display_width = (int)(MBOX->display >> 16);
    display_height = (int)(MBOX->display & 0xFFFF);
}

static bool panel_cmd_ext(lbm_value *args, lbm_uint argn, int max, void (*command)(uint8_t, const uint8_t*, int)) {
    uint8_t paras[17];
    if (argn < 1 || argn > (lbm_uint)max + 1) {
        return false;
    }
    for (lbm_uint i = 1; i < argn; i++) {
        paras[i - 1] = (uint8_t)lbm_dec_as_u32(args[i]);
    }
    command((uint8_t)lbm_dec_as_u32(args[0]), paras, (int)argn - 1);
    return true;
}

static void panel_window(int x, int y, int w, int h, void (*command)(uint8_t, const uint8_t*, int)) {
    int ce = x + w - 1;
    int pe = y + h - 1;
    uint8_t col[4] = {(uint8_t)(x >> 8), (uint8_t)x, (uint8_t)(ce >> 8), (uint8_t)ce};
    uint8_t row[4] = {(uint8_t)(y >> 8), (uint8_t)y, (uint8_t)(pe >> 8), (uint8_t)pe};
    command(0x2A, col, 4);
    command(0x2B, row, 4);
}

static bool indexed(const image_buffer_t *img) {
    return img->fmt == indexed2 || img->fmt == indexed4 || img->fmt == indexed16;
}

#ifndef DASH_S31
#include "dash35b.c"
#include "dash16.c"
#else
#include "dash35s.c"
#endif

// The rest of the functions of the firmware. The ones that have no effect here only need to succeed:
// ACCEPTED: "can-start" "can-stop" "can-use-vesc" "can-update-baud" "set-fw-name" "plot-init" "plot-add-graph"
// "plot-set-graph" "plot-send-points" "gpio-hold" "gpio-hold-deepsleep" "send-bms-can" "set-bms-chg-allowed" "bms-force-balance" "bms-zero-offset"
// "main-init-done" "task-wdt-enable" "task-wdt-disable" "ioboard-set-digital" "ioboard-set-pwm" "can-cmd"
// "canset-pos" "nmea-parse" "set-pos-time" "wifi-disconnect" "wifi-auto-reconnect" "lbm-run" "i2c-start"
// END

static lbm_value not_simulated(const char *name) {
    hc1(H_STUB, name);
    return ENC_SYM_NIL;
}

#define E(name, fun)
#define N(id, name) static lbm_value ns_##id(lbm_value *args, lbm_uint argn) { \
    (void)args; (void)argn; return not_simulated(name); }
#ifdef DASH_S31
#include "dash_files.c"
#define F(id, name) static lbm_value ns_##id(lbm_value *args, lbm_uint argn) { \
    return h_get(NULL, "files", -1) > 0.5 ? ext_##id(args, argn) : not_simulated(name); }
#else
#define F N
#endif
#define L(init)
#include "express_ext.h"
#undef E
#undef N
#undef F
#undef L

static const char *dyn_functions[] = {
    "(defun uart-read-bytes (buffer n ofs)"
    "(let ((rd (uart-read buffer n ofs)))"
    "(if (= rd n)"
    "(bufset-u8 buffer (+ ofs rd) 0)"
    "(progn (yield 4000) (uart-read-bytes buffer (- n rd) (+ ofs rd)))"
    ")))",

    "(defun uart-read-until (buffer n ofs end)"
    "(let ((rd (uart-read buffer n ofs end)))"
    "(if (and (> rd 0) (or (= rd n) (= (bufget-u8 buffer (+ ofs (- rd 1))) end)))"
    "(bufset-u8 buffer (+ ofs rd) 0)"
    "(progn (yield 10000) (uart-read-until buffer (- n rd) (+ ofs rd) end))"
    ")))",

    "(defun img-buffer-from-bin (x) x)",
};

static bool dynamic_loader(const char *str, const char **code) {
    size_t len = strlen(str);
    for (unsigned int i = 0; i < sizeof(dyn_functions) / sizeof(dyn_functions[0]); i++) {
        const char *name = dyn_functions[i] + 7;
        if (strncmp(str, name, len) == 0 && name[len] == ' ') {
            *code = dyn_functions[i];
            return true;
        }
    }
    return dyn_load(str, code);
}

static void load_extensions(bool main_found) {
    if (!main_found) {
        static const char *events[] = {"event-can-sid", "event-can-eid", "event-data-rx", "event-esp-now-rx",
            "event-ble-rx", "event-wifi-disconnect", "event-cmds-data-tx", "event-touch-int", "event-can2-sid",
            "event-can2-eid", "event-bms-chg-allow", "event-bms-bal-ovr", "event-bms-reset-cnt",
            "event-bms-force-bal", "event-bms-zero-ofs"};
        lbm_add_symbol_const("hw-express", &sym_hw_express);
        lbm_add_symbol_const("size", &sym_size);
        for (unsigned int i = 0; i < sizeof(events) / sizeof(events[0]); i++) {
            lbm_uint sym;
            lbm_add_symbol_const((char*)events[i], &sym);
        }

#define E(name, fun) lbm_add_extension(name, fun);
#define N(id, name) lbm_add_extension(name, ns_##id);
#define F N
#define L(init) init();
#include "express_ext.h"
#undef E
#undef N
#undef F
#undef L
    }

#ifdef DASH_S31
    log_init();
    dash35s_load(main_found);
#else
    if (hw == DASH_35B) {
        dash35b_load(main_found);
    } else {
        dash16_load(main_found);
    }
#endif
    lbm_set_dynamic_load_callback(dynamic_loader);
}

// Start, REPL and events

static bool lisp_image_write(uint32_t w, int32_t ix, bool const_heap) {
    if (const_heap && ix > image_max_ind) {
        image_max_ind = ix;
    }
    if (image_ptr[ix] == w) {
        return true;
    }
    hc3(H_FLASH, (uint32_t)(image_ptr + ix) - DASH_LISP, w, (image_max_ind - ix) * (int)sizeof(lbm_uint));
    return image_ptr[ix] == w;
}

static bool pause_wait(uint32_t num_free, int timeout_ms) {
    if (!running) {
        return false;
    }
    if (num_free > 0) {
        lbm_pause_eval_with_gc(num_free);
    } else {
        lbm_pause_eval();
    }
    while (lbm_get_eval_state() != EVAL_CPS_STATE_PAUSED && timeout_ms > 0) {
        delay_ms(1);
        timeout_ms--;
    }
    return timeout_ms > 0;
}

static void done_callback(eval_context_t *ctx) {
    if (ctx->id == repl_cid) {
        if (tick - repl_time < 500) {
            char output[128];
            lbm_print_value(output, sizeof(output), ctx->r);
            print_cb("> %s", output);
        }
        repl_cid = -1;
        if (repl_buf) {
            lbm_free(repl_buf);
            repl_buf = NULL;
        }
        hc0(H_EVAL_DONE);
    }
    if (ctx->id == main_cid) {
        main_cid = -1;
    }
}

extern const uint32_t guest_id;

// Same as lispif_restart in the firmware, on a chip that was just started
static bool start(bool load_code, bool print) {
    hw = MBOX->hw;
    code_len = (int32_t)MBOX->code_len;
    code_data = (char*)DASH_LISP + (code_len > 0 ? 8 : 0);
    fns = &host_fns;
    if (load_code && code_len <= 0) {
        return false;
    }

    int code_chars = code_len > 0 ? (int)strnlen(code_data, code_len) : 0;
    image_ptr = (lbm_uint*)((uint32_t)(code_data + code_len + 32) & 0xFFFFFFF0);
    uint32_t end = (uint32_t)code_data + DASH_LISP_SIZE;
    end = end > DASH_LISP + DASH_LISP_SIZE ? DASH_LISP + DASH_LISP_SIZE : end;
    if (end <= (uint32_t)image_ptr) {
        print_cb("Not enough space to create image");
        return false;
    }
    uint32_t image_len = ((end - (uint32_t)image_ptr) / sizeof(lbm_uint)) & 0xFFFFFFF0;

    lbm_mutex_init(&rmsg_mutex);
    for (int i = 0; i < RMSG_SLOTS; i++) {
        rmsg_cid[i] = -1;
    }

    uint32_t blocks = MBOX->memory_kb * 16;
    if (!lbm_init(heap, MBOX->heap_cells, memory_array, LBM_MEMORY_SIZE_64BYTES_TIMES_X(blocks),
                  bitmap_array, LBM_MEMORY_BITMAP_SIZE(blocks), GC_STACK_SIZE, PRINT_STACK_SIZE,
                  extension_storage, EXTENSION_STORAGE_SIZE)) {
        print_cb("lbm_init failed");
        return false;
    }

    lbm_set_eval_time_quota(2000);
    lbm_set_usleep_callback(sleep_callback);
    lbm_set_printf_callback(print_cb);
    lbm_set_ctx_done_callback(done_callback);

    lbm_image_init((uint32_t*)image_ptr, image_len, lisp_image_write);
    char version[32];
    snprintf(version, sizeof(version), "%016X-%08X", (unsigned int)guest_id, (unsigned int)DASH_LISP);
    if (!lbm_image_exists() || strcmp(lbm_image_get_version(), version) != 0) {
        print_cb("Preparing new image...");
        for (uint32_t i = 0; i < image_len; i++) {
            lisp_image_write(0xffffffff, (int32_t)i, true);
        }
        image_max_ind = 0;
        lbm_image_create(version);
    }

    lbm_image_boot();
    lbm_add_eval_symbols();
    lbm_eval_init_events(30);

    running = true;
    lbm_pause_eval();
    hc0(H_RUN);
    while (lbm_get_eval_state() != EVAL_CPS_STATE_PAUSED) {
        delay_ms(1);
    }

    bool main_found = main_in_image();
    if (main_found) {
        code_data = "(main)";
    }
    load_extensions(main_found);

    if (load_code) {
        if (print) {
            if (main_found) {
                print_cb("Running main-function");
            } else {
                print_cb("Parsing %d characters", code_chars);
            }
        }
        lbm_create_string_char_channel(&tok_state, &tok, code_data);
        main_cid = lbm_load_and_eval_program_incremental(&tok, "main-u");
    }
    lbm_continue_eval();
    return true;
}

static void print_ctx(eval_context_t *ctx, void *arg1, void *arg2) {
    (void)arg1; (void)arg2;
    char output[128];
    int res = lbm_print_value(output, sizeof(output), ctx->r);
    print_cb("--------------------------------");
    print_cb("ContextID: %u", (unsigned int)ctx->id);
    if (ctx->name) {
        print_cb("Context Name: %s", ctx->name);
    }
    print_cb("Stack SP: %u", (unsigned int)ctx->K.sp);
    print_cb("Stack SP max: %u", (unsigned int)lbm_get_max_stack(&ctx->K));
    print_cb("Result%s: %s", res ? "" : " (trunc)", output);
}

static void print_sym(const char *str) {
    print_cb("[Name: %s, Entry: %s]: %s\n", lbm_symbol_in_flash((char*)str) ? "FLASH" : "L_MEM",
             lbm_symbol_list_entry_in_flash((char*)str) ? "FLASH" : "L_MEM", str);
}

static void print_info(void) {
#define P(fmt, x) print_cb(fmt, (unsigned int)(x))
    lbm_heap_state_t *h = &lbm_heap_state;
    print_cb("--(LISP HEAP)--\n");
    P("Heap size: %u Bytes\n", h->heap_size * 8);
    P("Used cons cells: %d\n", h->heap_size - lbm_heap_num_free());
    P("Free cons cells: %d\n", lbm_heap_num_free());
    P("GC counter: %d\n", h->gc_num);
    P("Recovered: %d\n", h->gc_recovered);
    P("Recovered arrays: %u\n", h->gc_recovered_arrays);
    P("Marked: %d\n", h->gc_marked);
    print_cb("GC SP max: %u (size %u)\n", (unsigned int)lbm_get_max_stack(&h->gc_stack), (unsigned int)h->gc_stack.size);
    P("Global env cells: %u\n", lbm_get_global_env_size());
    print_cb("--(Symbol and Array memory)--\n");
    P("Memory size: %u bytes\n", lbm_memory_num_words() * 4);
    P("Memory free: %u bytes\n", lbm_memory_num_free() * 4);
    P("Longest block free: %u bytes\n", lbm_memory_longest_free() * 4);
    P("Allocated arrays: %u\n", h->num_alloc_arrays);
    P("Symbol table size: %u Bytes\n", lbm_get_symbol_table_size());
    P("Symbol table size flash: %u Bytes\n", lbm_get_symbol_table_size_flash());
    P("Symbol name size: %u Bytes\n", lbm_get_symbol_table_size_names());
    P("Symbol name size flash: %u Bytes\n", lbm_get_symbol_table_size_names_flash());
    print_cb("Extensions: %u, max %u\n", (unsigned int)lbm_get_num_extensions(), (unsigned int)lbm_get_max_extensions());
    int32_t image_size = (int32_t)lbm_image_get_size() - lbm_image_get_write_index();
    print_cb("--(Flash)--\n");
    P("Size       : %d\n", DASH_LISP_SIZE);
    P("Imports    : %d\n", DASH_LISP_SIZE - lbm_image_get_size() * 4);
    P("Const Heap : %d\n", lbm_const_heap_state->next * 4);
    P("Image      : %d\n", image_size * 4);
    P("Free       : %d\n", ((int32_t)lbm_image_get_size() - (int32_t)lbm_const_heap_state->next - image_size) * 4);
    print_cb("ImageVer   : %s\n", lbm_image_get_version());
#undef P
}

static bool command_is(const char *str, const char *name) {
    return strncmp(str, name, strlen(name)) == 0;
}

static bool repl(char *str) {
    if (command_is(str, ":info")) {
        print_info();
    } else if (command_is(str, ":env")) {
        if (pause_wait(0, 1000)) {
            lbm_value *env = lbm_get_global_env();
            char output[128];
            for (int i = 0; i < GLOBAL_ENV_ROOTS; i++) {
                for (lbm_value curr = env[i]; lbm_is_cons(curr); curr = lbm_cdr(curr)) {
                    lbm_print_value(output, sizeof(output), lbm_car(curr));
                    print_cb("  %s", output);
                }
            }
            lbm_continue_eval();
        }
    } else if (command_is(str, ":ctxs")) {
        print_cb("****** Running contexts ******");
        lbm_running_iterator(print_ctx, NULL, NULL);
        print_cb("****** Blocked contexts ******");
        lbm_blocked_iterator(print_ctx, NULL, NULL);
    } else if (command_is(str, ":symbols")) {
        if (pause_wait(0, 1000)) {
            lbm_symrepr_name_iterator(print_sym);
            print_cb(" ");
            lbm_continue_eval();
        }
    } else if (command_is(str, ":pause")) {
        if (pause_wait(30, 1000)) {
            print_cb("Evaluator paused\n");
        }
    } else if (command_is(str, ":continue")) {
        lbm_continue_eval();
    } else if (command_is(str, ":undef ")) {
        if (pause_wait(30, 1000)) {
            print_cb("undefining: %s", str + 7);
            print_cb("%s", lbm_undefine(str + 7) ? "Cleared bindings" : "No definition found");
            lbm_continue_eval();
        }
    } else if (command_is(str, ":verb")) {
        static bool verbose = false;
        verbose = !verbose;
        lbm_set_verbose(verbose);
        print_cb("Verbose errors %s", verbose ? "Enabled" : "Disabled");
    } else if (str[0] == ':') {
        print_cb("This command is not simulated. These are: :info :env :ctxs :symbols :pause :continue :undef :verb");
    } else {
        if (repl_buf) {
            return false; // The last one still runs
        }
        if (!pause_wait(30, 1000)) {
            lbm_continue_eval();
            print_cb("Could not pause");
            return false;
        }
        size_t len = strlen(str) + 1;
        repl_buf = lbm_malloc_reserve(len);
        if (!repl_buf) {
            lbm_continue_eval();
            print_cb("Not enough memory");
            return false;
        }
        memcpy(repl_buf, str, len);
        lbm_create_string_char_channel(&repl_state, &repl_tok, repl_buf);
        repl_time = tick;
        repl_cid = lbm_load_and_eval_expression(&repl_tok);
        lbm_continue_eval();
        return repl_cid > 0;
    }
    hc0(H_EVAL_DONE);
    return true;
}

// Code that is sent while it is read, which takes less memory than a string
static bool stream(const char *str) {
    static lbm_buffered_channel_state_t state;
    static lbm_char_channel_t channel;
    static bool used = false;

    for (int i = 0; used && !state.reader_closed; i++) {
        lbm_channel_writer_close(&channel);
        delay_ms(1);
        if (i >= 1500) {
            print_cb("Reader not closing");
            return false;
        }
    }
    if (!pause_wait(30, 1000)) {
        lbm_continue_eval();
        print_cb("Could not pause");
        return false;
    }

    lbm_create_buffered_char_channel(&state, &channel);
    used = true;
    bool ok = lbm_load_and_eval_program(&channel, "main-s") > 0;
    lbm_continue_eval();

    for (int timeout = 1500; ok && *str;) {
        int res = lbm_channel_write(&channel, *str);
        if (res == CHANNEL_SUCCESS) {
            str++;
        } else if (res == CHANNEL_READER_CLOSED || timeout-- == 0) {
            print_cb(res == CHANNEL_READER_CLOSED ? "Stream closed" : "Stream timed out");
            ok = false;
        } else {
            delay_ms(1);
        }
    }
    lbm_channel_writer_close(&channel);
    if (ok) {
        print_cb("Stream done, starting...");
    }
    return ok;
}

static bool start_flatten_with_gc(lbm_flat_value_t *v, size_t size) {
    if (lbm_start_flatten(v, size)) {
        return true;
    }
    uint32_t gc_last = lbm_heap_state.gc_num;
    lbm_request_gc();
    for (int i = 0; lbm_heap_state.gc_num <= gc_last && i < 3; i++) {
        delay_ms(1);
    }
    return lbm_start_flatten(v, size);
}

// Same as lispif_process_can, lispif_process_custom_app_data and lispif_process_rmsg. False when it was lost.
static bool event(int what, int id, int arg, uint8_t *data, int len) {
    lbm_flat_value_t v;

    if (what == EVENT_RMSG) {
        bool ok = true;
        if (arg < 0 || arg >= RMSG_SLOTS) {
            return ok;
        }
        lbm_mutex_lock(&rmsg_mutex);
        if (rmsg_timeout[arg] > 0 && lbm_timestamp() - rmsg_start[arg] > rmsg_timeout[arg]) {
            rmsg_cid[arg] = -1;
        }
        if (rmsg_cid[arg] >= 0) {
            ok = start_flatten_with_gc(&v, 10 + len);
            if (ok) {
                f_lbm_array(&v, len, data);
                lbm_finish_flatten(&v);
                if (lbm_unblock_ctx(rmsg_cid[arg], &v)) {
                    rmsg_cid[arg] = -1;
                } else {
                    lbm_free(v.buf);
                }
            }
        }
        lbm_mutex_unlock(&rmsg_mutex);
        return ok;
    }

    bool rx = what == EVENT_DATA_RX;
    volatile lbm_cid *cid = rx ? &recv_data_cid : (what == EVENT_CAN_SID ? &recv_sid_cid : &recv_eid_cid);
    lbm_uint sym = rx ? sym_data_rx : (what == EVENT_CAN_SID ? sym_can_sid : sym_can_eid);
    bool block = *cid >= 0;
    if (!block && sym == 0) {
        return true;
    }
    if (!start_flatten_with_gc(&v, (rx ? 30 : 50) + len)) {
        return false;
    }

    if (block) {
        if (!rx) {
            f_cons(&v);
            f_i32(&v, id);
            f_cons(&v);
        }
        f_lbm_array(&v, len, data);
        if (!rx) {
            f_sym(&v, ENC_SYM_NIL);
        }
    } else {
        f_cons(&v);
        f_sym(&v, sym);
        if (!rx) {
            f_cons(&v);
            f_i32(&v, id);
        }
        f_lbm_array(&v, len, data);
    }
    lbm_finish_flatten(&v);

    bool ok = block ? lbm_unblock_ctx(*cid, &v) : lbm_event(&v);
    if (block) {
        *cid = -1;
    }
    if (!ok) {
        lbm_free(v.buf);
    }
    return ok || block;
}

static void stats(bool globals) {
    lbm_heap_state_t *h = &lbm_heap_state;
    MBOX->heap_use = h->gc_num > 0 ? 100.0f * (float)(h->heap_size - h->gc_last_free) / (float)h->heap_size : 0.0f;
    MBOX->mem_use = 100.0f * (float)(lbm_memory_num_words() - lbm_memory_num_free()) / (float)lbm_memory_num_words();

    bool was_paused = lbm_get_eval_state_requested() == EVAL_CPS_STATE_PAUSED;
    if (globals && pause_wait(0, 2000)) {
        lbm_value *env = lbm_get_global_env();
        for (int i = 0; i < GLOBAL_ENV_ROOTS; i++) {
            for (lbm_value c = env[i]; lbm_is_cons(c); c = lbm_cdr(c)) {
                lbm_value kv = lbm_car(c);
                if (lbm_is_symbol(lbm_car(kv)) && lbm_is_number(lbm_cdr(kv))) {
                    double v = lbm_dec_as_double(lbm_cdr(kv));
                    hc2(H_GLOBAL, lbm_get_name_by_symbol(lbm_dec_sym(lbm_car(kv))), &v);
                }
            }
        }
    }
    if (!was_paused) {
        lbm_continue_eval();
    }
}

static void count_thread(eval_context_t *ctx, void *num, void *unused) {
    (void)ctx; (void)unused;
    (*(int*)num)++;
}

static void eval_main(void) {
    lbm_run_eval();
    for (;;) {
        delay_ms(1000);
    }
}

static void command_main(void) {
    for (;;) {
        uint32_t cmd = hc0(H_WAIT);
        bool ok = true;
        switch (cmd) {
        case CMD_START:
            ok = start(MBOX->arg, MBOX->id);
            break;
        case CMD_REPL:
            ok = running && repl((char*)MBOX_DATA);
            break;
        case CMD_STREAM:
            ok = running && stream((const char*)MBOX_DATA);
            break;
        case CMD_EVENT:
            ok = !running || event(MBOX->what, MBOX->id, MBOX->arg, MBOX_DATA, MBOX->len);
            break;
        case CMD_STATS:
            if (running) {
                stats(MBOX->arg);
            }
            break;
        case CMD_NAMES:
            for (lbm_uint i = 0; running && i < lbm_get_num_extensions(); i++) {
                hc1(H_NAME, extension_storage[i].name);
            }
            break;
        case CMD_PAUSE:
            ok = pause_wait(0, 2000);
            break;
        case CMD_THREADS: {
            int num = 0;
            lbm_all_ctxs_iterator(count_thread, &num, NULL);
            MBOX->threads = num;
            MBOX->done = main_cid < 0 && repl_cid < 0;
        } break;
        default:
            break;
        }
        hc1(H_DONE, ok);
    }
}

extern char __rom_start[], __rom_size[], __rom_load[], __data_start[], __data_size[], __data_load[], __tls_base[];

__attribute__((section(".header"), used)) const dash_header_t dash_header = {
    .magic = DASH_MAGIC,
    .version = DASH_VERSION,
    .seg = {{U(__rom_start), U(__rom_load), U(__rom_size)}, {U(__data_start), U(__data_load), U(__data_size)}},
    .command = U(command_main),
    .eval = U(eval_main),
    .command_sp = U(command_stack + sizeof(command_stack)),
    .eval_sp = U(eval_stack + sizeof(eval_stack)),
    .eval_stack_size = EVAL_STACK,
    .tp = U(__tls_base),
    .tick = U(&tick),
    .ctx_running = U(&ctx_running),
    .ctx_id = offsetof(eval_context_t, id),
    .ctx_name = offsetof(eval_context_t, name),
    .ctx_state = offsetof(eval_context_t, state),
    .gc_bit = LBM_THREAD_STATE_GC_BIT,
    .heap_num_free = U(&lbm_heap_state.num_free),
    .heap_least_free = U(&lbm_heap_state.gc_least_free),
    .gc_num = U(&lbm_heap_state.gc_num),
    .mem_num_free = U(&memory_num_free),
    .mem_min_free = U(&memory_min_free),
    .mem_words = U(&memory_size),
};
