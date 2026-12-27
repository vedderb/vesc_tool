#!/usr/bin/env python3
"""Checks the pages about VESC Tool, LispBM, faults and encoders against the source code.

check_ui.py [folder of vesc_tool]

The folder has to be next to bldc, vesc_express and vesc_pkg.

- Every name in bold has to be a text in the user interface, a setting or a page.
- Every menu path (A > B > C) has to exist part by part, and settings have to be in the group that the path says.
- Every file and every function or name in the "sources" line has to exist.
- Every link to another page or heading has to work, also in the pages about CAN.
- The faults and their numbers, the encoder types and the faults that each type gives have to be the ones in the firmware.
- No page, also about CAN, calls a controller in general a VESC.
- What the pages say about VESC Labs controllers has to be so for each of them in bldc/hwconf/vesc.
- The pins of the VESC Express have to be the ones of the hardware in vesc_express/main/hwconf.
- The numbers in FACTS have to be the ones in the code and stand in the page.
"""
import glob, os, re, sys
import xml.etree.ElementTree as ET

ROOT = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(__file__), ".."))
HERE = os.path.dirname(os.path.abspath(__file__))
FOLDERS = ("controllers", "data-analysis", "faults", "encoders", "lispbm")
DOC = os.path.join(HERE, "data-analysis")
WS = os.path.dirname(ROOT)
bad = checks = 0

def check(ok, text):
    global bad, checks
    checks += 1
    if not ok:
        bad += 1
        print("BAD", text)

def read(path):
    return open(path, encoding="utf-8", errors="replace").read()

def norm(s):
    return re.sub(r"\s+", " ", re.sub(r"[▾&:]|<[^>]*>", "", s)).strip().lower()

# All texts of the user interface
texts, conf = set(), sorted(glob.glob(ROOT + "/res/config/*/parameters_mcconf.xml"),
                            key=lambda f: float(os.path.basename(os.path.dirname(f))))[-1]
for f in glob.glob(ROOT + "/*.ui") + glob.glob(ROOT + "/pages/*.ui") + glob.glob(ROOT + "/widgets/*.ui"):
    for e in ET.parse(f).getroot().iter("string"):
        texts.add(norm(e.text or ""))
for f in (glob.glob(ROOT + "/*.cpp") + glob.glob(ROOT + "/pages/*.cpp") + glob.glob(ROOT + "/widgets/*.cpp") +
          glob.glob(ROOT + "/llm/*.cpp") + glob.glob(ROOT + "/mobile/*.qml") + glob.glob(ROOT + "/res/qml/*.qml") +
          [WS + "/vesc_pkg/mt6701_config/ui.qml"]):
    texts.update(norm(m) for m in re.findall(r'"((?:[^"\\\n]|\\.)*)"', read(f)))
texts.update(norm(os.path.basename(f)) for f in glob.glob(ROOT + "/res/qml/Examples/*"))
for f in glob.glob(WS + "/vesc_pkg/*/pkgdesc.qml"):
    texts.update(norm(m) for m in re.findall(r'pkgName: "([^"]*)"', read(f)))

# Names that the program puts a value or a unit after
texts.update(re.split(r" · | \(", t)[0] for t in list(texts))

# Settings, with the page and tab where they are
places = {}
for f, top in ((conf, "motor settings"), (conf.replace("mcconf", "appconf"), "app settings")):
    root = ET.parse(f).getroot()
    names = {e.tag: norm(e.findtext("longName")) for e in root.iter() if e.find("longName") is not None}
    for e in root.iter("enumNames"):
        texts.add(norm(e.text or ""))
    for g in root.iter("group"):
        for s in g.iter("subgroup"):
            path = (top, norm(g.findtext("groupName") or ""), norm(s.findtext("subgroupName") or ""))
            for i in range(1, 4):
                places.setdefault(path[i - 1], set()).add(path[:i])
            for p in s.iter("param"):
                if p.text in names:
                    places.setdefault(names[p.text], set()).add(path)
                    texts.add(names[p.text])
            texts.update(path)

# Bold text that is said to the reader and is not a name, and RT, which is only in the icon of the button
SAID = {norm(s) for s in read(__file__).split("SAID_LIST = \"\"\"")[-1].split("\"\"\"")[0].splitlines()}

def known(name):
    n = norm(name)
    # Two of the sample buttons have a T or TN in the icon
    return n in texts or re.sub(r"^tn? ", "", n) in texts or n in SAID

def anchors(path):
    # As HelpSearch::anchor
    return {re.sub(r"[^\w -]", "", h.strip().lower()).replace(" ", "-") for h in re.findall(r"^#+ (.*)$", read(path), re.M)}

pages = [f for d in FOLDERS for f in sorted(glob.glob(os.path.join(HERE, d, "*.md")))]
for f in pages:
    page, body = os.path.relpath(f, HERE), read(f)
    head = body.split("---")[1]
    for key in ("title", "keywords", "sources"):
        check(re.search(r"^%s: \S" % key, head, re.M), "%s: no %s" % (page, key))
    text = re.sub(r"```.*?```", "", body.split("---", 2)[2], flags=re.S)

    for bold in re.findall(r"\*\*(.+?)\*\*", text):
        parts = [p.strip() for p in bold.split(" > ")]
        for p in parts:
            check(known(p), "%s: '%s' is not in the user interface" % (page, p))
        if norm(parts[0]) in ("motor settings", "app settings"):
            want = tuple(norm(p) for p in parts)
            ok = any(w[:len(want)] == want for v in places.values() for w in v) or \
                any(w[:len(want) - 1] == want[:-1] for w in places.get(want[-1], ()))
            check(ok, "%s: no such place %s" % (page, bold))

    files = ""
    for word in re.search(r"^sources: (.*)$", head, re.M).group(1).replace(",", " ").split():
        if "(" in word or ")" in word or re.match(r"^[\d.:]+$", word):
            continue
        if word in ("vesc_tool", "bldc", "vesc_express", "vesc_pkg"):
            repo, files = os.path.join(WS, word) if word != "vesc_tool" else ROOT, ""
        elif re.search(r"\.(cpp|h|c|qml|xml|lbm|lisp)$", word) or word in ("res/config", "lispBM", "sampled_data", "logui"):
            paths = [os.path.join(repo, word), os.path.join(ROOT, word), os.path.join(os.path.dirname(conf), word)]
            check(any(map(os.path.exists, paths)), "%s: the source %s does not exist" % (page, word))
            files += "".join(read(p) for p in paths if os.path.isfile(p))
            if word == "lispBM":
                files += read(repo + "/lispBM/README.md")
        elif word != "README":
            check(word in files, "%s: %s is not in its source" % (page, word))

