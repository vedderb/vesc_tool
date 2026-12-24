#!/usr/bin/env python3
"""Checks the pages about VESC Tool against its source code.

check_ui.py [folder of vesc_tool]

- Every name in bold has to be a text in the user interface, a setting or a page.
- Every menu path (A > B > C) has to exist part by part, and settings have to be in the group that the path says.
- Every file and every function or name in the "sources" line has to exist.
- Every link to another page has to work.
- No page, also about CAN, calls a controller in general a VESC.
- The numbers in FACTS have to be the ones in the code and stand in the page.
"""
import glob, os, re, sys
import xml.etree.ElementTree as ET

ROOT = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(__file__), ".."))
DOC = os.path.join(os.path.dirname(os.path.abspath(__file__)), "data-analysis")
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
          glob.glob(ROOT + "/mobile/*.qml") + glob.glob(ROOT + "/res/qml/*.qml")):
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

pages = sorted(glob.glob(DOC + "/*.md"))
for f in pages:
    page, body = os.path.basename(f), read(f)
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

    for link in re.findall(r"\]\(([^)#]+)(?:#[^)]*)?\)", text):
        check(os.path.exists(os.path.join(DOC, link)), "%s: the link %s is broken" % (page, link))

    files = ""
    for word in re.search(r"^sources: (.*)$", head, re.M).group(1).replace(",", " ").split():
        if "(" in word or ")" in word or re.match(r"^[\d.:]+$", word):
            continue
        if word in ("vesc_tool", "bldc", "vesc_express", "vesc_pkg"):
            repo, files = os.path.join(WS, word) if word != "vesc_tool" else ROOT, ""
        elif re.search(r"\.(cpp|h|c|qml|xml)$", word) or word in ("res/config", "lispBM", "sampled_data", "logui"):
            paths = [os.path.join(repo, word), os.path.join(os.path.dirname(conf), word)]
            check(any(map(os.path.exists, paths)), "%s: the source %s does not exist" % (page, word))
            files += "".join(read(p) for p in paths if os.path.isfile(p))
            if word == "lispBM":
                files += read(repo + "/lispBM/README.md")
        elif word != "README":
            check(word in files, "%s: %s is not in its source" % (page, word))

# Numbers: page, words in the page, file, pattern in the code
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
    ("sampled-data.md", "which is 15000 with the default settings", os.path.relpath(conf, ROOT), r"<foc_f_zv>[\s\S]*?<valDouble>30000</valDouble>"),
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
    ("motor-analysis.md", "with 5 % margin", "pages/pagemotorcomparison.h", r"vbus_min = .*/ 0\.95;"),
]
for page, words, file, pattern in FACTS:
    check(words in read(os.path.join(DOC, page)), "%s: does not say '%s'" % (page, words))
    check(re.search(pattern, read(os.path.join(ROOT, file))), "%s: '%s' is not what %s has" % (page, words, file))

# VESC is a trademark, so controllers in general are not called that. Names such as VESC Tool and VESC ID are fine.
for f in sorted(glob.glob(os.path.dirname(DOC) + "/*/*.md")):
    for m in re.finditer(r"\b(?:an?|the|your|another|each|every|to|two|from|other) VESCs?\b(?!-based| (?:Tool|Express|ID|BMS|Labs|protocol|Dev)\b)|\bVESCs\b", read(f)):
        check(False, "%s: '%s' calls a controller VESC" % (os.path.basename(f), m.group(0)))
    checks += 1

# The keys of the log format
keys = set(re.findall(r'e\.key == "(\w+)"', read(ROOT + "/pages/pageloganalysis.h")))
log = read(DOC + "/log-analysis.md").split("Some keys have a meaning:")[1].split("## Problems")[0]
said = set(re.findall(r"`(\w+)`", log))
check(keys == said, "log-analysis.md: keys that differ from the code: %s" % (keys ^ said))

# The pages are built into VESC Tool for the help panel
here = os.path.dirname(os.path.abspath(__file__))
listed = set(re.findall(r"<file>(.*?)</file>", read(os.path.join(here, "documentation.qrc"))))
there = {os.path.relpath(f, here) for f in glob.glob(os.path.join(here, "*", "*.md"))}
for f in sorted(listed ^ there):
    check(False, "documentation.qrc: %s is %s" % (f, "not a page" if f in listed else "missing"))
check(True, "documentation.qrc")

print("%d pages, %d checks, %d bad" % (len(pages), checks, bad))
sys.exit(1 if bad else 0)

SAID_LIST = """
rt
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
with a computer
without a computer
from your own script
connected device is empty
the map does not show
wh and distances are 0 in the statistics
nothing runs
losses in the controller
gearing losses when braking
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
"""
