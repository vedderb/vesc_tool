#!/usr/bin/env python3
"""Draws the pictures of the documentation and of the help texts of the settings, so that all of them look the same.

draw_images.py          writes <folder>/img/<name>.svg, and the pictures in the descriptions of the settings
draw_images.py --check  only says which pictures differ from what this script draws

VESC Tool draws them with Qt SVG, which knows SVG Tiny 1.2: no style sheets, markers or filters. The colors are those of
the dark theme. KnowledgeBase replaces them in the light theme, so a new color for text or boxes has to be added there.
The pictures are 320 wide, which is about the width of the help panel, and have to be in documentation.qrc.

Those of the settings are in SETTINGS. They are compressed and in the XML file itself, as an image with a data URI that every
version of VESC Tool can show. A new one comes last in the description, and can be moved in the parameter editor of VESC Tool.
"""
import base64, gzip, html, os, re, sys, zlib

HERE = os.path.dirname(os.path.abspath(__file__))
W = 320
BACK, BOX, EDGE, TEXT, MUTED = "#26282c", "#34373d", "#70757f", "#e4e4e4", "#a8adb5"
RED, GREY, YELLOW, GREEN, BLUE, VIOLET = "#e5534b", "#8b929c", "#d9b44a", "#57ab5a", "#539bf5", "#b083f0"
ORANGE, TEAL = "#e0823d", "#39a99b"
ROW = 24