for f in sorted(glob.glob(HERE + "/*/*.md")):
    for link, heading in re.findall(r"\]\((?!http)([^)#]*)(?:#([^)]*))?\)", read(f)):
        to = os.path.normpath(os.path.join(os.path.dirname(f), link)) if link else f
        ok = os.path.exists(to) and (not heading or heading in anchors(to))
        check(ok, "%s: the link %s#%s is broken" % (os.path.relpath(f, HERE), link, heading))

# The faults, with their numbers
BLDC = os.path.join(WS, "bldc")
codes = re.findall(r"FAULT_CODE_(\w+)", read(BLDC + "/datatypes.h").split("FAULT_CODE_NONE = 0,")[1].split("}")[0])
said = re.findall(r"^\| (\d+) \| `(\w+)` \|", read(HERE + "/faults/README.md"), re.M)
check(said == [(str(i), n) for i, n in enumerate(["NONE"] + codes)], "faults/README.md: other faults than datatypes.h")

# The encoder types, and the faults that the firmware gives for each of them
def plain(s):
    return re.sub(r"[^a-z0-9]+", "", re.sub(r"encoder|resolver", "", s.lower()))

modes = re.findall(r"SENSOR_PORT_MODE_(\w+)", read(BLDC + "/datatypes.h").split("SENSOR_PORT_MODE_HALL = 0,")[1].split("}")[0])
names = [e.text for e in ET.parse(conf).getroot().find(".//m_sensor_port_mode").iter("enumNames")][1:]
check(len(modes) == len(names), "Sensor Port Mode has other types than datatypes.h")
overview = plain(read(HERE + "/encoders/README.md").split("## Supported types")[1].split("## When")[0])
for n in names:
    # The variants are written together with the first one
    first, variant = re.match(r"(.*?)(\((?:SSC HW|Multiturn)\))?$", n).groups()
    check(plain(first) in overview and (not variant or plain(variant) in overview), "encoders/README.md: %s is missing" % n)

code = read(BLDC + "/encoder/encoder.c").split("void encoder_check_faults(")[1].split("\n}")[0]
# What hardware without SPI on the COMM port does with those types is described in the text
no_spi = re.search(r"#ifndef HW_SPI_DEV\n(.*?)#endif", code, re.S)
check(no_spi and set(re.findall(r"FAULT_CODE_(\w+)", no_spi.group(1))) == {"ENCODER_SPI"},
      "encoders/connections.md: the fault without SPI on the COMM port")
code = code.replace(no_spi.group(0) if no_spi else "", "").split("switch (m_conf->m_sensor_port_mode)")[1]
gives, now = {}, []
for m in re.finditer(r"case SENSOR_PORT_MODE_(\w+):|FAULT_CODE_(\w+)|break;", code):
    if m.group(1):
        now.append(m.group(1))
    elif m.group(2):
        for n in now:
            gives.setdefault(n, set()).add(m.group(2))
    else:
        now = []
gives = {n: x - {"ENCODER_SLIP"} for n, x in gives.items()}
# No hardware in bldc has the pin for the checks of the magnet
if not any("define AS504x_MOSI_GPIO" in read(f) for f in glob.glob(BLDC + "/hwconf/**/*.h", recursive=True)):
    gives["AS5047_SPI"] -= {"ENCODER_NO_MAGNET", "ENCODER_MAGNET_TOO_STRONG"}
rows = read(HERE + "/encoders/troubleshooting.md").split("| Sensor Port Mode | Faults |")[1].split("\n\n")[0]
said = {plain(a.split(" (SSC")[0]): set(re.findall(r"`(\w+)`", b)) for a, b in re.findall(r"^\| (.*?) \| (.*?) \|$", rows, re.M)}
for mode, name in zip(modes, names):
    key = plain(name.split(" (SSC")[0])
    check(said.get(key, set()) == gives.get(mode, set()),
          "encoders/troubleshooting.md: %s has %s and the firmware %s" % (name, said.get(key), gives.get(mode)))
    first = plain(re.sub(r" \(Multiturn\)| Inverted", "", name.split(" (SSC")[0]))
    check(first in plain(rows), "encoders/troubleshooting.md: %s is missing" % name)

# The VESC Labs controllers
labs = {os.path.basename(d): "".join(read(f) for f in sorted(glob.glob(d + "/hw_*_core.[hc]"))) for d in glob.glob(BLDC + "/hwconf/vesc/*")}
# These are not sold, and the pages do not describe them
for n in ("basic", "str365"):
    labs.pop(n, None)
has = lambda word: {n for n, t in labs.items() if re.search(r"^\s*#define %s\b" % word, t, re.M)}
hall_adc = {"classic", "classicp", "maxim", "maximp", "pronto"}
duets = {"duet", "duet_xs"}
check(set(labs) == hall_adc | duets | {"minim"}, "other VESC Labs controllers than the pages know: %s" % sorted(labs))
for n in sorted(hall_adc):
    # The pins that are the pull-ups of the hall sensors, through the voltage dividers of the inputs, are the ones for sin/cos
    pins = lambda mode: set(re.findall(r"palSetPadMode\(HW_ADC_(EXT\d)_GPIO, HW_ADC_EXT\d_PIN, PAL_MODE_%s\)" % mode, labs[n]))
    used = set(re.findall(r"#define ENCODER_(?:SIN|COS)_VOLTS\s+ADC_VOLTS\(ADC_IND_(EXT\d)\)", labs[n]))
    check(len(used) == 2 and used == pins("OUTPUT_PUSHPULL") == pins("INPUT_ANALOG"), "%s: sin/cos is not on hall sensor pins" % n)
