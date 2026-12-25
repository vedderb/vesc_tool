#!/usr/bin/env python3
"""Compares the CAN pages with the source code of the firmware.

Usage: check_can.py <bldc> <vesc_express> [git revision of bldc]

- The command IDs in README.md with datatypes.h of both
- The bytes, types and scales of the tables with the code that decodes or sends the messages
- The examples and the Python code of the pages with the real functions of the firmware, which are compiled for this
- The bytes in the pictures of the pages with the tables and with what the firmware sends
"""
import ctypes, os, random, re, struct, subprocess, sys, tempfile
sys.dont_write_bytecode = True
import draw_images

HERE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "can")
BLDC, EXPRESS = sys.argv[1:3]
REV = sys.argv[3] if len(sys.argv) > 3 else None
bad = checked = 0

def check(name, ok, info=""):
    global bad, checked
    checked += 1
    if not ok:
        bad += 1
        print("BAD", name, info)

def source(path, root=BLDC):
    if REV and root == BLDC:
        return subprocess.run(["git", "-C", root, "show", REV + ":" + path], capture_output=True, text=True, check=True).stdout
    return open(os.path.join(root, path)).read()

def function(code, name):
    m = re.search(r"^[a-z][^\n;]*\b%s\([^;{]*\{.*?^\}" % name, code, re.S | re.M)
    assert m, name
    return m.group(0)

pages = {f: open(os.path.join(HERE, f)).read() for f in sorted(os.listdir(HERE)) if f.endswith(".md")}
everything = "\n".join(pages.values())
can, bms, express = source("comm/comm_can.c"), source("bms.c"), source("main/comm_can.c", EXPRESS)
express_bms = source("main/bms.c", EXPRESS)

# Command IDs
ids = lambda code: {n: int(i) for n, i in re.findall(r"(CAN_PACKET_\w+)\s*=\s*(\d+)\s*,", code)}
real = ids(source("datatypes.h"))
listed = {n: int(i) for i, n in re.findall(r"^\| (\d+) \| (CAN_PACKET_\w+) \|", pages["README.md"], re.M)}
check("IDs of the README", listed == real, set(listed.items()) ^ set(real.items()))
check("IDs of VESC Express", ids(source("main/datatypes.h", EXPRESS)) == real)
for name, number in re.findall(r"(CAN_PACKET_\w+) \((\d+)\)", everything):
    check("ID in a heading", real.get(name) == int(number), (name, number))
for number, name in re.findall(r"^\| (\d+) \| (CAN_PACKET_\w+) \|", everything, re.M):
    check("ID in a table", real.get(name) == int(number), (name, number))

# Tables with bytes: name -> [(first byte, last byte, type, scale)]
tables = {}
for page, text in pages.items():
    for part in re.split(r"^#{2,3} ", text, flags=re.M)[1:]:
        names = re.findall(r"CAN_PACKET_\w+", part.split("\n")[0])
        rows = [(a, b, *(c.strip() for c in cells.split("|")[1:3])) for a, b, cells in
                re.findall(r"^\| B(\d)(?: - B(\d))? \|((?:[^|\n]*\|){4})$", part, re.M)]
        for n in names:
            if rows:
                tables[n] = [(int(a), int(b or a), t.strip(), s.strip()) for a, b, t, s in rows]

SIZE = {"int8": 1, "uint8": 1, "int16": 2, "int32": 4, "float32": 4, "int64": 8, "56 bits": 7}
for n, rows in tables.items():
    pos = 0
    for a, b, t, s in rows:
        check("bytes of " + n, a == pos and b - a + 1 == SIZE[t], (a, b, t))
        pos = b + 1

def number(s):
    s = s.strip()
    s = re.sub(r"^D\((.*)\)$", r"\1", s)
    return float(s)