class Picture:
    def __init__(self):
        self.out = []

    def box(self, x, y, w, h, title=None):
        self.out.append('<rect x="%g" y="%g" width="%g" height="%g" rx="6" fill="%s" stroke="%s"/>' % (x, y, w, h, BOX, EDGE))
        if title:
            self.text(x + w / 2, y + 18, title, "middle", bold=True)

    def text(self, x, y, text, anchor="start", color=TEXT, size=13, bold=False):
        self.out.append('<text x="%g" y="%g" text-anchor="%s" fill="%s" font-size="%g"%s>%s</text>' % (
            x, y, anchor, color, size, ' font-weight="bold"' if bold else "",
            text.replace("&", "&amp;").replace("<", "&lt;")))

    def line(self, color, *points, width=3):
        self.out.append('<polyline points="%s" fill="none" stroke="%s" stroke-width="%g" stroke-linecap="round" '
                        'stroke-linejoin="round"/>' % (" ".join("%g,%g" % p for p in points), color, width))

    def dot(self, x, y, color, r=4):
        self.out.append('<circle cx="%g" cy="%g" r="%g" fill="%s"/>' % (x, y, r, color))

    def lamp(self, x, y, color, r=9):
        self.out.append('<circle cx="%g" cy="%g" r="%g" fill="%s" stroke="%s" stroke-width="2"/>' % (x, y, r, BOX, color))
        d = r * 0.7
        self.line(color, (x - d, y - d), (x + d, y + d), width=2)
        self.line(color, (x - d, y + d), (x + d, y - d), width=2)

    def pin(self, x, y, number, name, color):
        """A pin of a numbered connector, with x at the edge of the box that it is in"""
        self.dot(x, y, color)
        if number:
            self.text(x - 94, y + 4, number, color=MUTED)
        self.text(x - 9, y + 4, name, "end")

    def wires(self, top, rows):
        """Straight wires between a box on the left and one on the right, for boxes with a title that start at top"""
        for i, (number, name, there, color) in enumerate(rows):
            row = top + 38 + ROW * i
            self.line(color, (126, row), (204, row))
            self.pin(126, row, number, name, color)
            self.dot(204, row, color)
            self.text(213, row + 4, there)

    def tile(self, x, y, w, h, number, name, color):
        """A pin seen from the front, with its number at the top and its name downwards below that"""
        self.out.append('<rect x="%g" y="%g" width="%g" height="%g" rx="3" fill="%s"/>' % (x + 1, y + 1, w - 2, h - 5, BOX))
        self.out.append('<rect x="%g" y="%g" width="%g" height="17" rx="3" fill="%s"/>' % (x + 1, y + 1, w - 2, color))
        self.text(x + w / 2, y + 14, str(number), "middle", BACK, 12, True)
        self.out.append('<text transform="translate(%g %g) rotate(90)" fill="%s" font-size="12">%s</text>' % (x + w / 2 - 4, y + 23, TEXT, name))

    def legend(self, y, groups):
        """What the colors mean, in two columns. groups: {color: (title, pins)}. Returns the height of the picture."""
        for i, (color, (title, _)) in enumerate(groups.items()):
            left, top = 10 + 150 * (i % 2), y + 19 * (i // 2)
            self.out.append('<rect x="%g" y="%g" width="12" height="12" rx="3" fill="%s"/>' % (left, top, color))
            self.text(left + 18, top + 10, title, size=12)
        return y + 19 * ((len(groups) + 1) // 2) + 4

    def svg(self, height):
        # VESC Tool uses its own font, and other viewers the first that they have
        return ('<svg xmlns="http://www.w3.org/2000/svg" width="%d" height="%d" viewBox="0 0 %d %d" '
                'font-family="Roboto, Arial, sans-serif">\n<rect width="%d" height="%d" rx="8" fill="%s"/>\n%s\n</svg>\n' % (
                    W, height, W, height, W, height, BACK, "\n".join(self.out)))


def wiring(left, parts):
    """Straight wires from the connector on the left to parts on the right.

    parts: (title, [(number of the pin or "", its name, name at the part, color)])
    """
    p, y, spans = Picture(), 10, []
    for title, rows in parts:
        spans.append((y, 30 + ROW * len(rows)))
        y += 30 + ROW * len(rows) + 10
    p.box(10, 10, 116, y - 20, left)
    for (title, rows), (top, height) in zip(parts, spans):
        p.box(204, top, 106, height, title)
        p.wires(top, rows)
    return p.svg(y)


def supply(five="", ground=""):
    return [(five, "5 V", "5 V", RED), (ground, "GND", "GND", GREY)]


def lights():
    """Outputs 1 to 4 of the 39-pin connector, each with a lamp to GND"""
    p = Picture()
    rows = [("18", "Output 1", "Light", YELLOW), ("19", "Output 2", "Left", GREEN),
            ("31", "Output 3", "Right", BLUE), ("32", "Output 4", "Brake", VIOLET)]
    step, first = 30, 54
    last = first + step * len(rows)
    p.box(10, 10, 116, last + 8, "39-pin")
    p.line(GREY, (300, first), (300, last), (126, last))
    for i, (number, name, use, color) in enumerate(rows):
        y = first + step * i
        p.line(color, (126, y), (186, y))
        p.line(GREY, (204, y), (300, y))
        p.lamp(195, y, color)
        p.dot(300, y, GREY, 3)
        p.pin(126, y, number, name, color)
        p.text(212, y - 6, use, size=12, color=MUTED)
    p.pin(126, last, "", "GND", GREY)
    return p.svg(last + 28)


def switches():
    """A switch to plus and a switch to GND, which the library reads in the same way"""
    p, y = Picture(), 10
    for number, name, to, color, line1, line2 in (
            ("26", "Sidestand", "12 V", RED, "Switch to 12 V", "(io-read 26): closed reads 1"),
            ("24", "Neutral", "GND", GREY, "Switch to GND", "(io-read 24): closed reads 1")):
        row = y + 44
        p.box(10, y, 116, 64, "39-pin")
        p.line(YELLOW, (126, row), (178, row))
        p.line(YELLOW, (178, row), (208, row - 14))
        p.dot(178, row, YELLOW)
        p.line(color, (212, row), (262, row))
        p.dot(212, row, color)
        p.pin(126, row, number, name, YELLOW)
        p.text(268, row + 4, to)
        p.text(136, y + 10, line1, size=12, color=MUTED)
        p.text(136, y + 23, line2, size=12, color=MUTED)
        y += 74
    return p.svg(y)


PINS39 = {
    GREEN: ("Switch inputs", {11: "Indicator R", 12: "Indicator L", 13: "Hazard", 24: "Neutral", 25: "Cruise", 26: "Sidestand",
                              37: "Reverse", 38: "Mode", 39: "High beam"}),
    YELLOW: ("Throttle and sensors", {7: "Motor temp.", 8: "Hall 1, RX", 9: "ADC1 throttle", 21: "Hall 2, TX", 22: "ADC2 brake",
                                      34: "Hall 3", 35: "Servo, PPM"}),
    BLUE: ("Switched outputs", {6: "AUX 2", 18: "Output 1", 19: "Output 2", 31: "Output 3", 32: "Output 4"}),
    TEAL: ("SWD, USB and pin 9", {1: "SWCLK", 2: "SWDIO", 14: "USB D+", 15: "USB D-", 27: "Express 9"}),
    RED: ("12 V and 5 V out", {17: "12 V out", 20: "5 V out", 30: "12 V out", 33: "5 V out"}),
    ORANGE: ("Battery and power switch", {28: "Power switch", 29: "Battery plus"}),
    VIOLET: ("CAN-bus", {4: "CAN H", 5: "CAN L"}),
    GREY: ("GND", {3: "GND", 10: "GND", 16: "GND", 23: "GND", 36: "GND"}),
}


def pins39():
    """The 39-pin connector on the controller from the front, with each pin in its place"""
    p, w, h, left, top = Picture(), 23, 101, 10.5, 30
    # The housing with the two tabs and the wider one between them, which show which side is up
    bottom = top + 3 * h
    for x, width in ((62, 16), (142, 36), (242, 16)):
        p.out.append('<rect x="%g" y="8" width="%g" height="20" rx="3" fill="%s" stroke="%s" stroke-width="2"/>' % (x, width, BACK, EDGE))
    p.out.append('<rect x="4" y="18" width="312" height="%g" rx="16" fill="%s" stroke="%s" stroke-width="2"/>' % (bottom - 10, BACK, EDGE))
    for color, (_, pins) in PINS39.items():
        for n, name in pins.items():
            # From right to left, with 1, 14 and 27 to the right
            p.tile(left + w * (12 - (n - 1) % 13), top + h * ((n - 1) // 13), w, h, n, name, color)
    return p.svg(p.legend(bottom + 18, PINS39))


# The ESP32-C3, which most hardware with VESC Express has
PINS_EXPRESS = {
    GREEN: ("Digital, PWM, ADC", {n: "ADC" for n in range(5)}),
    BLUE: ("Digital, PWM", {n: "Digital" for n in (5, 6, 7, 8, 10)}),
    YELLOW: ("Digital, PWM, boot", {9: "Boot"}),
    VIOLET: ("Digital, PWM, UART", {20: "UART RX", 21: "UART TX"}),
    TEAL: ("USB", {18: "USB D-", 19: "USB D+"}),
    GREY: ("Flash, not usable", {n: "Flash" for n in range(11, 18)}),
}


def pins_express():
    """The pins of the ESP32-C3 by their GPIO number, and not as they are on a board"""
    p, w, h = Picture(), 27.5, 82
    for color, (_, pins) in PINS_EXPRESS.items():
        for n, name in pins.items():
            p.tile(8.75 + w * (n % 11), 8 + h * (n // 11), w, h, n, name, color)
    return p.svg(p.legend(8 + 2 * h + 8, PINS_EXPRESS))


NAMES = 14 # Between the lines of a name in a frame


def cells(p, x, y, w, fields, numbers=True):
    """A row of bytes, as in a CAN frame. Returns the y below it.

    w is the width of one byte. fields: (first byte, last byte, lines of text, color[, the bytes in hex]), where a line that
    starts with ~ has a weaker color. The colored part has the numbers of the bytes, unless numbers is False.
    """
    head = 17 if numbers else 5
    data = 18 if any(len(f) > 4 for f in fields) else 0
    h = head + data + NAMES * max(len(f[2]) for f in fields) + 6
    for first, last, lines, color, *values in fields:
        left, width = x + w * first, w * (last - first + 1)
        p.out.append('<rect x="%g" y="%g" width="%g" height="%g" rx="3" fill="%s"/>' % (left + 1, y, width - 2, h, BOX))
        p.out.append('<rect x="%g" y="%g" width="%g" height="%g" rx="3" fill="%s"/>' % (left + 1, y, width - 2, head, color))
        if numbers:
            p.text(left + width / 2, y + 13, "B%d" % first + (" - B%d" % last if last > first else ""), "middle", BACK, 12, True)
        for i, value in enumerate(values[0].split() if values else []):
            p.text(left + w * (i + 0.5), y + head + 16, value, "middle")
        for i, line in enumerate(lines):
            p.text(left + width / 2, y + head + data + 12 + NAMES * i, line.lstrip("~"), "middle", MUTED if line[:1] == "~" else TEXT, 12)
    return y + h


def frame(p, y, title, can_id, fields):
    """A CAN frame with its ID above the data"""
    p.text(11, y + 12, title, size=12, color=MUTED)
    p.text(W - 11, y + 12, can_id, "end", bold=True)
    return cells(p, 10, y + 18, 37.5, fields)


def frame_id():
    """The parts of a CAN ID, and the data with the highest byte first"""
    p = Picture()
    p.text(11, 22, "CAN ID, 29 bits", size=12, color=MUTED)
    p.text(W - 11, 22, "0x00000117", "end", bold=True)
    for x, w, bits, value, name, color in ((10, 110, "28 - 16", "0", "Always 0", GREY), (120, 95, "15 - 8", "0x01", "Command 1", BLUE),
                                           (215, 95, "7 - 0", "0x17", "Device 23", GREEN)):
        p.out.append('<rect x="%g" y="28" width="%g" height="55" rx="3" fill="%s"/>' % (x + 1, w - 2, BOX))
        p.out.append('<rect x="%g" y="28" width="%g" height="17" rx="3" fill="%s"/>' % (x + 1, w - 2, color))
        p.text(x + w / 2, 41, bits, "middle", BACK, 12, True)
        p.text(x + w / 2, 61, value, "middle")
        p.text(x + w / 2, 77, name, "middle", size=12)
    p.text(11, 104, "Data, up to 8 bytes", size=12, color=MUTED)
    y = cells(p, 10, 110, 37.5, [(0, 3, ["51 A × 1000 = 51000", "~highest byte first"], YELLOW, "00 00 C7 38")])
    return p.svg(y + 10)


def motor_command():
    p = Picture()
    y = frame(p, 10, "Command 1 to VESC ID 23", "0x00000117", [(0, 3, ["10 A × 1000 = 10000"], YELLOW, "00 00 27 10")])
    y = frame(p, y + 10, "The same with a negative current", "0x00000117", [(0, 3, ["-10 A × 1000 = -10000"], YELLOW, "FF FF D8 F0")])
    return p.svg(y + 10)


# The bytes, names, units and scales of the status messages, which check_can.py compares with the tables of the page
STATUS = (
    ("CAN_PACKET_STATUS", 9, [(0, 3, "Speed", "ERPM", 1), (4, 5, "Motor current", "A", 10), (6, 7, "Duty cycle", "", 1000)]),
    ("CAN_PACKET_STATUS_2", 14, [(0, 3, "Charge used", "Ah", 10000), (4, 7, "Charge regenerated", "Ah", 10000)]),
    ("CAN_PACKET_STATUS_3", 15, [(0, 3, "Energy used", "Wh", 10000), (4, 7, "Energy regenerated", "Wh", 10000)]),
    ("CAN_PACKET_STATUS_4", 16, [(0, 1, "MOSFET temperature", "°C", 10), (2, 3, "Motor temperature", "°C", 10),
                                 (4, 5, "Input current", "A", 10), (6, 7, "PID position", "°", 50)]),
    ("CAN_PACKET_STATUS_5", 27, [(0, 3, "Tachometer", "steps", 1), (4, 5, "Input voltage", "V", 10), (6, 7, "Reserved", "", 1)]),
    ("CAN_PACKET_STATUS_6", 58, [(0, 1, "ADC1", "V", 1000), (2, 3, "ADC2", "V", 1000), (4, 5, "ADC3", "V", 1000), (6, 7, "PPM", "", 1000)]),
)


def status_messages():
    p, y = Picture(), 10
    for i, (_, number, fields) in enumerate(STATUS):
        shown = []
        for (first, last, name, unit, scale), color in zip(fields, (YELLOW, GREEN, BLUE, VIOLET)):
            lines = name.split(" ") if last - first < 3 else [name]
            if name != "Reserved":
                lines.append("~" + (unit + " × %d" % scale if scale > 1 else unit).strip())
            shown.append((first, last, lines, color if name != "Reserved" else GREY))
        y = frame(p, y, "Status %d, command %d" % (i + 1, number), "0x%08X" % (number << 8 | 23), shown) + 10
    return p.svg(y)


PAYLOAD = "32 00 00 81 80 00 00 0B B8 01 E2 00".split() # The reply in the example of the page


def short_packet():
    p = Picture()
    y = frame(p, 10, "Command 8 to VESC ID 23", "0x00000817", [
        (0, 0, ["From", "ID 42"], GREEN, "2A"), (1, 1, ["Mode"], VIOLET, "00"), (2, 6, ["Payload", "~1 to 6 bytes"], YELLOW, "32 00 00 81 80")])
    return p.svg(y + 10)


def split_packet():
    """A payload of 12 bytes in three frames"""
    p = Picture()
    p.text(11, 22, "Payload of 12 bytes", size=12, color=MUTED)
    cells(p, 10, 28, 25, [(0, 6, ["Bytes 0 to 6"], YELLOW, " ".join(PAYLOAD[:7])), (7, 11, ["Bytes 7 to 11"], BLUE, " ".join(PAYLOAD[7:]))], False)
    y = frame(p, 82, "Command 5: first piece", "0x0000052A", [(0, 0, ["From", "byte 0"], GREY, "00"), (1, 7, ["Bytes 0 to 6"], YELLOW, " ".join(PAYLOAD[:7]))])
    y = frame(p, y + 10, "Command 5: next piece", "0x0000052A", [(0, 0, ["From", "byte 7"], GREY, "07"), (1, 5, ["Bytes 7 to 11"], BLUE, " ".join(PAYLOAD[7:]))])
    y = frame(p, y + 10, "Command 7: the end", "0x0000072A", [(0, 0, ["From", "ID 23"], GREEN, "17"), (1, 1, ["Mode"], VIOLET, "01"),
                                                              (2, 3, ["Length", "12"], ORANGE, "00 0C"), (4, 5, ["CRC16"], TEAL, "2F 07")])
    return p.svg(y + 10)


def bms_cells():
    """The first and the last frames with the cell voltages of a battery with 16 cells"""
    p, y = Picture(), 10
    for title, first, volts in (("First frame", 0, (4.1, 4.102, 4.099)), ("Next frame", 3, (4.101, 4.1, 4.098)), ("Last frame", 15, (4.1,))):
        shown = [(0, 0, ["First", "cell"], GREY, "%02X" % first), (1, 1, ["Cells"], VIOLET, "10")]
        for i, (v, color) in enumerate(zip(volts, (YELLOW, GREEN, BLUE))):
            raw = "%04X" % round(v * 1000)
            shown.append((2 + 2 * i, 3 + 2 * i, ["Cell %d" % (first + i), "~%.3f V" % v], color, raw[:2] + " " + raw[2:]))
        y = frame(p, y, title, "0x%08X" % (41 << 8 | 10), shown) + 10
    return p.svg(y)


def lispbm_frame():
    p = Picture()
    y = frame(p, 10, "Standard ID", "0x123", [(0, 1, ["Voltage", "52.4 V × 10"], YELLOW, "02 0C"), (2, 2, ["SOC", "87 %"], GREEN, "57")])
    return p.svg(y + 10)


def can_wiring():
    """Devices on the two wires of the bus"""
    p, high, low = Picture(), 104, 122
    p.line(YELLOW, (40, high), (300, high))
    p.line(GREEN, (24, low), (284, low))
    for x, y, lines in ((10, 10, ("Motor", "controller")), (114, 10, ("Motor", "controller")), (218, 10, ("VESC", "Express")),
                        (36, 152, ("BMS",)), (192, 152, ("Display",))):
        up = y > low
        p.box(x, y, 92, 62)
        for i, line in enumerate(lines):
            p.text(x + 46, y + (46 if up and len(lines) == 1 else 38 if up else 20) + 16 * i, line, "middle", bold=True)
        side = y if up else y + 62
        for dx, name, wire, color in ((22, "CAN-L", low, GREEN), (68, "CAN-H", high, YELLOW)):
            p.line(color, (x + dx, side), (x + dx, wire))
            p.dot(x + dx, side, color)
            p.dot(x + dx, wire, color)
            p.text(x + dx, side + (18 if up else -10), name, "middle", size=12, color=MUTED)
    return p.svg(224)


def plot(p, top, height, xs, ys, areas, marks, names, faults=()):
    """Curves that fall or rise between the values of settings. Returns the y below it.

    xs, ys: the first and the last value on the axes. areas: (points, color, lines of text, x and y of the text)
    marks: (x, lines of text below[, True for the setting that the picture is about]). names: what the axes show, up and to the right. faults: (first x, last x) where the motor is off
    """
    left, right, bottom = 12, W - 12, top + 20 + height
    px = lambda x: round(left + (right - left) * (x - xs[0]) / (xs[1] - xs[0]), 1)
    py = lambda y: round(bottom - height * (y - ys[0]) / (ys[1] - ys[0]), 1)
    p.out.append('<rect x="%g" y="%g" width="%g" height="%g" fill="%s"/>' % (left, top + 20, right - left, height, BOX))
    for a, b in faults:
        p.out.append('<rect x="%g" y="%g" width="%g" height="%g" fill="%s" fill-opacity="0.35"/>' % (px(a), top + 20, px(b) - px(a), height, RED))
    for points, color, _, _ in areas:
        line = [(px(x), py(y)) for x, y in points]
        p.out.append('<polygon points="%s" fill="%s" fill-opacity="0.2"/>' % (
            " ".join("%g,%g" % q for q in [(line[0][0], py(0))] + line + [(line[-1][0], py(0))]), color))
    for x, lines, *this in marks:
        color = YELLOW if any(this) else MUTED
        p.out.append('<line x1="%g" y1="%g" x2="%g" y2="%g" stroke="%s"%s/>' % (
            px(x), top + 20, px(x), bottom, color, ' stroke-width="2"' if any(this) else ' stroke-dasharray="4 3"'))
        for i, line in enumerate(lines):
            p.text(px(x), bottom + 16 + NAMES * i, line, "middle", color if any(this) else TEXT, 12, any(this))
    p.line(EDGE, (left, py(0)), (right, py(0)), width=2)
    for points, color, lines, at in areas:
        p.line(color, *((px(x), py(y)) for x, y in points))
        for i, line in enumerate(lines):
            p.text(px(at[0]), py(at[1]) + 4 + NAMES * i, line, "middle", size=12)
    p.text(left, top + 13, names[0], size=12, color=MUTED)
    p.text(right, top + 13, names[1], "end", size=12, color=MUTED)
    return bottom + 10 + NAMES * max(len(m[1]) for m in marks)


def temperature(marks, decrease=False):
    """The current of a hot controller or motor. The positions are those of the default settings: 85 and 100 °C, and 0.15 earlier"""
    start, end = 85 - 0.15 * (85 - 25), 100 - 0.15 * (100 - 25)
    p = Picture()
    y = plot(p, 8, 110, (66, 106), (0, 1.12), [
        ([(66, 1), (85, 1), (100, 0)], BLUE, ["Braking"], (96, 0.72)),
        ([(66, 1), (start, 1), (end, 0)], GREEN, ["Acceleration"], (71, 0.45))],
        [(x, lines) for x, lines in zip((start, 85, end, 100), marks) if lines], ("Highest motor current", "Temperature"), [(100, 106)])
    if decrease:
        # From the line for braking to the one for acceleration, half way down
        a, b = 12 + 296 * (92.5 - 66) / 40, 12 + 296 * ((start + end) / 2 - 66) / 40
        level = 138 - 110 * 0.5 / 1.12
        p.line(YELLOW, (a - 3, level), (b + 4, level), width=2)
        p.line(YELLOW, (b + 9, level - 5), (b + 4, level), (b + 9, level + 5), width=2)
        p.text((a + b) / 2 + 15, level + 16, "Decrease", "middle", YELLOW, 12, True)
    return p.svg(y + 4)


def battery(this=""):
    """The battery current near the ends of the voltage range"""
    p = Picture()
    y = plot(p, 8, 130, (0, 100), (-1.2, 1.2), [
        ([(8, 0), (23, 0), (38, 1), (92, 1)], GREEN, ["Acceleration"], (49.8, 0.5)),
        ([(8, -1), (61.5, -1), (76.5, 0), (92, 0)], BLUE, ["Braking"], (49.8, -0.5))],
        [(x, name.split("\n"), name.replace("\n", " ") == this) for x, name in (
            (8, "Min.\nInput V."), (23, "Cutoff\nEnd"), (38, "Cutoff\nStart"), (61.5, "Regen\nStart"), (76.5, "Regen\nEnd"), (92, "Max.\nInput V."))],
        ("Highest battery current", "Battery voltage"), [(0, 8), (92, 100)])
    return p.svg(y + 4)


def adc_range(this):
    """The throttle for the voltage on ADC1, with a control type that is not centered. Outside of Abs Min and Max the motor stops"""
    p = Picture()
    y = plot(p, 8, 110, (0, 100), (0, 1.12), [([(12, 0), (30, 0), (72, 1), (88, 1)], GREEN, ["Throttle"], (62, 0.35))],
             [(x, name.split(" "), name == this) for x, name in ((12, "Abs Min"), (30, "Start"), (72, "End"), (88, "Abs Max"))],
             ("0 to 100 %", "Voltage on ADC1"), [(0, 12), (88, 100)])
    return p.svg(y + 4)


def throttle_expo():
    """The curve of utils_throttle_curve in the firmware with the mode Polynomial, which is the default, and -200, 0 and 200 %"""
    def curve(c):
        xs = [i / 20 for i in range(21)]
        return [(x, 1 - (1 - x) / (1 + c * x) if c >= 0 else x / (1 - c * (1 - x))) for x in xs]
    p = Picture()
    y = plot(p, 8, 130, (0, 1), (0, 1.08), [], [(0.5, ["Half throttle"])], ("Output", "Throttle"))
    for c, color, name, x, at in ((2, BLUE, "Positive", 0.2, 0.75), (0, MUTED, "0", 0.66, 0.53), (-2, GREEN, "Negative", 0.72, 0.2)):
        p.line(color, *((round(12 + 296 * u, 1), round(158 - 130 * v / 1.08, 1)) for u, v in curve(c)), width=3 if c else 2)
        p.text(12 + 296 * x, 158 - 130 * at / 1.08, name, "middle", size=12)
    return p.svg(y + 4)


def led_blinks():
    """The red LED with a fault that has the code 4: on and off for 0.25 s each, and 0.5 s more after the last blink"""
    p, x, unit = Picture(), 14.0, 15.5
    p.text(12, 22, "Fault code 4: ABS over current", size=12, color=MUTED)
    p.out.append('<rect x="12" y="34" width="296" height="30" rx="3" fill="%s"/>' % BOX)
    for part in range(2):
        for blink in range(4):
            p.out.append('<rect x="%g" y="38" width="%g" height="22" rx="3" fill="%s"/>' % (x, unit, RED))
            x += 2 * unit
        middle = x - 4.5 * unit
        p.text(middle, 82, "4 blinks", "middle", size=12)
        if part == 0:
            p.text(x + unit / 2, 82, "Pause", "middle", size=12)
        x += 2 * unit
    return p.svg(94)


def sampled_trigger():
    """What T Start and T Fault record: Samp samples before the trigger, and the rest of the 1000 after it"""
    p, y = Picture(), 34
    p.text(12, 22, "Samp = 600", size=12, color=MUTED)
    p.text(W - 12, 22, "1000 samples", "end", size=12, color=MUTED)
    for x, w, color, lines in ((12, 177, BLUE, ("600 samples", "before the trigger")), (190, 118, GREEN, ("400 samples", "after it"))):
        p.out.append('<rect x="%g" y="%g" width="%g" height="46" rx="3" fill="%s"/>' % (x, y, w, BOX))
        p.out.append('<rect x="%g" y="%g" width="%g" height="5" rx="2" fill="%s"/>' % (x, y, w, color))
        for i, line in enumerate(lines):
            p.text(x + w / 2, y + 21 + NAMES * i, line, "middle", size=12)
    p.line(RED, (189.5, y - 5), (189.5, y + 52))
    p.text(189.5, y + 68, "Fault, or start of the motor", "middle", size=12)
    return p.svg(y + 80)


def encoder_lines():
    """The angle of an encoder in Realtime Data, while the motor is turned two turns by hand"""
    p, y = Picture(), 8
    good = [(i / 60 * 2, (i / 30) % 1) for i in range(60)]
    jumps = [(x, min(max(a + {7: 0.45, 13: -0.3, 21: 0.4, 22: -0.35, 38: 0.4, 47: 0.45, 54: -0.5}.get(i, 0), 0), 1)) for i, (x, a) in enumerate(good)]
    for title, color, points in (("Good: from 0 to 360 degrees once per turn", GREEN, good), ("Jumps: a bad signal", RED, jumps),
                                 ("ABI: Encoder counts is 4 times too low", RED, [(i / 240 * 2, (i / 30) % 1) for i in range(240)])):
        p.text(12, y + 13, title, size=12, color=MUTED)
        p.out.append('<rect x="12" y="%g" width="296" height="44" rx="3" fill="%s"/>' % (y + 20, BOX))
        p.out.append('<line x1="160" y1="%g" x2="160" y2="%g" stroke="%s" stroke-dasharray="4 3"/>' % (y + 20, y + 64, MUTED))
        p.line(color, *((round(12 + 148 * x, 1), round(y + 60 - 36 * a, 1)) for x, a in points), width=2)
        y += 72
    p.text(86, y + 12, "First turn", "middle", size=12)
    p.text(234, y + 12, "Second turn", "middle", size=12)
    return p.svg(y + 22)


def minim_outputs():
    p, step, first = Picture(), 30, 54
    rows = (("Output 1", "Headlight", YELLOW), ("Output 2", "Brake light", GREEN), ("Output 3", "Indicator", BLUE))
    last = first + step * len(rows)
    p.box(10, 10, 116, last + 8, "Minim")
    p.line(GREY, (300, first), (300, last), (126, last))
    for i, (name, use, color) in enumerate(rows):
        y = first + step * i
        p.line(color, (126, y), (186, y))
        p.line(GREY, (204, y), (300, y))
        p.lamp(195, y, color)
        p.dot(300, y, GREY, 3)
        p.pin(126, y, "", name, color)
        p.text(212, y - 6, use, size=12, color=MUTED)
    p.pin(126, last, "", "GND", GREY)
    return p.svg(last + 28)


# The connectors of VESC Labs: the number, name and color of each pin, in the order in which they are
PORT = ((1, "GND", GREY), (2, "Hall 3", BLUE), (3, "Hall 2", GREEN), (4, "Hall 1", YELLOW), (5, "Temp", VIOLET), (6, "5 V", RED))
PPM = ((1, "GND", GREY), (2, "5 V", RED), (3, "Signal", ORANGE))
UART = ((1, "5 V", RED), (2, "3.3 V", None), (3, "GND", GREY), (4, "ADC1", None), (5, "TX", GREEN), (6, "RX", YELLOW), (7, "ADC2", None),
        (8, "", None))
ABI = ((1, "GND"), (2, "A"), (3, "B"), (4, "Z"), (5, "PWM"), (6, "Temp"), (7, "5 V"))
ABI_HALL = ((1, "GND"), (2, "H1"), (3, "H2"), (4, "H3"), (5, "Temp"), (6, "5 V"))
SIN_COS = ((1, "GND"), (2, "Sin"), (3, "Cos"), (4, "Vref"), (5, "Temp"), (6, "5 V"))


def parts(*names):
    """Something without a connector of its own, with its wires next to the pins of the sensor port"""
    return tuple(("", name) for name in names)


def connectors(left, right, wires):
    """Connectors with all pins in their places, and the wires between them.

    left: [(title, pins with colors)], right: (title, pins), wires: {pin to the left: pin to the right}. A name that is there
    more than once is the first of them.
    """
    p, y, places, there = Picture(), 10, {}, {}
    for title, pins in left:
        p.box(10, y, 116, 30 + ROW * len(pins), title)
        for i, (number, name, color) in enumerate(pins):
            if name in wires and name not in places:
                places[name] = number, y + 38 + ROW * i, color
            else:
                p.text(32, y + 42 + ROW * i, str(number), color=MUTED)
                p.text(117, y + 42 + ROW * i, name, "end", color=MUTED)
        y += 40 + ROW * len(pins)
    height = 30 + ROW * len(right[1])
    p.box(204, 10, 106, height, right[0])
    for i, (number, name) in enumerate(right[1]):
        there.setdefault(name, 48 + ROW * i)
        color = TEXT if name in wires.values() else MUTED
        p.text(213, 52 + ROW * i, name, color=color)
        p.text(302, 52 + ROW * i, str(number), "end", color=MUTED)
    for name, to in wires.items():
        # Wires that go up change their row a bit earlier than those that go down, so that they cross and do not cover each other
        (number, start, color), end = places[name], there[to]
        x = 140 if end < start else 154
        points = ((126, start), (204, end)) if start == end else ((126, start), (x, start), (x + 36, end), (204, end))
        p.line(BACK, *points, width=7)
        p.line(color, *points)
    for name, to in wires.items():
        number, start, color = places[name]
        p.pin(126, start, str(number), name, color)
        p.dot(204, there[to], color)
    return p.svg(max(y, height + 20))


def sensor_port():
    """The pins of the sensor port, and where it is on each controller"""
    p, s = Picture(), 7

    def strip(x, y, pins, down=False):
        for i, (_, _, color) in enumerate(pins):
            p.out.append('<rect x="%g" y="%g" width="%g" height="%g" fill="%s"/>' % (
                (x, y + s * i, s + 3, s - 1, color) if down else (x + s * i, y, s - 1, s + 3, color)))

    def controller(x, y, w, h, name, ty, phases=(), pads=(), xt90=None):
        for dx in phases:
            p.line(EDGE, (x + dx, y - 11), (x + dx, y), width=6)
        p.box(x, y, w, h)
        for dx, dy in pads:
            p.out.append('<circle cx="%g" cy="%g" r="2.6" fill="none" stroke="%s" stroke-width="2"/>' % (x + dx, y + dy, EDGE))
        if xt90 is not None:
            p.out.append('<rect x="%g" y="%g" width="24" height="12" rx="2" fill="%s"/>' % (x + xt90, y + h - 6, EDGE))
        p.text(x + w / 2, y + ty, name, "middle", bold=True)

    for i, (number, name, color) in enumerate(PORT):
        x = 10 + 50 * i
        p.out.append('<rect x="%g" y="10" width="48" height="42" rx="3" fill="%s"/>' % (x + 1, BOX))
        p.out.append('<rect x="%g" y="10" width="48" height="17" rx="3" fill="%s"/>' % (x + 1, color))
        p.text(x + 25, 23, str(number), "middle", BACK, 12, True)
        p.text(x + 25, 44, name, "middle", size=12)
    back, ppm = PORT[::-1], PPM[::-1]
    controller(10, 76, 78, 120, "Minim", 66, pads=((26, 108), (44, 108), (62, 108)))
    strip(18, 106, back)
    controller(98, 76, 78, 120, "Classic", 66, phases=(54, 63, 72), xt90=8)
    strip(104, 82, PORT)
    p.text(145, 171, "PPM", "end", size=12, color=MUTED)
    strip(149, 162, ppm)
    controller(186, 76, 124, 90, "Classic+", 46, phases=(20, 58, 96), xt90=12)
    strip(294, 82, back, True)
    p.text(248, 158, "PPM", "end", size=12, color=MUTED)
    strip(252, 140, ppm, True)
    p.out.append('<rect x="268" y="160" width="24" height="12" rx="2" fill="%s"/>' % EDGE)
    six = (7, 15, 23, 122, 130, 138)
    controller(10, 222, 145, 78, "Duet", 50, phases=six, xt90=60)
    p.text(121, 288, "PWM", "end", size=12, color=MUTED)
    strip(125, 279, ppm)
    controller(165, 222, 145, 92, "Duet XS", 50, pads=tuple((dx, 11) for dx in six))
    strip(256, 293, ppm)
    p.text(252, 302, "PPM", "end", size=12, color=MUTED)
    for x in (39, 85, 194, 240):
        strip(x, 228, PORT)
    return p.svg(324)


# Battery current in A until the hottest contact is at 110 °C: one XT90 with new and worn contacts, and two of them. Rounded down, and
# the lowest of Classic, Pronto and Duet for one. From the simulation in the XT90 paper of VESC Labs, December 2026
XT90 = (("5 s", 230, 140, 430, 260), ("10 s", 190, 120, 360, 225), ("30 s", 150, 100, 285, 185), ("1 min", 130, 90, 245, 165),
        ("3 min", 100, 75, 200, 140), ("Continuous", 85, 65, 160, 125))


def xt90(two=False):
    """How much battery current one XT90 or the two of the Classic+ take, and for how long"""
    p, xs, bottom = Picture(), (32, 80, 128, 176, 224, 282), 180
    y = lambda a: round(bottom - (0.305 if two else 0.57) * a, 1)
    p.text(12, 21, "Two XT90, Classic+: battery current" if two else "One XT90: battery current", size=12, color=MUTED)
    p.text(W - 12, 21, "How long", "end", size=12, color=MUTED)
    p.out.append('<rect x="12" y="28" width="296" height="%g" fill="%s"/>' % (bottom - 28, BOX))
    p.line(EDGE, (12, bottom), (W - 12, bottom), width=2)
    for i, color, up, name, at in ((1, GREEN, -9, "New contacts", (218, 68)), (2, ORANGE, 18, "Worn contacts", (78, 158))):
        points = [(x, y(row[i + 2 * two])) for x, row in zip(xs, XT90)]
        p.line(color, *points)
        p.text(*at, name, "middle", color, 12, True)
        for (x, top), row in zip(points, XT90):
            p.dot(x, top, color)
            p.text(x, top + up, "%d A" % row[i + 2 * two], "middle", size=12)
    for x, row in zip(xs, XT90):
        p.text(min(x, 276), bottom + 17, row[0], "middle", size=12)
    return p.svg(bottom + 26)


# Wires of the pictures on the page about encoder connections. check_ui.py compares them with its tables.
ENCODERS = {
    "hall-sensors": ([("Sensor port", PORT)], ("Motor", parts("GND", "Hall sensor", "Hall sensor ", "Hall sensor  ", "Temp. sensor", "5 V")), {
        "GND": "GND", "Hall 3": "Hall sensor", "Hall 2": "Hall sensor ", "Hall 1": "Hall sensor  ", "Temp": "Temp. sensor", "5 V": "5 V"}),
    "abi": ([("Sensor port", PORT), ("PPM input", PPM)], ("ABI encoder", ABI), {
        "GND": "GND", "Hall 3": "Z", "Hall 2": "B", "Hall 1": "A", "Temp": "Temp", "5 V": "5 V", "Signal": "PWM"}),
    "abi-i2c": ([("IO or AUX", UART)], ("ABI encoder", ABI[::-1]), {"5 V": "5 V", "GND": "GND", "TX": "B", "RX": "A"}),
    "abi-hall": ([("Sensor port", PORT)], ("ABI encoder", ABI_HALL), {
        "GND": "GND", "Hall 3": "H1", "Hall 2": "H2", "Hall 1": "H3", "Temp": "Temp", "5 V": "5 V"}),
    "sin-cos": ([("Sensor port", PORT)], ("Sin/cos", SIN_COS), {"GND": "GND", "Hall 2": "Cos", "Hall 1": "Sin", "Temp": "Temp", "5 V": "5 V"}),
    "as5047": ([("Sensor port", PORT)], ("AS5047", parts("GND", "CS", "MISO", "SCK", "", "5 V")), {
        "GND": "GND", "Hall 3": "CS", "Hall 2": "MISO", "Hall 1": "SCK", "5 V": "5 V"}),
}


PICTURES = {
    "can/img/wiring.svg": can_wiring,
    "can/img/frame-id.svg": frame_id,
    "can/img/motor-command.svg": motor_command,
    "can/img/status-messages.svg": status_messages,
    "can/img/short-packet.svg": short_packet,
    "can/img/split-packet.svg": split_packet,
    "can/img/bms-cells.svg": bms_cells,
    "can/img/lispbm-frame.svg": lispbm_frame,
    "encoders/img/sensor-port.svg": sensor_port,
    **{"encoders/img/%s.svg" % name: (lambda drawn=drawn: connectors(*drawn)) for name, drawn in ENCODERS.items()},
    "faults/img/led-blinks.svg": led_blinks,
    "faults/img/temperature.svg": lambda: temperature((("76",), ("85",), ("89",), ("100 °C",))),
    "faults/img/battery-voltage.svg": battery,
    "data-analysis/img/sampled-trigger.svg": sampled_trigger,
    "data-analysis/img/encoder-lines.svg": encoder_lines,
    "controllers/img/minim-outputs.svg": minim_outputs,
    "controllers/img/xt90.svg": xt90,
    "controllers/img/xt90-classic-plus.svg": lambda: xt90(True),
    "controllers/img/39-pin-map.svg": pins39,
    "controllers/img/39-pin-throttle.svg": lambda: wiring("39-pin", [
        ("Throttle", [("20", "5 V", "5 V", RED), ("9", "ADC1", "Signal", YELLOW), ("10", "GND", "GND", GREY)]),
        ("Brake", [("33", "5 V", "5 V", RED), ("22", "ADC2", "Signal", GREEN), ("23", "GND", "GND", GREY)])]),
    "controllers/img/39-pin-sensors.svg": lambda: wiring("39-pin", [("Motor", supply("20", "10") + [
        ("8", "Hall 1", "Hall", YELLOW), ("21", "Hall 2", "Hall", GREEN), ("34", "Hall 3", "Hall", BLUE),
        ("7", "Temp", "Temp. sensor", VIOLET)])]),
    "controllers/img/39-pin-lights.svg": lights,
    "controllers/img/39-pin-switches.svg": switches,
    "controllers/img/express-pins.svg": pins_express,
}

TEMPERATURES = (None, ("Cutoff", "Start"), None, ("Cutoff", "End"))
SETTINGS = {
    "parameters_mcconf.xml": {
        "l_battery_cut_start": lambda: battery("Cutoff Start"),
        "l_battery_cut_end": lambda: battery("Cutoff End"),
        "l_temp_accel_dec": lambda: temperature(TEMPERATURES, True),
    },
    "parameters_appconf.xml": {
        "app_adc_conf.voltage_start": lambda: adc_range("Start"),
        "app_adc_conf.throttle_exp": throttle_expo,
    },
}
CONFIG = os.path.join(HERE, "../res/config/8.00")
PARAGRAPH = '<p style=" margin-top:12px; margin-bottom:0px; margin-left:0px; margin-right:0px; -qt-block-indent:0; text-indent:0px;">'


def setting_picture(svg):
    """An SVG in the form of a gzip file, which browsers and Qt can show. VESC Tool needs the checksum of zlib to uncompress it
    for the colors of the theme, which is where the time normally is."""
    svg = re.sub(r">\n<", "><", svg.replace("Roboto, Arial, sans-serif", "Roboto")).strip().encode()
    return base64.b64encode(gzip.compress(svg, 9, mtime=zlib.adler32(svg))).decode()


def settings(xml, pictures, name):
    """The text of the file with its pictures, and which of them were not there or different"""
    rx, old = re.compile(r"(data:image/svg\+xml;base64,)([A-Za-z0-9+/=]*)"), []
    # Another version of zlib can give other bytes for the same picture
    same = lambda a, b: a[4:8] == b[4:8] and gzip.decompress(a) == gzip.decompress(b)
    for part in re.findall(r"\n        <([\w.]+)>\n(?:(?!\n        </).)*?data:image/svg", xml, re.S):
        if part not in pictures:
            sys.exit("%s: %s has a picture that is not in SETTINGS" % (name, part))
    for param, draw in pictures.items():
        a = xml.index("\n        <%s>\n" % param)
        a, b = xml.index("<description>", a), xml.index("</description>", a)
        text, data = xml[a:b], setting_picture(draw())
        there = rx.search(text)
        if there and same(base64.b64decode(there.group(2)), base64.b64decode(data)):
            continue
        old.append(name + " " + param)
        if there:
            text = rx.sub(lambda m: m.group(1) + data, text, count=1)
        else:
            end = html.escape("</body></html>")
            assert text.endswith(end), param
            text = text[:-len(end)] + "\n" + html.escape(PARAGRAPH + '<img src="data:image/svg+xml;base64,%s" width="%d" /></p>' % (data, W)) + end
        xml = xml[:a] + text + xml[b:]
    return xml, old


if __name__ == "__main__":
    differ = 0
    for name, draw in PICTURES.items():
        path, svg = os.path.join(HERE, name), draw()
        if "--check" in sys.argv:
            same = os.path.exists(path) and open(path, encoding="utf-8").read() == svg
            differ += not same
            if not same:
                print(name, "differs")
        else:
            os.makedirs(os.path.dirname(path), exist_ok=True)
            open(path, "w", encoding="utf-8", newline="\n").write(svg)
    for name, pictures in SETTINGS.items():
        path = os.path.join(CONFIG, name)
        with open(path, encoding="utf-8", newline="") as f:
            xml, old = settings(f.read(), pictures, name)
        differ += len(old)
        if old and "--check" in sys.argv:
            print("\n".join(old), "differs")
        elif old:
            open(path, "w", encoding="utf-8", newline="").write(xml)
    print("%d pictures%s" % (len(PICTURES) + sum(map(len, SETTINGS.values())), ", %d differ" % differ if "--check" in sys.argv else ""))
    sys.exit(differ > 0)