# Without pins of its own it is on ADC1 and ADC2, as on Minim
check(has("ENCODER_SIN_VOLTS") == hall_adc, "sin/cos pins of the VESC Labs controllers")
check(re.search(r"#define ENCODER_SIN_VOLTS\s+ADC_VOLTS\(ADC_IND_EXT\)[\s\S]*#define ENCODER_COS_VOLTS\s+ADC_VOLTS\(ADC_IND_EXT2\)", read(BLDC + "/hwconf/hw.h")), "sin/cos pins of VESC Minim")
# Without a pin for SCK it is the pin of Hall 1, which SPI1 does not have, and neither does it have PB2
sck = {n for n in labs if re.search(r"^#define HW_SPI_PIN_SCK\s+(3|5)\b", labs[n], re.M)}
check(not sck, "encoders/connections.md: VESC Labs controllers with SPI clock are %s" % sorted(sck))
# So none has an SPI port, although the product pages name SPI
check(not has("HW_SPI_DEV") and not re.search(r"^- USB.*\bSPI\b", read(HERE + "/controllers/README.md"), re.M), "controllers/README.md: SPI of the VESC Labs controllers")
check(has("HW_HAS_DUAL_MOTORS") == duets, "VESC Labs controllers with two motors")
# The control loop runs at half of the zero vector frequency, and the default of that is not the one of VESC Tool everywhere
fzv = {n: re.findall(r"#define MCCONF_FOC_F_ZV\s+(\d+)", t) for n, t in labs.items()}
check(all(fzv[n] == ["23000" if n in duets else "30000"] for n in labs), "data-analysis/sampled-data.md: 15 kHz, and 11.5 kHz on the Duets, is half of %s" % fzv)
released = {n for n, t in labs.items() if "Prevent the uart-pins from interfering" in t}
check(released == {"maxim", "maximp", "pronto"}, "encoders/connections.md: UART on the sensor pins is on %s" % sorted(released))
check(not has("SENSOR_PORT_5V"), "encoders/connections.md: VESC Labs controllers that can switch the supply")
check(has("IS_DRV_FAULT") == {"maxim", "maximp"}, "faults/current.md: DRV fault of VESC Labs controllers")
for n in ("maxim", "maximp"):
    check(re.search(r"#if defined\(HW\w+_PH\) \|\| defined\(HW\w+_PH\)\s*#define IS_DRV_FAULT", labs[n]), "faults/current.md: DRV fault is not only on the PH versions of " + n)
check(has("HW_HAS_3_SHUNTS") == has("HW_HAS_PHASE_FILTERS") == set(labs), "faults/current.md: VESC Labs controllers without 3 shunts or phase filters")
check(not has("HW_USE_BRK") | has("HW_HAS_GATE_DRIVER_SUPPLY_MONITOR") | has("IS_LV_OUTPUT_FAULT"), "faults: VESC Labs controllers with BRK, gate driver voltage or LV output faults")
# The functions that only Minim has, each with an entry as in the reference of LispBM, and what they do
page, code = read(HERE + "/controllers/minim.md"), labs["minim"]
check(sorted(re.findall(r"^### ([a-z-]+)$", page, re.M)) == sorted(re.findall(r'lbm_add_extension\("([^"]+)"', code)), "controllers/minim.md: other functions than in the firmware")
for n in re.findall(r'lbm_add_extension\("([^"]+)"', code):
    check(not [o for o, t in labs.items() if o != "minim" and '"%s"' % n in t], "controllers/minim.md: %s is not only on Minim" % n)
check(set(re.findall(r"\bcase (\d):\s*if \(state\)", code)) == {"1", "2", "3"}, "controllers/minim.md: outputs")
check(not re.search(r"#define AUX2?_ON", code), "controllers/minim.md: set-aux does something")
button = {n for n, t in labs.items() if "mc_interface_get_fault" in t}
check(button == {"classic", "classicp", "duet", "duet_xs", "minim"}, "faults/README.md: fault on the power button is on %s" % sorted(button))

# Numbers: page, words in the page, file, pattern in the code
# The table with the hardware names and the highest voltage limits, for each name in bldc, and that the firmware lets the
# currents of the other table through. The names with PH are in the text. The Maxim 100V is not sold.
page = read(os.path.join(HERE, "controllers/README.md"))
limits = {}
for name, text in labs.items():
    for hw in re.findall(r'#define HW_NAME\s+"([^"]+)"', text):
        vin = [float(v) for v in re.findall(r"#define HW_LIM_VIN\s+[\d.]+, ([\d.]+)", text)]
        cur = [float(c) for c in re.findall(r"#define HW_LIM_CURRENT\s+-[\d.]+, ([\d.]+)", text)]
        limits[hw] = (vin, cur)
rows = {r[0]: r[1:] for r in re.findall(r"^\| ([^|]+) \| ([^|]+) \| (\d+) V \|$", page, re.M)}
currents = {r[0]: float(r[1]) for r in re.findall(r"^\| \[([^\]]+)\]\([^)]*\) \| [^|]+ \| [^|]+ \| (?:2 x )?(\d+) A \|$", page, re.M)}
check(set(rows) == set(currents) and len(rows) == 11, "controllers/README.md: the tables have other controllers: %s" % sorted(set(rows) ^ set(currents)))
known = {hw for hw in limits if not hw.endswith("_PH") and hw not in ("Maxim_100", "Minim W60")}
check({r[0] for r in rows.values()} == known, "controllers/README.md: hardware names, %s" % sorted({r[0] for r in rows.values()} ^ known))
for name, (hw, volt) in rows.items():
    vin, cur = limits.get(hw, ([], []))
    check(float(volt) in vin, "controllers/README.md: %s has %s V, the firmware %s" % (name, volt, vin))
    check(currents.get(name, 1e9) <= max(cur, default=0), "controllers/README.md: %s has %s A, the firmware %s" % (name, currents.get(name), cur))