def fields(body, kind):
    """The values that a piece of code reads or appends, as (type, scale)"""
    res = []
    if kind == "get":
        rx = (r"buffer_get_(int16|int32|float16|float32|double64|float32_auto)\(data8,(?: ([^,&]+),)? ?&ind\)(?: / ([\d.e]+))?"
              r"|\(\(float\)\(\((uint8_t)\)data8\[ind\+\+\]\)\) / ([\d.]+)|\(\((int8_t)\)data8\[ind\+\+\]\)|(data8\[(?:ind(?:\+\+)?|0)\])")
        for f, s1, s2, u8, us, i8, raw in re.findall(rx, body):
            if f:
                t = {"float16": "int16", "float32": "int32", "double64": "int64", "float32_auto": "float32"}.get(f, f)
                res.append((t, None if f == "float32_auto" else number(s1 or s2 or "1")))
            elif u8:
                res.append(("uint8", number(us)))
            elif i8:
                res.append(("int8", 1.0))
            else:
                res.append(("uint8", None))
    else:
        rx = (r"buffer_append_(int16|int32|float16|float32|double64|float32_auto)\((.*), &send_index\);|buffer\[send_index\+\+\] =\s*([^;]*);")
        for f, args, raw in re.findall(rx, body):
            if f:
                t = {"float16": "int16", "float32": "int32", "double64": "int64", "float32_auto": "float32"}.get(f, f)
                if f in ("float16", "float32", "double64"):
                    s = number(args.rsplit(",", 1)[1])
                elif f == "float32_auto":
                    s = None
                else:
                    m = re.search(r"\* ([\d.e]+)\)$", args)
                    s = number(m.group(1)) if m else 1.0
                res.append((t, s))
            else:
                m = re.search(r"\* (255)", raw)
                res.append(("int8" if "(int8_t)" in raw else "uint8", number(m.group(1)) if m else None))
    return res

def same(name, found, where):
    doc = tables.get(name)
    if doc is None:
        check("no table for " + name, False, where)
        return
    ok = len(doc) == len(found)
    for (a, b, t, s), (t2, s2) in zip(doc, found):
        s = 1e16 if s == "10^16" else float(s) if s else None
        ok = ok and t == t2 and (s2 is None or s == s2)
    check("table of " + name, ok, "\n   page %s\n   %s %s" % (doc, where, found))

def case(code, name):
    m = re.search(r"case %s:.*?\n(.*?)(?=\n\t+case CAN_PACKET|\n\t+default:)" % name, code, re.S)
    return m.group(1) if m else None

# What the firmware reads
for code, where in ((can, "bldc"), (express, "vesc_express")):
    for n in ["STATUS", "STATUS_2", "STATUS_3", "STATUS_4", "STATUS_6", "PSW_STAT", "GNSS_TIME", "GNSS_LAT", "GNSS_LON", "GNSS_ALT_SPEED_HDOP", "UPDATE_BAUD"]:
        body = case(code, "CAN_PACKET_" + n)
        found = fields(body, "get")
        if n == "PSW_STAT":
            found = found[:3] + [("uint8", None)]
        same("CAN_PACKET_" + n, found, where + " reads")
    check("status 5", fields(case(code, "CAN_PACKET_STATUS_5"), "get") == [("int32", 1.0), ("int16", 10.0)])
    check("adc of io board", fields(case(code, "CAN_PACKET_IO_BOARD_ADC_1_TO_4"), "get") == [("int16", 100.0)])
for n in ["CONF_STORE_CURRENT_LIMITS", "CONF_STORE_CURRENT_LIMITS_IN", "CONF_STORE_FOC_ERPMS", "CONF_STORE_BATTERY_CUT", "UPDATE_PID_POS_OFFSET"]:
    same("CAN_PACKET_" + n, fields(case(can, "CAN_PACKET_" + n), "get"), "bldc reads")
for code, where in ((bms, "bldc"), (express_bms, "vesc_express")):
    process = function(code, "bms_process_can_frame")
    process = process[process.rfind("switch (cmd)"):]
    for n in ["V_TOT", "I", "AH_WH", "SOC_SOH_TEMP_STAT", "HUM", "AH_WH_CHG_TOTAL", "AH_WH_DIS_TOTAL"]:
        same("CAN_PACKET_BMS_" + n, fields(case(process, "CAN_PACKET_BMS_" + n), "get"), where + " reads")
    for n, s in (("V_CELL", 1000.0), ("TEMPS", 100.0)):
        check("bms " + n, fields(case(process, "CAN_PACKET_BMS_" + n), "get") == [("uint8", None)] * 2 + [("int16", s)], where)
        check("page bms " + n, [r[2:] for r in tables["CAN_PACKET_BMS_" + n]] == [("uint8", "1")] * 2 + [("int16", str(int(s)))] * 3)

# What the firmware sends
for i in range(1, 7):
    same("CAN_PACKET_STATUS" + ("" if i == 1 else "_%d" % i), fields(function(can, "comm_can_send_status%d" % i), "append"), "bldc sends")
