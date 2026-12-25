#!/usr/bin/env python3
"""Draws the pictures of the documentation as SVG files, so that all of them look the same.

draw_images.py          writes <folder>/img/<name>.svg
draw_images.py --check  only says which files differ from what this script draws

VESC Tool draws them with Qt SVG, which knows SVG Tiny 1.2: no style sheets, markers or filters. The colors are those of
the dark theme. KnowledgeBase replaces them in the light theme, so a new color for text or boxes has to be added there.
The pictures are 320 wide, which is about the width of the help panel, and have to be in documentation.qrc.
"""
import os, sys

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
        for i, (number, name, there, color) in enumerate(rows):
            row = top + 38 + ROW * i
            p.line(color, (126, row), (204, row))
            p.pin(126, row, number, name, color)
            p.dot(204, row, color)
            p.text(213, row + 4, there)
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
    """A switch to plus with the inputs pulled down, and a switch to GND with the inputs pulled up"""
    p, y = Picture(), 10
    for number, name, to, color, line1, line2 in (
            ("26", "Sidestand", "12 V", RED, "TCA9535 pin 17 at 0", "Pulled down: closed reads 1"),
            ("24", "Neutral", "GND", GREY, "TCA9535 pin 17 at 1", "Pulled up: closed reads 0")):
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
            x, y = left + w * (12 - (n - 1) % 13), top + h * ((n - 1) // 13)
            p.out.append('<rect x="%g" y="%g" width="%g" height="%g" rx="3" fill="%s"/>' % (x + 1, y + 1, w - 2, h - 5, BOX))
            p.out.append('<rect x="%g" y="%g" width="%g" height="17" rx="3" fill="%s"/>' % (x + 1, y + 1, w - 2, color))
            p.text(x + w / 2, y + 14, str(n), "middle", BACK, 12, True)
            p.out.append('<text transform="translate(%g %g) rotate(90)" fill="%s" font-size="12">%s</text>' % (x + w / 2 - 4, y + 23, TEXT, name))
    for i, (color, (title, _)) in enumerate(PINS39.items()):
        x, y = 10 + 150 * (i % 2), bottom + 18 + 19 * (i // 2)
        p.out.append('<rect x="%g" y="%g" width="12" height="12" rx="3" fill="%s"/>' % (x, y, color))
        p.text(x + 18, y + 10, title, size=12)
    return p.svg(bottom + 18 + 19 * 4 + 4)


HALLS = [("", "Hall 1", YELLOW), ("", "Hall 2", GREEN), ("", "Hall 3", BLUE)]


def encoder(title, *signals):
    return wiring("Sensor port", [(title, supply() + [(n, name, s, c) for (n, name, c), s in zip(HALLS, signals)])])


PICTURES = {
    "encoders/img/hall-sensors.svg": lambda: wiring("Sensor port", [("Motor", supply() + [
        ("", "Hall 1", "Hall", YELLOW), ("", "Hall 2", "Hall", GREEN), ("", "Hall 3", "Hall", BLUE),
        ("", "Temp", "Temp. sensor", VIOLET)])]),
    "encoders/img/abi.svg": lambda: encoder("ABI encoder", "A", "B", "Index (I, Z)"),
    "encoders/img/sin-cos.svg": lambda: encoder("Sin/cos", "Sin", "Cos"),
    "encoders/img/as5047.svg": lambda: encoder("AS5047", "SCK", "MISO", "CS"),
    "controllers/img/39-pin-map.svg": pins39,
    "controllers/img/39-pin-throttle.svg": lambda: wiring("39-pin", [
        ("Throttle", [("20", "5 V", "5 V", RED), ("9", "ADC1", "Signal", YELLOW), ("10", "GND", "GND", GREY)]),
        ("Brake", [("33", "5 V", "5 V", RED), ("22", "ADC2", "Signal", GREEN), ("23", "GND", "GND", GREY)])]),
    "controllers/img/39-pin-sensors.svg": lambda: wiring("39-pin", [("Motor", supply("20", "10") + [
        ("8", "Hall 1", "Hall", YELLOW), ("21", "Hall 2", "Hall", GREEN), ("34", "Hall 3", "Hall", BLUE),
        ("7", "Temp", "Temp. sensor", VIOLET)])]),
    "controllers/img/39-pin-lights.svg": lights,
    "controllers/img/39-pin-switches.svg": switches,
}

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
    print("%d pictures%s" % (len(PICTURES), ", %d differ" % differ if "--check" in sys.argv else ""))
    sys.exit(differ > 0)