# The sections have the values of the table again, as the search gives the model single sections
sections = dict(re.findall(r"^## (VESC [^\n]+)\n(.*?)(?=^## |\Z)", page, re.M | re.S))
for name, link, cells, cur, burst in re.findall(r"^\| \[([^\]]+)\]\(#([^)]+)\) \| (\S+) \| (?:2 x )?(\d+) A \| (?:2 x )?(\d+) A \|$", page, re.M):
    text = next((t for h, t in sections.items() if re.sub(r"[^\w -]", "", h.lower()).replace(" ", "-") == link), "")
    line = next((l for l in text.split("\n") if l.startswith("- %s: " % name) and " A" in l), text)
    check(re.search(r"\b%s A( each)?, and %s A( each)? for 1 minute" % (cur, burst), line), "controllers/README.md: current of %s in its section" % name)
    check(("with %s, rated" % cells) in (line if "Battery" in line else text), "controllers/README.md: battery of %s in its section" % name)

FACTS = [
    ("README.md", "at most 100 requests per second", "pollmanager.cpp", r"mPollTimer\.start\(10\)"),
    ("README.md", "RT uses three of them", "mainwindow.cpp", r"actionRtData->isChecked\(\)\) \{\s*(mPollManager\.pollField\(\w+\);\s*){3}m"),
    ("README.md", "| RT | Realtime Data | 50 Hz |", "mainwindow.cpp", r'"poll_rate_rt_data", 50'),
    ("README.md", "| IMU | IMU Data | 50 Hz |", "mainwindow.cpp", r'"poll_rate_imu_data", 50'),
    ("README.md", "| BMS | BMS Data | 10 Hz |", "mainwindow.cpp", r'"poll_rate_bms_data", 10'),
    ("README.md", "from 0.1 to 200 Hz", "preferences.ui", r'"pollRtDataBox">[\s\S]*?<double>0\.10*</double>[\s\S]*?<double>200\.0*</double>'),
    ("realtime-data.md", "latest 500 readings", "pages/pagertdata.cpp", r"maxS = 500;"),
    ("realtime-data.md", "latest 1500 samples", "pages/pagertdata.cpp", r"mPositionVec, pos, 1500"),
    ("realtime-data.md", "about 100 times per second", "../bldc/main.c", r"periodic_thread[\s\S]*chThdSleepMilliseconds\(10\)"),
    ("realtime-data.md", "in UTC", "vescinterface.cpp", r"auto t = QDateTime::currentDateTimeUtc\(\)\.time\(\)"),
    ("sampled-data.md", "up to 1000", "pages/pagesampleddata.ui", r'"samplesBox">[\s\S]*?"maximum">\s*<number>1000<'),
    ("sampled-data.md", "sets it from the samples when they arrive or are loaded", "pages/pagesampleddata.cpp", r"(updateSampleFreq\(\);[\s\S]*){2}"),
    ("sampled-data.md", "half of **Zero Vector Frequency**", "../bldc/motor/mcpwm_foc.c", r"return get_motor_now\(\)->m_conf->foc_f_zv \* 0\.5;"),
    ("sampled-data.md", "2^6 = 64 samples", "digitalfiltering.cpp", r"int taps = 1 << bits;"),
    ("sampled-data.md", "`T;I1;I2;I3;V1;V2;V3;I_tot;V_zero;Phase;Status`", "pages/pagesampleddata.cpp", r'"T;I1;I2;I3;V1;V2;V3;I_tot;V_zero;Phase;Status'),
    ("sampled-data.md", "Shortcut: P.", "pages/pagesampleddata.cpp", r'sampleTriggerStartButton->setShortcut\(QKeySequence\("P"\)\)'),
    ("sampled-data.md", "up to 16 kB", "../vesc_pkg/sampled_data/README.md", r"16 kB for the trigger modes"),
    ("experiment-plot.md", "2000 by default and at most 10000", "widgets/experimentplot.ui", r'"experimentHistoryBox">[\s\S]*?<number>10000<[\s\S]*?<number>2000<'),
    ("imu-data.md", "latest 500 readings", "pages/pageimu.cpp", r"maxS = 500;"),
    ("bms-data.md", "50 mV or more", "mobile/BMS.qml", r"\(cvMax - cvMin\) \* 1000\) >= 50"),
    ("bms-data.md", "Orange is from 45 °C and red from 55 °C", "mobile/BMS.qml", r't >= 55 \? "danger" : t >= 45 \? "warning"'),
    ("bms-data.md", "from 3.0 to 4.2 V", "mobile/BMS.qml", r"cvMin < 3\.0 .*: 3\.0\s[\s\S]*: 4\.2\s"),
    ("log-analysis.md", "fewer than 5 samples is not saved", "pages/pageloganalysis.cpp", r"mLogRt\.size\(\) >= 5\) \{\s*QDir logDir\(Utility::makeDir\("),
    ("log-analysis.md", "worse accuracy than 20 m", "pages/pageloganalysis.ui", r'"filterhAccBox">[\s\S]*?<double>20\.0*<'),
    ("log-analysis.md", "more than 50 km", "pages/pageloganalysis.ui", r'"filterdMaxBox">[\s\S]*?<double>50\.0*<'),
    ("log-analysis.md", "(Wh - Wh Charged) divided by Distance ABS", "pages/pageloganalysis.cpp", r"\(wh - whCharge\) / \(metersAbs / 1000\.0\)"),
    ("log-analysis.md", "Distance ABS divided by the total time", "pages/pageloganalysis.cpp", r"3\.6 \* metersAbs / \(double\(timeTotMs\)"),
    ("motor-analysis.md", "about 0.39 % per °C", "pages/pagemotorcomparison.h", r"r \* 0\.00386"),
    ("faults/README.md", "which is 500 ms by default", "@conf", r"<m_fault_stop_time_ms>[\s\S]*?<valInt>500</valInt>"),
    ("faults/README.md", "has the last 20 faults", "../bldc/terminal.c", r"FAULT_VEC_LEN\s+20\b[\s\S]*fault_vec\[fault_vec_write % FAULT_VEC_LEN\]"),
    ("faults/README.md", "blinks the code of the fault", "../bldc/main.c", r"for \(int i = 0;i < \(int\)fault;i\+\+\)"),
    ("faults/voltage.md", "at 1000 and 1100 V", "@conf", r"<l_battery_regen_cut_start>[\s\S]*?<valDouble>1000</valDouble>[\s\S]*<l_battery_regen_cut_end>[\s\S]*?<valDouble>1100</valDouble>"),
    ("faults/voltage.md", "fell below 2.9 V", "../bldc/irq_handlers.c", r"PWR_CR_PLS_LEV7 \| PWR_CR_PVDE; // level 7 = 2\.9V"),
    ("faults/temperature.md", "85 °C as start, 100 °C as end and 0.15", "@conf", r"<l_temp_accel_dec>[\s\S]*?<valDouble>0\.15</valDouble>"),
    ("faults/temperature.md", "| Below 76 °C |", "../bldc/motor/mc_interface.c", r"temp_fet_accel_start = utils_map\(conf->l_temp_accel_dec, 0\.0, 1\.0, conf->l_temp_fet_start, 25\.0\)"),
    ("faults/temperature.md", "| 89 °C | No acceleration |", "../bldc/motor/mc_interface.c", r"temp_fet_accel_end = utils_map\(conf->l_temp_accel_dec, 0\.0, 1\.0, conf->l_temp_fet_end, 25\.0\)"),
    ("faults/temperature.md", "shows as -100 °C", "../bldc/motor/mc_interface.c", r"temp_motor > 600\.0[\s\S]{0,80}temp_motor = -100\.0"),
    ("faults/temperature.md", "to **Estimate**, and write", "@conf", r"<m_motor_temp_sens_type>[\s\S]*?<enumNames>Estimate<[\s\S]*?</m_motor_temp_sens_type>"),
    ("faults/temperature.md", "never takes away the last 10 %", "../bldc/motor/mc_interface.c", r"temp_est_min = temp_est \? 0\.1 : 0\.0;[\s\S]*lo_motor_temp_accel = temp_est_min \* l_current_max_tmp"),
    ("faults/temperature.md", "and there is no fault", "../bldc/motor/mc_interface.c", r"l_temp_motor_end - 0\.1\) && !temp_est\)"),
    ("faults/temperature.md", "as cold as the controller", "../bldc/conf_general.c", r"TEMP_SENSOR_ESTIMATE[\s\S]{0,300}foc_temp_comp_base_temp = mc_interface_temp_fet_filtered\(\)"),
    ("faults/temperature.md", "starts at that of the controller", "../bldc/motor/foc_temp.c", r"f->x\[X\] = f->x\[S\] = f->x\[A\] = air;"),
    ("faults/temperature.md", "careful value on the low side", "../bldc/motor/foc_temp.c", r"f->winding = [^;]*- sqrtf\(fmaxf\(P\(X, X\), 0\.0f\)\)"),
    ("faults/temperature.md", "After a new detection it starts over", "../bldc/motor/foc_temp.c", r"f->r != conf->foc_motor_r[\s\S]{0,120}f->init = false"),
    ("faults/temperature.md", "let the wizard load the default configuration", "setupwizardmotor.cpp", r"load the default configuration from[\s\S]{0,500}getMcconfDefault\(\)"),
    ("faults/current.md", "by more than 5 %", "../bldc/motor/mcpwm_foc.c", r"l_max_vin \* 0\.05f?[\s\S]{0,300}control_current_pf_fault\("),
    ("faults/current.md", "about 30 % of the time", "../bldc/motor/mc_interface.c", r"MCCONF_MAX_CURRENT_UNBALANCE_RATE\)? *\)? *\{"),
    ("faults/other.md", "unless three starts in a row crashed", "../bldc/lispBM/lispif.c", r"CRASH_STREAK_LIMIT\s+3\b"),
    ("faults/other.md", "type `crash_diag` in the terminal", "../bldc/terminal.c", r'"crash_diag"'),
    ("encoders/README.md", "5 % above that speed", "../bldc/motor/foc_math.c", r"p_sl_rad_hi = [^;]*1\.05"),
    ("encoders/README.md", "and 5 % below", "../bldc/motor/foc_math.c", r"p_sl_rad_lo = [^;]*0\.95"),
    ("encoders/connections.md", "3.3 V for AS5047, AS5X47U and MA782", "../bldc/encoder/encoder.c", r"(SENSOR_PORT_3V3\(\);[\s\S]*){3}"),
    ("encoders/connections.md", "around 1.65 V that goes 1 V up and down", "@conf", r"<m_encoder_sin_amp>[\s\S]*?<valDouble>1</valDouble>[\s\S]*?<m_encoder_sin_offset>[\s\S]*?<valDouble>1\.65</valDouble>"),
    ("encoders/setup.md", "`(get-adc 20)` for sin and `(get-adc 21)` for cos", "../bldc/lispBM/lispif_vesc_extensions.c", r"case 20: return lbm_enc_float\(ENCODER_SIN_VOLTS\);\s*case 21: return lbm_enc_float\(ENCODER_COS_VOLTS\);"),
    ("encoders/setup.md", "stores the table with `appy-error-map` and turns it on", "res/LispBM/Examples/test_encoder.lbm", r"defun appy-error-map \(\)[\s\S]*?\(enc-corr-en 1\)\s*\(conf-store\)"),
    ("controllers/minim.md", "less than 0.05 s after", "../bldc/hwconf/vesc/minim/hw_minim_core.c", r"if \(time > 0\.05\)"),
    ("controllers/vesc-express-pins.md", "The number can be 0 to 4 and is the same as the GPIO", "../vesc_express/main/hwconf/hw.h", r"HW_ADC_CH0\s+ADC_CHANNEL_0\b[\s\S]*HW_ADC_CH4\s+ADC_CHANNEL_4\b"),
    ("controllers/vesc-express-pins.md", "The number of bits is 2 to 14, and 10 when it is left out", "../vesc_express/main/lispif_vesc_extensions.c", r"int bits = 10;[\s\S]{0,120}bits < 2 \|\| bits > 14"),
    ("controllers/vesc-express-pins.md", "`Invalid bit and frequency combination`", "../vesc_express/main/lispif_vesc_extensions.c", r'"Invalid bit and frequency combination"'),
    ("controllers/vesc-express-pins.md", "SDA 7 and SCL 6", "../vesc_express/main/lispif_vesc_extensions.c", r"ext_i2c_start\([\s\S]{0,900}= 7;[\s\S]{0,200}= 6;"),
    ("controllers/vesc-express-pins.md", "after the script has started", "../vesc_express/main/main.c", r"lispif_init\(\);[\s\S]*ublox_init\([\s\S]*init_done = true;"),
    ("encoders/setup.md", "rounds the ratio to a whole number", "../bldc/motor/mcpwm_foc.c", r"\*ratio = roundf\("),
    ("encoders/troubleshooting.md", "Below 0.7 and above 1.3", "../bldc/encoder/enc_sincos.c", r"SINCOS_MIN_AMPLITUDE\s+0\.7[\s\S]*SINCOS_MAX_AMPLITUDE\s+1\.3"),
    ("encoders/troubleshooting.md", "more than 15 degrees for more than 0.5 s", "../bldc/encoder/encoder.c", r"gap > 15\.0[\s\S]{0,400}elapsed_ms > 500\)[\s\S]{0,120}FAULT_CODE_ENCODER_SLIP"),
    ("encoders/troubleshooting.md", "between 0 and 200, and 255", "../bldc/motor/mcpwm_foc.c", r"ang \* 200\.0 / 360\.0\);[\s\S]*?= 255;"),
    ("lispbm/simulation.md", "stops the code after 5 seconds", "pages/pagelisp.cpp", r'"seconds", 5\.0'),
    ("lispbm/simulation.md", "input voltage of 50.4 V and a speed of 0", "lisptools/lisptrial.cpp", r'signal\("vin", t, 50\.4\)'),
    ("lispbm/simulation.md", "simulated Dash35B, Dash35S or Dash16", "dashsim/dashsim.h", r"enum Type \{ Dash35B, Dash35S, Dash16 \}"),
    ("motor-analysis.md", "with 5 % margin", "pages/pagemotorcomparison.h", r"vbus_min = .*/ 0\.95;"),
]
for page, words, file, pattern in FACTS:
    page = page if "/" in page else "data-analysis/" + page
    check(words in read(os.path.join(HERE, page)), "%s: does not say '%s'" % (page, words))
    check(re.search(pattern, read(conf if file == "@conf" else os.path.normpath(os.path.join(ROOT, file)))), "%s: '%s' is not what %s has" % (page, words, file))