for f, n in (("detect_apply_all_foc", "DETECT_APPLY_ALL_FOC"), ("conf_current_limits", "CONF_CURRENT_LIMITS"), ("conf_current_limits_in", "CONF_CURRENT_LIMITS_IN"),
             ("conf_foc_erpms", "CONF_FOC_ERPMS"), ("conf_battery_cut", "CONF_BATTERY_CUT"), ("send_update_baud", "UPDATE_BAUD"), ("psw_switch", "PSW_SWITCH"),
             ("io_board_set_output_digital", "IO_BOARD_SET_OUTPUT_DIGITAL"), ("io_board_set_output_pwm", "IO_BOARD_SET_OUTPUT_PWM"), ("update_pid_pos_offset", "UPDATE_PID_POS_OFFSET")):
    same("CAN_PACKET_" + n, fields(function(can, "comm_can_" + f), "append"), "bldc sends")
send = function(bms, "bms_send_status_can")
pieces = re.split(r"comm_can_transmit_eid\(id \| \(\(uint32_t\)(CAN_PACKET_\w+) << 8\)[^\n]*\n", send)
for body, n in zip(pieces[::2], pieces[1::2]):
    if "STATUS" not in n and n != "CAN_PACKET_BMS_BAL":
        same(n, fields(body, "append"), "bldc sends")

# The motor commands
scales = {n: float(s) for n, s in re.findall(r"^\| \d+ \| (CAN_PACKET_SET_\w+) \| int32 \| (\d+) \|", pages["motor-control.md"], re.M)}
check("all motor commands", len(scales) == 9, scales)
for n, s in scales.items():
    found = [f for f in fields(case(can, n), "get") if f[0] == "int32"]
    check("scale of " + n, found == [("int32", s)], found)

# The values of COMM_GET_VALUES
code = source("comm/commands.c")
code = code[code.index("case COMM_GET_VALUES:"):]
code = code[:code.index("reply_func(")]
found = []
for bit, body in re.findall(r"if \(mask & \(\(uint32_t\)1 << (\d+)\)\) \{\n(.*?)\n\t\t\}", code, re.S):
    f = re.findall(r"buffer_append_(\w+)\(send_buffer, .*?(?:, ([\de]+))?, &ind\);", body.split("} else {")[-1]) or [("uint8", "1")]
    t = {"float16": "int16", "float32": "int32"}.get(f[0][0], f[0][0])
    found.append((int(bit), ("%d x " % len(f) if len(f) > 1 else "") + t, float(f[0][1] or 1)))
doc = [(int(b), t, float(s)) for b, t, s in re.findall(r"^\| (\d+) \| [^|]* \| ([^|]*) \| (\d+) \|", pages["long-packets.md"], re.M)]
check("table of COMM_GET_VALUES", doc == found, "\n   page %s\n   code %s" % (doc, found))