# VESC is a trademark, so controllers in general are not called that. Names such as VESC Tool and VESC ID are fine.
for f in sorted(glob.glob(HERE + "/*/*.md")):
    for m in re.finditer(r"\b(?:an?|the|your|another|each|every|to|two|from|other) VESCs?\b(?!-based| (?:Tool|Express|ID|BMS|Labs|Nanolog|protocol|Dev|Classic|Duet|Maxim|Pronto|Minim)\b)|\bVESCs\b", read(f)):
        check(False, "%s: '%s' calls a controller VESC" % (os.path.basename(f), m.group(0)))
    checks += 1

# The keys of the log format
keys = set(re.findall(r'e\.key == "(\w+)"', read(ROOT + "/pages/pageloganalysis.h")))
log = read(DOC + "/log-analysis.md").split("Some keys have a meaning:")[1].split("## Problems")[0]
said = set(re.findall(r"`(\w+)`", log))
check(keys == said, "log-analysis.md: keys that differ from the code: %s" % (keys ^ said))

# The pages are built into VESC Tool for the help panel
listed = {f for f in re.findall(r"<file>(.*?)</file>", read(os.path.join(HERE, "documentation.qrc"))) if not f.endswith(".svg")}
there = {os.path.relpath(f, HERE) for f in glob.glob(os.path.join(HERE, "*", "*.md"))}
for f in sorted(listed ^ there):
    check(False, "documentation.qrc: %s is %s" % (f, "not a page" if f in listed else "missing"))