# The real functions of the firmware
part = can[can.index("case CAN_PACKET_FILL_RX_BUFFER: {"):can.index("case CAN_PACKET_SET_CURRENT_REL:")]
current = case(can, "CAN_PACKET_SET_CURRENT")
setters = "\n".join(function(can, "comm_can_set_" + n) for n in ("duty", "current", "current_off_delay", "current_brake", "rpm", "pos", "current_rel"))
prog = r'''
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include "util/buffer.h"
#include "util/crc.h"
#define RX_BUFFER_NUM 3
#define RX_BUFFER_SIZE 512
typedef struct {int controller_id;} conf_t; static conf_t conf; static conf_t *app_get_configuration(void) {return &conf;}
enum {%s};
enum {COMM_JUMP_TO_BOOTLOADER = 1, COMM_ERASE_NEW_APP, COMM_WRITE_NEW_APP_DATA, COMM_WRITE_NEW_APP_DATA_LZO = 81, COMM_ERASE_BOOTLOADER = 73};
uint32_t out_id[200]; uint8_t out_data[200][8]; int out_len[200]; int out_num;
uint8_t packet[600]; int packet_len, packet_reply; float set_current, set_delay;
static int comm_can_transmit_eid_replace(uint32_t id, const uint8_t *data, uint8_t len, bool replace, int interface) {
	(void)replace; (void)interface; out_id[out_num] = id; memcpy(out_data[out_num], data, len); out_len[out_num++] = len; return 0; }
static uint8_t rx_buffer[RX_BUFFER_NUM][RX_BUFFER_SIZE]; static int rx_buffer_offset[RX_BUFFER_NUM]; unsigned int rx_buffer_last_id, rx_buffer_response_type;
static void send_packet_wrapper(unsigned char *d, unsigned int l) {(void)d; (void)l;}
static void commands_process_packet(unsigned char *d, unsigned int l, void (*f)(unsigned char*, unsigned int)) {memcpy(packet, d, l); packet_len = l; packet_reply = f != 0;}
static void commands_send_packet_can_last(unsigned char *d, unsigned int l) {memcpy(packet, d, l); packet_len = l; packet_reply = 2;}
static void mc_interface_set_current(float c) {set_current = c;}
static void mc_interface_set_current_off_delay(float c) {set_delay = c;}
static void timeout_reset(void) {}
%s
%s
void decode(int cmd, uint8_t *data8, int len) { int32_t ind = 0; uint8_t crc_low, crc_high, commands_send; bool is_replaced = false;
	switch (cmd) { %s default: break; } }
void decode_current(uint8_t *data8, int len) { int32_t ind = 0; switch (0) { case 0: { %s } }
void own_id(int id) {conf.controller_id = id;}
''' % (", ".join("%s = %d" % x for x in real.items()), function(can, "comm_can_send_buffer"), setters, part, current.replace("} break;", "break; }") if "} break;" in current else current + "\n}")
with tempfile.TemporaryDirectory() as tmp:
    for f in ("util/buffer.c", "util/buffer.h", "util/crc.c", "util/crc.h"):
        os.makedirs(os.path.join(tmp, "util"), exist_ok=True)
        open(os.path.join(tmp, f), "w").write(source(f))
    # The rest of crc.c is for the hardware of the STM32
    crc = source("util/crc.c")
    table = re.search(r"const unsigned short crc16_tab\[\].*?\};", crc, re.S).group(0)
    rolling = function(crc, "crc16_rolling") if "crc16_rolling" in crc else ""
    open(os.path.join(tmp, "util/crc.c"), "w").write(table + "\n" + rolling + "\n" + function(crc, "crc16"))
    open(os.path.join(tmp, "util/crc.h"), "w").write("unsigned short crc16(unsigned char *buf, unsigned int len);")
    open(os.path.join(tmp, "t.c"), "w").write(prog)
    r = subprocess.run(["gcc", "-w", "-shared", "-fPIC", "-I", tmp, "-I", tmp + "/util", "-o", tmp + "/t.so", tmp + "/t.c", tmp + "/util/buffer.c", tmp + "/util/crc.c", "-lm"], capture_output=True, text=True)
    if r.returncode:
        sys.exit("The code of the firmware does not compile here:\n" + r.stderr[:3000])
    lib = ctypes.CDLL(tmp + "/t.so")

def sent():
    n = ctypes.c_int.in_dll(lib, "out_num")
    ids_ = (ctypes.c_uint32 * 200).in_dll(lib, "out_id"); lens = (ctypes.c_int * 200).in_dll(lib, "out_len"); data = ((ctypes.c_uint8 * 8) * 200).in_dll(lib, "out_data")
    res = [(ids_[i], bytes(data[i][:lens[i]])) for i in range(n.value)]
    n.value = 0
    return res

def packet():
    n = ctypes.c_int.in_dll(lib, "packet_len")
    res = bytes((ctypes.c_uint8 * 600).in_dll(lib, "packet")[:n.value])
    n.value = 0
    return res

frame = lambda text: [(int(a, 16), bytes.fromhex(b)) for a, b in re.findall(r"`0x([0-9A-F]{8})` \| `([0-9A-F ]+)`", text)]
f32 = ctypes.c_float
lib.comm_can_set_current(23, f32(10)); lib.comm_can_set_current(23, f32(-10)); lib.comm_can_set_current_brake(23, f32(5)); lib.comm_can_set_duty(23, f32(0.2))
lib.comm_can_set_rpm(23, f32(3000)); lib.comm_can_set_pos(23, f32(90)); lib.comm_can_set_current_rel(23, f32(0.5))
real_frames = sent()
check("examples of motor commands", frame(pages["motor-control.md"]) == real_frames, [(hex(a), b.hex(" ")) for a, b in real_frames])
lib.comm_can_set_current(23, f32(51)); check("example of the scale", sent()[0][1] == bytes.fromhex("0000C738") and "`00 00 C7 38`" in pages["setup.md"])
check("example of status 1", struct.unpack(">ihh", bytes.fromhex("00001AF4007B01C8")) == (6900, 123, 456))