check(True, "documentation.qrc")

# The pictures: as draw_images.py draws them, embedded, on a page, and with the same pins as the tables
sys.path.insert(0, HERE)
sys.dont_write_bytecode = True
import draw_images
embedded = set(re.findall(r"<file>(.*?)</file>", read(HERE + "/documentation.qrc")))
shown = {os.path.normpath(os.path.join(os.path.relpath(os.path.dirname(f), HERE), src)): alt
         for f in glob.glob(HERE + "/*/*.md") for alt, src in re.findall(r"!\[([^\]]*)\]\(([^)]*)\)", read(f))}
check(all(shown.values()), "a picture has no description")
for name in sorted(set(shown) | set(draw_images.PICTURES) | {e for e in embedded if e.endswith(".svg")}):
    check(name in shown, name + " is on no page")
    check(name in embedded, name + " is not in documentation.qrc")
    check(name in draw_images.PICTURES, name + " is not drawn by draw_images.py")
    if name in draw_images.PICTURES:
        path = os.path.join(HERE, name)
        check(os.path.exists(path) and read(path) == draw_images.PICTURES[name](), name + " is old, run draw_images.py")

def labels(name):
    # The texts of a picture by their height, from left to right
    rows = {}
    for x, y, t in re.findall(r'<text x="([\d.]+)" y="([\d.]+)"[^>]*>([^<]*)<', draw_images.PICTURES[name]()):
        rows.setdefault(float(y), []).append((float(x), t))
    return [[t for _, t in sorted(r)] for _, r in sorted(rows.items())]

table = read(HERE + "/encoders/connections.md")
for name, row in (("abi", "ABI Encoder"), ("sin-cos", "Sin/Cos Encoder, not on Minim"), ("as5047", "AS5047 Encoder")):
    cells = [c.strip().lower() for c in re.search(r"^\| %s \|(.*)\|$" % re.escape(row), table, re.M).group(1).split("|")]
    for i, cell in enumerate(cells):
        said = draw_images.ENCODERS[name][2].get("Hall %d" % (i + 1), "not used")
        check(re.search(r"\b%s\b" % said, cell, re.I), "%s.svg: Hall %d is %s, and %s in the table" % (name, i + 1, said, cell))