# Long packets: the Python code of the page against the firmware, in both directions
py = {}
exec(re.search(r"```python\n(.*?)```", pages["long-packets.md"], re.S).group(1), py)
rnd = random.Random(1)
for length in list(range(1, 513)):
    payload = bytes(rnd.randrange(256) for _ in range(length))
    mode = rnd.choice((0, 1, 2, 3))
    lib.own_id(42); lib.comm_can_send_buffer(23, payload, length, mode)
    frames = sent()
    check("frames for %d bytes" % length, frames == py["make_frames"](23, 42, payload, mode))
    rx, got = py["Receiver"](23), None
    for i, d in frames:
        got = rx.frame(i, d) or got
        lib.decode(i >> 8, (ctypes.c_uint8 * 10)(*d), len(d))
    check("the example receives %d bytes" % length, got == (42, payload))
    check("the firmware receives %d bytes" % length, packet() == payload)
example = frame(pages["long-packets.md"])
check("example request", example[:1] == py["make_frames"](23, 42, struct.pack(">BI", 50, 1 << 7 | 1 << 8 | 1 << 15)))
reply = struct.pack(">BIihB", 50, 0x8180, 3000, 482, 0)
lib.own_id(23); lib.comm_can_send_buffer(42, reply, len(reply), 1); frames = sent()
check("example reply", example[1:3] == frames[:2] and ("`0x%08X` | `%s`" % (frames[2][0], frames[2][1].hex(" ").upper())) in pages["long-packets.md"], [(hex(a), b.hex(" ").upper()) for a, b in frames])

# The pictures
def drawn(name):
    """The frames in a picture, as (CAN ID, data)"""
    res = []
    # The names are smaller, such as B0, which could be a byte too
    for text in re.findall(r'<text[^>]*font-size="13"[^>]*>([^<]*)<', draw_images.PICTURES["can/img/" + name + ".svg"]()):
        if re.fullmatch(r"0x[0-9A-F]{3,8}", text):
            res.append((int(text, 16), b""))
        elif res and re.fullmatch(r"[0-9A-F]{2}", text):
            res[-1] = (res[-1][0], res[-1][1] + bytes.fromhex(text))
    return res

for name, command, fields_ in draw_images.STATUS:
    check("picture of " + name, command == real[name] and [(a, b, s) for a, b, _, _, s in fields_] == [(a, b, int(s)) for a, b, _, s in tables[name]])
check("picture motor-command", drawn("motor-command") == real_frames[:2], drawn("motor-command"))
check("picture short-packet", drawn("short-packet") == example[:1], drawn("short-packet"))
check("picture split-packet", drawn("split-packet") == frames, drawn("split-packet"))
lib.comm_can_set_current(23, f32(51)); check("picture frame-id", drawn("frame-id") == sent(), drawn("frame-id"))
check("picture lispbm-frame", drawn("lispbm-frame") == [(0x123, struct.pack(">HB", 524, 87))], drawn("lispbm-frame"))
cell = struct.Struct(">BBhhh")
check("picture bms-cells", drawn("bms-cells") == [(real["CAN_PACKET_BMS_V_CELL"] << 8 | 10, d) for d in (
    cell.pack(0, 16, 4100, 4102, 4099), cell.pack(3, 16, 4101, 4100, 4098), cell.pack(15, 16, 4100, 0, 0)[:4])], drawn("bms-cells"))

# IEEE floats of the BMS
lib.buffer_append_float32_auto.argtypes = [ctypes.c_char_p, f32, ctypes.POINTER(ctypes.c_int32)]
for _ in range(2000):
    v = struct.unpack("f", struct.pack("f", rnd.uniform(-1, 1) * 10 ** rnd.randint(-6, 6)))[0]
    b, i = ctypes.create_string_buffer(8), ctypes.c_int32(0)
    lib.buffer_append_float32_auto(b, v, ctypes.byref(i))
    check("float32 is IEEE 754", b.raw[:4] == struct.pack(">f", v), v)

# The off delay
lib.comm_can_set_current_off_delay(23, f32(10), f32(0.5)); d = sent()[0][1]
lib.decode_current((ctypes.c_uint8 * 8)(*d), len(d))
got = f32.in_dll(lib, "set_current").value, f32.in_dll(lib, "set_delay").value
print("10 A with an off delay of 0.5 s is received as %.0f A and %.1f s" % got)

# Links
for page, text in pages.items():
    for target in re.findall(r"\]\(([^)#]+)\)", text):
        check("link in " + page, os.path.exists(os.path.join(HERE, target)), target)
print("%d checks, %d bad" % (checked, bad))
sys.exit(bad != 0)