page = read(HERE + "/controllers/39-pin-connector.md")
order = {}
for numbers, name in re.findall(r"((?:\d+ and )?\d+) ([^,]+?)(?:,|\.\n)", page.split("## Pins in order")[1].split("\n\n")[3] + "\n"):
    for n in numbers.split(" and "):
        order[int(n)] = name.lower()
check(sorted(order) == list(range(1, 40)), "39-pin-connector.md: the list has the pins %s" % sorted(order))
# The pins of the sensor port, and the same signals in the 39-pin connector
rows = re.findall(r"^\| ([\w ]+) \| (\d) \| ([\d, or]+) \|$", table, re.M)
check([(int(n), name) for name, n, _ in rows] == [pin[:2] for pin in draw_images.PORT], "connections.md: the pins of the sensor port differ from the picture")
for name, _, numbers in rows:
    for n in re.findall(r"\d+", numbers):
        check(order[int(n)].replace("motor temperature sensor", "temp").startswith(name.lower()), "connections.md: pin %s of the 39-pin connector is not %s" % (n, name))
# What the list calls the pins that have a shorter name in the picture
short = {"aux 2": "switched output aux 2", "motor temp.": "motor temperature sensor", "express 9": "pin 9 of the express", "hall 1, rx": "hall 1",
         "hall 2, tx": "hall 2", "adc1 throttle": "adc1", "adc2 brake": "adc2", "servo, ppm": "servo input", "indicator l": "left indicator switch",
         "indicator r": "right indicator switch", "neutral": "neutral or park switch", "battery plus": "battery plus for the power switch"}
drawn = {n: name.lower() for _, pins in draw_images.PINS39.values() for n, name in pins.items()}
check(sorted(drawn) == list(range(1, 40)), "39-pin-map.svg: the pins are %s" % sorted(drawn))
for n, name in drawn.items():
    check(re.sub(r" (switch|button)$", "", short.get(name, name)) == re.sub(r" (switch|button)$", "", order.get(n, "")),
          "39-pin-map.svg: pin %d is %s, and %s in the list" % (n, name, order.get(n)))
one, two = (re.findall(r"^\| ([^|:]+) \| (\d+) A \| (\d+) A \|$", part.split("\n#")[0], re.M) for part in read(HERE + "/controllers/xt90.md").split("\n### ")[1:])
check([(a[0],) + tuple(map(int, a[1:] + b[1:])) for a, b in zip(one, two) if a[0] == b[0]] == list(draw_images.XT90), "controllers/xt90.md: the currents differ from the pictures")
svg = draw_images.PICTURES["controllers/img/39-pin-map.svg"]()
places = [(float(y), -float(x), int(n)) for x, y, n in re.findall(r'<text x="([\d.]+)" y="([\d.]+)"[^>]*>(\d+)</text>', svg)]
check([n for _, _, n in sorted(places)] == list(range(1, 40)) and len({y for y, _, _ in places}) == 3,
      "39-pin-map.svg: the pins are not in three rows from the top right")
for name in ("throttle", "sensors", "lights", "switches"):
    for row in labels("controllers/img/39-pin-%s.svg" % name):
        if row[0].isdigit():
            said = order[int(row[0])].replace("motor temperature sensor", "temp").split(" ")
            check(row[1].lower().split(" ")[0] in said, "39-pin-%s.svg: pin %s is %s, and %s in the list" % (name, row[0], row[1], " ".join(said)))

# The pins of the VESC Express, for each hardware in the table and in the picture
page, hw = read(HERE + "/controllers/vesc-express-pins.md"), {}
for f in glob.glob(WS + "/vesc_express/main/hwconf/**/hw_*.h", recursive=True):
    d = dict(re.findall(r"^\s*#define (\w+)[ \t]+\"?(.*?)\"?[ \t]*(?://.*)?$", read(f), re.M))
    d.update((n, "") for n in re.findall(r"^\s*#define (\w+)[ \t]*$", read(f), re.M))
    hw[d.get("HW_NAME")] = d
span = lambda text: {n for a, b in re.findall(r"(\d+)(?: to (\d+))?", text) for n in range(int(a), int(b or a) + 1)}
lines, taken = ([[c.strip() for c in l.strip("|").split("|")] for l in re.search(r"(?:^\|.*\n)+", page.split("## %s\n" % h)[1].split("\n## ")[0], re.M).group(0).strip().split("\n")[2:]]
                for h in ("Pins on the connectors", "Pins that are taken"))
boards = {name: span(pins) for name, pins in lines}
check(boards and list(boards) == [r[0] for r in taken][:len(boards)], "vesc-express-pins.md: the two tables have other hardware")
# The connectors are from the datasheets. The text about each board has the pins of the table, and none of them is used for CAN or the SD card.
for name, said in re.findall(r"^- \*\*(.+?)\*\*(.*)$", page.split("## Pins on the connectors\n")[1].split("\n## ")[0], re.M):
    found = set().union(*(span(m) for m in re.findall(r"GPIO (\d+(?:(?:, | and | to )\d+(?!\d|\.\d))*)", said)))
    check(found == boards.get(name), "vesc-express-pins.md: pins of %s are %s in the text and %s in the table" % (name, found, boards.get(name)))
gnss = re.search(r"#ifdef HW_UART_COMM\s+comm_uart_init\([\s\S]*?#else\s+ublox_init\(", read(WS + "/vesc_express/main/main.c"))
check(gnss, "vesc-express-pins.md: what the UART is used for")
uarts = page.split("- UART: ")[1].split(" have it on RX 20 and TX 21.")[0]
for name, can, sd in taken:
    d = hw.get(name, {})
    pins = lambda *names: ", ".join(d[n] for n in names if n in d) or "none"
    check(d.get("HW_TARGET") == "esp32c3", "vesc-express-pins.md: %s is no ESP32-C3" % name)
    check(can == pins("CAN_TX_GPIO_NUM", "CAN_RX_GPIO_NUM"), "vesc-express-pins.md: CAN of %s" % name)
    check(sd == pins(*("SD_PIN_" + n for n in ("MOSI", "MISO", "SCK", "CS"))), "vesc-express-pins.md: SD card of %s" % name)
    uart = pins("UART_TX", "UART_RX")
    check(uart == ("21, 20" if name.removesuffix(" Expr") in uarts else "none") and (uart == "none") == ("HW_NO_UART" in d), "vesc-express-pins.md: UART of %s" % name)
    check(("HW_UART_COMM" in d) == (name == "Devkit C3"), "vesc-express-pins.md: %s and the VESC protocol on the UART" % name)
    leds = {"VESC Express T": "2, 3", "Duet Expr": "3"}.get(name, "none")
    check(pins("LED_RED_PIN", "LED_BLUE_PIN") == leds, "vesc-express-pins.md: LEDs of %s" % name)
    check(not [n for n in d if n.startswith("HW_ADC_CH")], "vesc-express-pins.md: other ADC pins on %s" % name)
    check(not boards.get(name, set()) & (span(can) | span(sd) | span(leds)), "vesc-express-pins.md: a pin of %s is on a connector and taken" % name)
    if name == "VL Link":
        used = span(can) | span(sd) | {int(n) for n in re.findall(r"^\(def (?:pin-\w+|modem-[rt]x) +(\d+)\)", read(WS + "/vesc_pkg/vl_link_status/code.lbm"), re.M)}
        check(used == set(range(11)) | {20, 21}, "vesc-express-pins.md: the VL Link does not use all of its pins")
for f in ("rmcore/demo_scooter.lbm", "wcore/test_hw.lbm"):
    code = read(WS + "/vesc_express/main/hwconf/vesc/" + f)
    check("(gpio-write 10 1)" in code and "(rgbled-init 2)" in code and "(rgbled-buffer 2 " in code, "vesc-express-pins.md: 5 V and LEDs in " + f)
uses = {n: use for pins, use in re.findall(r"^\| ([\d, to]+) \| (.+) \|$", page.split("## What each pin can do")[1].split("## ")[0], re.M) for n in span(pins)}
drawn = {n: name for _, pins in draw_images.PINS_EXPRESS.values() for n, name in pins.items()}
check(sorted(uses) == sorted(drawn) == list(range(22)), "vesc-express-pins.md: the pins are %s, and %s in the picture" % (sorted(uses), sorted(drawn)))
words = {"ADC": "reading a voltage with the ADC", "Digital": "but not the ADC", "Boot": "boot pin", "Flash": "flash memory", "USB D-": "USB D-",
         "USB D+": "D+", "UART RX": "RX", "UART TX": "TX"}
for n, name in drawn.items():
    check(words[name] in uses.get(n, ""), "express-pins.svg: pin %d is %s, and '%s' on the page" % (n, name, uses.get(n)))
for name, tx, rx in (("ESP32", "1", "3"), ("ESP32-C6", "16", "17"), ("ESP32-S3", "43", "44")):
    kits = [d for n, d in hw.items() if n and n.startswith("Devkit") and re.fullmatch(name.lower().replace("-", "") + r"(_\w+)?", d.get("HW_TARGET", ""))]
    check(kits and all((d["UART_TX"], d["UART_RX"]) == (tx, rx) for d in kits), "vesc-express-pins.md: UART of " + name)
    check(re.search(r"^\| %s \|.*\| %s, %s \|$" % (name, tx, rx), page, re.M), "vesc-express-pins.md: UART of %s in the table" % name)
    check(all(pins == ("16", "17") if name == "ESP32-S3" else pins == (None, None) for pins in ((d.get("CAN_TX_GPIO_NUM"), d.get("CAN_RX_GPIO_NUM")) for d in kits)), "vesc-express-pins.md: CAN of " + name)

print("%d pages, %d checks, %d bad" % (len(pages), checks, bad))
sys.exit(1 if bad else 0)

SAID_LIST = """
rt
str365 io
pack shows 0 v and there are no cells
the buttons do nothing
it turns the motor
the plot stays empty
the start of the plot is missing
the plot is slow or the script is late
nothing shows
all values are 0
the angles move while the device is still
the angles are wrong when accelerating
mag stays at 0
shift
before
with a computer
without a computer
from your own script
connected device is empty
the map does not show
wh and distances are 0 in the statistics
nothing runs
losses in the controller
heating
eddy currents
the plot is empty
could not load motor 1 configuration
the efficiency is far too low or the voltage far too high
the plot jumps back when zooming
the motor temperature is wrong
speed and distance are wrong
firmware 8 needs the sampled data package.
to catch a fault while riding
phase 1 to 3 current
phase 1 to 3 voltage
set fs first, or the frequencies are wrong.
nothing happens after start or t fault
sampling does not start with firmware 8
another package stops working while sampling
the power was cut.
no commands.
a limit.
scripts after the restart.
uses the default settings instead
do not raise the limits to get more power.
without a working sensor the motor is not protected.
the bms stops charging.
the battery is full.
there is no battery.
a thin or long battery cable
the battery is empty, weak or cold.
the bms or a fuse disconnected the battery.
a loose connector or a thin cable.
the power supply limits its current.
the setting is too high
not for most vehicles.
position control, robots and machines
amt22
as5047
as5x47u
connect the encoder
set up the motor without the encoder first
choose the type
check the signal.
detect.
check the ratio.
use it.
test.
abi
biss-c
the offset or ratio is wrong.
the encoder or magnet has moved
two motor wires were changed
abi encoder counts is wrong.
abi the index pulse is missing.
abi, also with pwm
abi, only at the first start after power on
"encoder support is not enabled"
a fault stopped the detection
another ratio each time
no fault does not mean that the encoder is right.
there is no fault for hall sensors.
sin/cos
vesc duet and duet xs
vesc maxim, maxim+ and pronto
vesc pronto shipped until 2026-03-15
spi encoders for the comm port
the voltage at the connector is higher and cannot be used for the settings
correction table.
abi on a vesc pronto with a green board
sin/cos without a correction table
write the motor configuration.
sensor mode is not on encoder
vesc minim
vesc maxim and maxim+ with ph in the hardware name
other controllers
abi and as5047
vesc classic and classic+
vesc maxim and maxim+
vesc maxim, maxim+, pronto and duet
vesc minim, classic, classic+ and duet xs
vesc pronto
"""
