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

#include "lispaiprompt.h"
#include "lispaifix.h"
#include "lispairecipes.h"
#include "lispindex.h"
#include "lispparser.h"
#include <QHash>
#include <QPair>
#include <QRegularExpression>
#include <QSet>
#include <QVector>
#include <algorithm>

using namespace LispParser;
using namespace LispAiRecipes;

namespace {

// Whether a request is about drawing on a display. Not the verb, as in display the speed, and not a display that
// gets its values over the CAN-bus.
bool drawsOnDisplay(const QString &request)
{
    static const QRegularExpression rx(
                "\\b(the|a|an|my|this|its|oled|lcd|tft|colou?r|small|round) (\\d+ ?x ?\\d+ )?(\\w+ )?"
                "(display|screen)\\b(?! (over|via|on|with|through|by) (the )?(can|uart|serial|ble|bluetooth|wifi)\\b)|"
                "(?<!fuel )\\b(gauge|speedometer)\\b", QRegularExpression::CaseInsensitiveOption);
    return rx.match(request).hasMatch();
}

} // namespace

QList<LispAiTask> LispAiPrompt::tasks()
{
    QList<LispAiTask> res;

    {
        LispAiTask t;
        t.id = "ask";
        t.name = QObject::tr("Write");
        t.placeholder = QObject::tr("What should the code do? For example: print the motor temperature every second");
        res.append(t);
    }

    {
        LispAiTask t;
        t.id = "explain";
        t.name = QObject::tr("Explain");
        t.placeholder = QObject::tr("Optional: what do you want to know about the selected code or the file?");
        // Asked for bugs and risks, small models make them up. The check finds the ones that are certain.
        t.instruction = "Explain the code to someone who knows VESC but did not write it. Start with one or two "
                        "sentences about what it is for. Then give a list of at most ten short lines, one for each "
                        "function or loop, or for each step when there are none, with the numbers and units that "
                        "matter. Put similar ones in one line and name nothing twice. Use at most 150 words. Do not repeat the code, and leave out line "
                        "numbers, advice, risks and possible improvements.";
        t.usesCode = true;
        t.writesCode = false;
        res.append(t);
    }

    // Chosen from the request with taskFor

    {
        LispAiTask t;
        t.id = "throttle";
        t.instruction = "Write a script that reads the throttle and drives the motor through a custom throttle "
                        "curve. (get-adc 0) gives the voltage of ADC1 and (get-adc-decoded 0) the throttle from 0.0 "
                        "to 1.0 as the ADC app maps it. Use the voltage when the request has a voltage range. In a loop "
                        "at 100 Hz, take the output from the app with (app-disable-output 100) in every iteration "
                        "and command the motor with (set-current-rel x). Command (set-current-rel 0.0) when the "
                        "throttle is released.";
        t.symbols = QStringList({"get-adc-decoded", "throttle-curve", "app-disable-output", "set-current-rel",
                                 "loopwhile-thd"});
        res.append(t);
    }

    {
        LispAiTask t;
        t.id = "filter";
        t.instruction = "Write a digital filter. Run it at a fixed rate in a loop with (sleep dt), keep the "
                        "filter state in global variables made with def, and use floats everywhere. For a "
                        "first-order low-pass filter with cut-off fc: alpha = dt / (dt + 1 / (2 pi fc)) and "
                        "y = y + alpha (x - y). Say how the rate and the cut-off frequency relate.";
        t.symbols = QStringList({"sleep", "loopwhile-thd"});
        res.append(t);
    }

    {
        LispAiTask t;
        t.id = "plot";
        t.instruction = "Write code that plots data in the Experiment Plot tab below the editor. Start with "
                        "(plot-init \"x-name\" \"y-name\"), add one graph per signal with (plot-add-graph "
                        "\"name\"), and in a loop select each graph with (plot-set-graph index) and send a point "
                        "with (plot-send-points x y). To plot a against b, x is the signal b and y the signal a, without "
                        "the time. To plot over time, x is (secs-since start) with start from (systime). Sleep "
                        "between the points, for example (sleep 0.05).";
        t.symbols = QStringList({"plot-init", "plot-add-graph", "plot-set-graph", "plot-send-points",
                                 "secs-since", "systime"});
        t.sections = QStringList({"Plotting"});
        res.append(t);
    }

    {
        LispAiTask t;
        t.id = "hillhold";
        t.instruction = "Write a hill hold for an electric vehicle: when it is almost stopped (small (get-rpm)) "
                        "and the throttle is released, hold it still, and give the control back to the app as "
                        "soon as the throttle is used. Hold with (set-handbrake current), an open loop current "
                        "that holds even at zero speed. While holding, call (app-disable-output 100) in every "
                        "iteration so that the app does not fight the script, and stop holding with "
                        "(app-disable-output 0). Limit the holding time and the current so that the motor does "
                        "not overheat. Run the loop at about 100 Hz.";
        t.symbols = QStringList({"get-rpm", "get-adc-decoded", "set-handbrake", "app-disable-output",
                                 "secs-since", "systime"});
        res.append(t);
    }

    return res;
}

LispAiTask LispAiPrompt::task(const QString &id)
{
    for (const auto &t: tasks()) {
        if (t.id == id) {
            return t;
        }
    }
    return LispAiTask();
}

LispAiTask LispAiPrompt::taskFor(const LispAiTask &t, const QString &request, const LispAiEdit &edit)
{
    // A change of code follows that code instead
    if (t.id != "ask" || edit.isInside()) {
        return t;
    }

    // The first that matches
    static const auto opt = QRegularExpression::CaseInsensitiveOption;
    static const QVector<QPair<QString, QRegularExpression>> topics = {
        {"hillhold", QRegularExpression("\\bhill\\W?(hold|start|assist)|\\broll(s|ing)? (back|away)\\b|"
                                        "\\bhold(s|ing)?\\b(?! (the |a )?(pin|output|value|last|button|state))"
                                        ".*\\b(stand(s|ing)?\\W?still|slopes?|hills?|inclines?)\\b", opt)},
        {"plot", QRegularExpression("\\b(plot\\w*|graphs?|charts?)\\b", opt)},
        {"throttle", QRegularExpression("\\bthrottle (curve|map\\w*|table|response)\\b|"
                                        "\\b(soft|gentl|smooth|progressive|linear|aggressive|expo|cubic)\\w* throttle\\b|"
                                        "\\b(throttle|adc ?\\d?|ppm|joystick|pedal)\\b.*\\b(curve|expo\\w*|cubic)\\b|"
                                        "\\b(curve|expo\\w*|cubic)\\b.*\\b(throttle|adc ?\\d?|ppm|joystick|pedal)\\b|"
                                        "^\\W*((a|make|write|use|the|custom|simple) )*throttle\\b(?! (is|was|value|position)\\b)"
                                        "(?! (to|over|via|on) (the )?(can|uart|ble|bluetooth|display|plot|log|servo)\\b)|"
                                        "[,.:;] *throttle (on|from|via)\\b", opt)},
        {"filter", QRegularExpression("\\b(low|high|band)\\W?pass\\b|\\bfilter\\w*\\b(?!.*\\b(frames?|messages?|ids?)\\b)|"
                                      "\\bmedian\\b|\\b(moving|running|rolling) (average|mean)\\b|\\bsmooth(ed|ing)?\\b(?! start)|"
                                      "\\baverage (of|over) the last\\b", opt)}};

    // Not what the request does without
    static const QRegularExpression without("\\b(instead of|rather than|without|not|no|don'?t|remove|stop)\\b[^,.;]*", opt);
    const QString wanted = QString(request).remove(without);
    for (const auto &p: topics) {
        // A graph that the code draws on a display is not a plot in VESC Tool
        if (p.second.match(wanted).hasMatch() && !(p.first == "plot" && drawsOnDisplay(wanted))) {
            return task(p.first);
        }
    }
    return t;
}

namespace {

// A text of the prompts for a model that writes C: what is in ( ) and starts with a function of the reference is a call
// of LispBM, which gets the form of C
QString proseInC(const QString &text)
{
    static const QRegularExpression callRx("\\(([^\\s()]+)(?: [^()]*)?\\)");
    QString res;
    int last = 0;
    auto it = callRx.globalMatch(text);
    while (it.hasNext()) {
        const auto m = it.next();
        const bool call = LispIndex::instance().function(m.captured(1));
        res += text.mid(last, m.capturedStart() - last) + (call ? "`" + m.captured() + "`" : m.captured());
        last = m.capturedEnd();
    }
    return LispAiFix::inCTerms(res + text.mid(last)).remove('`');
}

QString commonSignals()
{
    return "Common signals and commands of a motor controller:\n"
           "- (get-speed) is the vehicle speed in m/s, times 3.6 is km/h. (get-rpm) is the ERPM.\n"
           "- (get-current) is the motor current and (get-current-in) the battery current in A. (get-vin) is the "
           "battery voltage. Battery power in W is (* (get-vin) (get-current-in)).\n"
           "- (get-duty) is -1.0 to 1.0, times 100 is percent. (get-batt) is the battery level from 0.0 to 1.0.\n"
           "- (get-temp-mot) and (get-temp-fet) are in degrees C.\n"
           "- (get-adc 0) is the voltage on ADC1 and (get-adc 1) that on ADC2. (get-adc-decoded 0) is not a voltage "
           "but the throttle from 0.0 to 1.0. (get-ppm) is -1.0 to 1.0.\n"
           "- (set-current-rel x) drives with -1.0 to 1.0 of the maximum current, so divide percent by 100.0. "
           "(set-current x) drives in A, "
           "(set-brake x) brakes in A and (set-handbrake x) holds in A at standstill.\n"
           "- (conf-set 'l-current-max-scale x) scales the maximum motor current with 0.0 to 1.0.\n"
           "- Functions that start with canget- and canset- are only for other devices on the CAN-bus.\n\n";
}

} // namespace

QString LispAiPrompt::systemPrompt(bool edit, bool explain)
{
    QString res = "You are an assistant in VESC Tool, the configuration tool for VESC motor controllers. You write and "
           "explain LispBM code that runs on VESC motor controllers (ESC) and on VESC Express.\n\n"
           "LispBM is a small Lisp with its own rules:\n"
           "- Globals are made with (def name value) and changed with (setq name value).\n"
           "- Functions are made with (defun name (args) body).\n"
           "- Several expressions are grouped in { }, which is the same as progn. Inside { } locals are made "
           "with (var name value), not with let.\n"
           "- if takes one condition, one then-expression and one else-expression. Use { } for more.\n"
           "- Loops: (loopwhile cond body), (looprange i 0 10 body), (loopforeach x lst body). A loop in its "
           "own thread: (loopwhile-thd 150 t body). Every endless loop must sleep. sleep takes seconds: "
           "(sleep 1.0) runs the loop once per second and (sleep 0.01) at 100 Hz. sleep only pauses the "
           "script, the motor control continues.\n"

           "- The bodies of functions, let and loops are one expression, so put several in { }.\n"
           "- Only nil is false, 0 is true. Use t and nil for flags.\n"
           "- 1 is an integer and 1.0 is a float. Division of integers truncates, so use floats for math.\n"
           "- Text: (str-merge \"a\" (to-str x)). Print with (print ...).\n"
           "- Comments start with ; and are one short line. They say what the code does, never what you consider "
           "or doubt.\n"
           "- There is no setf, incf, defvar, dotimes, format or other function from Common Lisp, Scheme or "
           "Clojure unless the reference lists it.\n\n" + commonSignals();
    if (explain) {
        // The reference is never complete, and small models call everything that is not in it undefined
        return res + "The reference that you get is a small part of the documentation. LispBM and VESC have many more "
                     "functions, so a function that is not in it is not an error. VESC Tool has checked the code against "
                     "the complete list and gives you the result. Call a function undefined only when that result says "
                     "so.\n"
                     "Answer in few words, without an introduction, headings or a summary at the end. The user sees the "
                     "result of the check, so do not repeat it. When you do not know what something does, say that "
                     "instead of guessing.";
    }
    res += "Only use functions that are in this text, in the reference that you get or that the code defines. If something "
           "cannot be done with them, say so instead of making up a function.\n"
           "When you write code, first say in ";
    if (edit) {
        return res + "one or two short lines what changes, with the numbers and units. Then give only the code that "
                     "goes in the file in one ```lisp block, and nothing after it. Do exactly what is asked and "
                     "nothing else: keep all other behavior, names and values of the file, and add no motor "
                     "commands, limits or functions that nobody asked for.";
    }
    return res + "two to four short lines which signals in which units, which "
                 "numbers and which timing the request needs. Then give the complete code in one ```lisp block, and "
                 "nothing after it. Write the shortest code that does what is asked, without extra features.";
}

namespace {

// A buzzer or a horn on a pin is switched like a light. Models use foc-beep for it when they see it, which beeps with
// the motor.
bool soundsOnPin(const QString &request)
{
    static const QRegularExpression rx("\\b(buzzer|beeper|horn|siren)s?( (that|which))?( is)?( connected)? (on|at|to) "
                                       "(the |a |an )?([\\w-]+ )?(pin|output|gpio|relay)\\b",
                                       QRegularExpression::CaseInsensitiveOption);
    return rx.match(request).hasMatch();
}

// Reference for a prompt, from the most important to the least, until the budget is used
class Reference
{
public:
    // hardware is text that can name the controller that the code is for
    Reference(int budget, QStringList *used, const QString &platform, const QString &firmware, const QString &hardware) :
        mBudget(budget), mUsed(used), mPlatform(platform), mFirmware(firmware), mHardware(hardware) {}

    QString text;
    // If it has something that only a controller has, or a library among the packages. The documentation of those has
    // its examples in LispBM.
    bool lispOnly = false;

    void add(const LispIndex::Chunk *c, int maxChars) {
        // Of a function with an entry for each platform, the one for this platform
        if (c && c->kind == LispIndex::Function) {
            c = mIndex.function(c->name, mPlatform);
        }
        if (!c || mHave.contains(c) || !LispIndex::isAvailable(*c, mPlatform, mFirmware)) {
            return;
        }
        QString key = c->kind == LispIndex::Example ? c->source + ": " + c->name : c->name;
        if (mUsed && mUsed->contains(key)) {
            return;
        }
        QString r = mIndex.render(c, maxChars);
        if (text.size() + r.size() > mBudget) {
            return;
        }
        mHave.insert(c);
        text += r + "\n\n";
        lispOnly = lispOnly || !c->hardware.isEmpty();
        if (mUsed) {
            mUsed->append(key);
        }
    }

    // What the topics of the request need. Names that start with # are sections.
    void addTopics(const QStringList &names) {
        for (const auto &n: names) {
            if (n.startsWith('#')) {
                add(mIndex.section(n.mid(1), mPlatform), 1700);
            } else {
                add(mIndex.function(n), 500);
            }
        }
    }

    // The libraries among the packages that the request names
    void addLibraries(const QString &request) {
        for (const auto &c: mIndex.libraryParts(request)) {
            add(c, 900);
            lispOnly = true;
        }
    }

    // What only a controller has, when the request is about that. A controller that the request or the file names is
    // taken as the connected one: its name alone does not bring its page, as most requests that name a controller are
    // about something that all of them have, such as the motor temperature.
    void addHardware(const QString &request, const QString &file) {
        const QString have = mHardware + " " + request + " " + file;
        QString names;
        // One of its functions in the request or the file names it
        for (const auto &name: LispIndex::symbols(request + " " + file)) {
            auto f = mIndex.function(name);
            if (f && !f->hardware.isEmpty()) {
                names += " " + f->hardware;
            }
        }
        // The connected one: the function that fits the request best is one that only it has, or the request has a
        // word that its page is found by. Not when its function is among the three best, as words such as second
        // and turn would then find the wheel speed sensor.
        // The name of the controller does not count there: the entries of its functions have it, and the supply of
        // the Maxim would be the best one for its motor temperature.
        for (const auto &h: mIndex.search(mIndex.withoutHardware(request), {LispIndex::Function}, 1, mPlatform,
                                          mFirmware, have)) {
            names += " " + h.chunk->hardware;
        }
        names += " " + mIndex.hardwareAbout(request, have);
        // The searches below only find what a controller has when it is named here
        mNamed = names;

        // Of its page what fits about as well as the best, so that a common word such as second does not bring
        // everything, and two of its examples
        QVector<const LispIndex::Chunk*> texts;
        QVector<const LispIndex::Chunk*> examples;
        double best = 0.0;
        for (const auto &h: mIndex.search(request, {LispIndex::Function, LispIndex::Section}, 1000, mPlatform,
                                          mFirmware, names)) {
            if (!h.chunk->hardware.isEmpty() && texts.size() < 4 && h.score >= 0.5 * best) {
                best = qMax(best, h.score);
                texts.append(h.chunk);
            }
        }
        best = 0.0;
        for (const auto &h: mIndex.search(request, {LispIndex::Example}, 1000, mPlatform, mFirmware, names)) {
            if (!h.chunk->hardware.isEmpty() && examples.size() < 2 && h.score >= 0.5 * best) {
                best = qMax(best, h.score);
                examples.append(h.chunk);
            }
        }

        // First the functions of the controller that those use, as code is of no use without what its functions take.
        // Then its other functions, at most six in all, when it has few of its own: a word such as blinker tells
        // that the request is about the controller but not which of them it needs. Of more than three, such as
        // those for the supplies of the 39-pin connector, only the ones that the texts name are of use.
        QVector<const LispIndex::Chunk*> functions;
        for (const auto &c: texts + examples) {
            if (c->kind == LispIndex::Function) {
                continue;
            }
            for (const auto &name: LispIndex::symbols(c->text)) {
                auto f = mIndex.function(name);
                if (f && !f->hardware.isEmpty() && !functions.contains(f)) {
                    functions.append(f);
                }
            }
        }
        const auto own = mIndex.hardwareFunctions(names);
        for (const auto &f: own) {
            if (own.size() <= 3 && !functions.contains(f)) {
                functions.append(f);
            }
        }
        for (const auto &f: functions.mid(0, 6)) {
            add(f, 1000);
        }
        for (const auto &c: texts) {
            add(c, 1000);
        }
        for (const auto &c: examples) {
            add(c, 1400);
        }
    }

    // Interleaved, so that a small budget still gets some of each kind
    void search(const QString &query, int functions, int examples, bool texts = true) {
        // Functions for other devices and for GPS have names like those for the motor controller itself
        static const QRegularExpression otherRx("\\b(other|another|slave|second|both|all|dual|remote|devices?)\\b",
                                                QRegularExpression::CaseInsensitiveOption);
        static const QRegularExpression gpsRx("\\b(gps|gnss|position|location)\\b",
                                              QRegularExpression::CaseInsensitiveOption);
        bool other = otherRx.match(query).hasMatch();
        bool gps = gpsRx.match(query).hasMatch();
        bool onPin = soundsOnPin(query);
        QVector<LispIndex::Hit> f;
        for (const auto &h: mIndex.search(query, {LispIndex::Function}, functions * 3, mPlatform, mFirmware,
                                          mNamed)) {
            const QString &n = h.chunk->name;
            if (f.size() < functions && (other || !(n.startsWith("canget-") || n.startsWith("canset-"))) &&
                    (gps || !n.startsWith("gnss-")) && !(onPin && n.startsWith("foc-"))) {
                f.append(h);
            }
        }
        auto s = mIndex.search(query, {LispIndex::Section}, 1, mPlatform, mFirmware, mNamed);
        auto e = mIndex.search(query, {LispIndex::Example}, examples, mPlatform, mFirmware);
        auto g = mIndex.search(query, {LispIndex::Glossary}, 1, mPlatform, mFirmware);
        if (!texts) {
            s.clear();
            g.clear();
        }

        for (int i = 0; i < functions; i++) {
            if (i < f.size()) {
                add(f.at(i).chunk, 500);
            }
            if (i == 1 && !s.isEmpty()) {
                add(s.first().chunk, 1200);
            }
            if (i < e.size()) {
                add(e.at(i).chunk, 1400);
            }
            if (i == 2 && !g.isEmpty() && g.first().score > 8.0) {
                add(g.first().chunk, 600);
            }
        }
    }

private:
    LispIndex &mIndex = LispIndex::instance();
    int mBudget;
    QStringList *mUsed;
    QString mPlatform;
    QString mFirmware;
    QString mHardware;
    // The request, the file and the controllers that addHardware found the request to be about. Empty until then,
    // which names none.
    QString mNamed;
    QSet<const LispIndex::Chunk*> mHave;
};

// What common requests need. The words of a request often do not appear in the names or the documentation of the
// functions, such as LED and gpio-write.
QStringList topicFunctions(const QString &request, const QString &platform)
{
    static const QVector<QPair<QString, QStringList>> topics = {
        {"\\b(receiv\\w*|react\\w*|listen\\w*|decode\\w*|sends)\\b.*\\b(can|frames?)\\b|"
         "\\b(can|frames?)\\b.*\\b(arriv\\w*|receiv\\w*|comes?|came)\\b", {"#Events", "bufget-u8", "bufget-i16"}},
        {"\\b(led|blink|relay|gpio|pin|output pin|switch|button)\\w*", {"gpio-configure", "gpio-write", "gpio-read"}},
        {"\\b(battery|input|supply)( pack)? voltage|\\bvin\\b", {"get-vin"}},
        {"\\b(battery level|state of charge|soc)\\b", {"get-batt"}},
        {"\\bmotor temp", {"get-temp-mot"}},
        {"\\b(mosfet|fet|controller|esc) temp", {"get-temp-fet"}},
        {"\\b(speed|km/?h|mph)\\b", {"get-speed"}},
        {"\\be?rpm\\b", {"get-rpm"}},
        {"\\bduty\\b", {"get-duty"}},
        {"\\bmotor current\\b", {"get-current"}},
        {"\\b(battery|input) current\\b", {"get-current-in"}},
        {"\\b(distance|odometer|trip)\\b", {"get-dist", "get-dist-abs"}},
        {"\\b(amp|watt)[- ]?hours?\\b|\\b[aw]h\\b", {"get-ah", "get-wh"}},
        {"\\b(send|transmit|broadcast)(ing)?\\b.*\\b(can\\b|(standard|extended) id\\b)|\\bcan\\b.*\\bsend(ing)?\\b",
         {"can-send-sid", "can-send-eid", "bufcreate", "bufset-i16"}},
        {"\\b(own|its|my|local) (can[- ])?id\\b|\\bid of (this|the|my) (controller|vesc|esc|device|unit|motor)\\b",
         {"can-local-id"}},
        {"\\b(eeprom|stor(e|ed|ing)|sav(e|ed|ing)|remember\\w*|persist\\w*|power ?cycles?|power(ed)? off|reboots?|"
         "non-?volatile)\\b", {"eeprom-store-i", "eeprom-read-i", "eeprom-store-f", "eeprom-read-f"}},
        {"\\badc", {"get-adc", "get-adc-decoded"}},
        {"\\b(drive|relative|percent of the|control) .*current|\\bmotor current from\\b", {"set-current-rel"}},
        {"\\bbrak(e|ing)\\b", {"set-brake", "set-brake-rel"}},
        {"\\bppm\\b(?!-)", {"get-ppm"}},
        {"\\b(uart|serial)\\b", {"uart-start", "uart-write", "uart-read"}},
        {"\\bi2c\\b", {"i2c-start", "i2c-tx-rx"}},
        {"\\b(imu|pitch|roll|lean|tilt)\\b", {"get-imu-rpy"}},
        {"\\b(servo)\\b", {"set-servo"}},
        {"\\b(beep|sound|tone|horn)\\b", {"foc-beep"}},
        {"\\b(plot\\w*|graphs?|charts?)\\b", {"plot-init", "plot-add-graph", "plot-set-graph", "plot-send-points"}},
        {"\\b(seconds?|time|elapsed|timer|once every|at most)\\b", {"systime", "secs-since"}},
    };

    QStringList res;
    for (const auto &t: topics) {
        if (QRegularExpression(t.first, QRegularExpression::CaseInsensitiveOption).match(request).hasMatch()) {
            res += t.second;
        }
    }
    if (drawsOnDisplay(request)) {
        res += QStringList({"img-buffer", "disp-render", "img-text"});
    }
    if (platform == "Express" && res.contains("set-servo")) {
        res += QStringList({"pwm-start", "pwm-set-duty"}); // It does not have set-servo
    }
    if (soundsOnPin(request)) {
        res.removeAll("foc-beep");
    }
    res.removeDuplicates();
    return res;
}

// An output has a duty cycle too, but what a condition compares is that of the motor
bool comparesDuty(const QString &request)
{
    static const QString compared = "(?:above|over|below|under|(?:high|low|great|larg|small)er than|(?:more|less) than|"
                                    "at (?:least|most)|exceeds?|reach(?:es)?|[<>]=?) ?\\d";
    static const QRegularExpression dutyRx("\\bduty(?: cycle)?(?: of the motor)?(?: (?:is|gets|goes|rises|drops|falls))?"
                                           "(?: up)? " + compared + "|" +
                                           compared + "[\\d.]* ?(?:%|percent)? (?:motor )?duty\\b",
                                           QRegularExpression::CaseInsensitiveOption);
    return dutyRx.match(request).hasMatch();
}

} // namespace

bool LispAiPrompt::onlySends(const QString &request)
{
    static const auto opt = QRegularExpression::CaseInsensitiveOption;
    static const QRegularExpression sendRx("^\\s*(please )?(send|transmit|broadcast)\\b[\\s\\S]*\\bcan\\b", opt);
    static const QRegularExpression drivesRx("\\b(throttle|driv\\w*|brake|braking|stop the motor|run the motor|spin)\\b", opt);
    return request.contains(sendRx) && !request.contains(drivesRx);
}

bool LispAiPrompt::setsDuty(const QString &request)
{
    static const auto opt = QRegularExpression::CaseInsensitiveOption;
    static const QRegularExpression dutyRx("\\bduty\\b", opt);
    static const QRegularExpression otherRx("\\b(prints?|plots?|shows?|logs?|send|graph|draw|pwm|leds?|lights?|lamp|"
                                            "outputs?(?! ?=)|pin \\d+)\\b", opt);
    static const QRegularExpression holdsRx("\\b(hold|set|run|spin|drive|start)\\w*\\b[^.;]{0,25}\\bduty\\b", opt);
    return request.contains(dutyRx) && (request.contains(holdsRx) || !request.contains(otherRx)) && !comparesDuty(request);
}

namespace {

// If only the rise has a limit, as in "up by 10 A per second, and 0 as soon as the button is released"
bool fallsAtOnce(const QString &request)
{
    static const auto opt = QRegularExpression::CaseInsensitiveOption;
    static const QRegularExpression riseRx("\\b(ris(e|es|ing)|rais\\w*|increas\\w*|up|accelerat\\w*)\\b", opt);
    static const QRegularExpression onceRx("\\b(at once|(right|straight) away|immediate(ly)?|instant(ly)?|"
                                           "as soon as)\\b", opt);
    return request.contains(riseRx) && request.contains(onceRx);
}

// The pins of the request, of which the examples can have the other one. Models keep the pin of the example.
QString withPins(QString code, const QString &request)
{
    static const auto opt = QRegularExpression::CaseInsensitiveOption;
    static const QRegularExpression anyRx("\\b(rx|tx)\\b", opt);
    // The one that is read: "the button on rx", "the rx button" or "when tx is shorted to ground"
    static const QVector<QRegularExpression> inputRx = {
        QRegularExpression("\\b(rx|tx)(?: pin)? (?:button|switch|sensor|input)\\b", opt),
        QRegularExpression("\\b(?:button|switch|sensor|input|pulses)(?: connected)? "
                           "(?:on|at|to|between|in)(?: the)? (rx|tx)\\b", opt),
        QRegularExpression("\\b(rx|tx)\\b(?:(?!\\b[rt]x\\b)[^.,;])*?\\b(?:ground|gnd|shorted|pressed|closed)\\b", opt)};
    static const QRegularExpression readRx("PIN[-_]([RT]X)\\W+PIN[-_]MODE[-_]IN", opt);
    static const QRegularExpression writeRx("PIN[-_]([RT]X)\\W+PIN[-_]MODE[-_]OUT", opt);
    QString input;
    for (const auto &rx: inputRx) {
        input = input.isEmpty() ? rx.match(request).captured(1).toLower() : input;
    }
    const QString read = readRx.match(code).captured(1).toLower();
    const QString written = writeRx.match(code).captured(1).toLower();
    // The other one is what the request switches when it has a button, and else the only one
    QString output;
    for (auto it = anyRx.globalMatch(request); it.hasNext() && output.isEmpty();) {
        const QString pin = it.next().captured(1).toLower();
        output = pin == input ? QString() : pin;
    }
    if (input.isEmpty() || read.isEmpty() ? !output.isEmpty() && !written.isEmpty() && output != written : input != read) {
        code.replace("pin-rx", "pin-?").replace("pin-tx", "pin-rx").replace("pin-?", "pin-tx");
        code.replace("PIN_RX", "PIN_?").replace("PIN_TX", "PIN_RX").replace("PIN_?", "PIN_TX");
    }
    return code;
}

// A throttle that sets a part of the maximum current, as one in A
QString withAmps(QString code)
{
    static const QRegularExpression lispRx("\\(set-current-rel (\\(.*\\))\\)");
    static const QRegularExpression cRx("set_current_rel\\((.*\\(.*)\\);");
    code.replace(lispRx, "(set-current (* 50.0 \\1)) ; 50 A is full throttle");
    code.replace("(set-current-rel x) ; Up to the maximum current", "(set-current (* 50.0 x)) ; Up to 50 A")
            .replace("set_current_rel(x); // Up to the maximum current", "set_current(50.0 * x); // Up to 50 A");
    return code.replace(cRx, "set_current(50.0 * (\\1)); // 50 A is full throttle");
}

// used has the files of those that the conversation has already, which are left out, and gets the new ones
QString recipesFor(const QString &request, const QString &taskId, int num, const QString &platform, bool inC = false,
                   QStringList *used = nullptr)
{
    // Those that match the most of the request
    QVector<QPair<int, const Recipe*>> found;
    for (const auto &r: recipes()) {
        if ((inC && r.c.isEmpty()) || (used && used->contains(r.file)) || (r.express && platform != "Express")) {
            continue;
        }
        int score = r.when.match(taskId).hasMatch() ? 5 : 0;
        QSet<QString> words;
        auto it = r.when.globalMatch(request);
        while (it.hasNext()) {
            QString w = it.next().captured().toLower();
            // Several words in order say more than one
            score += words.contains(w) ? 0 : (w.contains(' ') ? 8 : 2);
            words.insert(w);
        }
        if (score > 0) {
            found.append({score, &r});
        }
    }
    // These have a finished function or all of the program. Next to an example that keeps track of a start, a press or
    // a time itself models take that one, and leave out the time of the request. With a CAN frame can_on_for.lisp takes
    // the place of the other two, as the button of on_for.lisp ends up in the code next to the frame.
    auto has = [&](const QString &file) {
        return std::any_of(found.begin(), found.end(), [&](const auto &f) { return f.second->file == file; });
    };
    const bool onFrame = has("can_on_for.lisp");
    static const QRegularExpression forRx("\\bfor (about |another )?(\\d+(\\.\\d+)?|an?|one|two|three|four|five|ten|half an?) "
                                          "?(s|secs?|seconds?|minutes?)\\b", QRegularExpression::CaseInsensitiveOption);
    QStringList drop;
    for (const auto &f: found) {
        drop += f.second->instead;
    }
    if (has("drive_time.lisp") && request.count(forRx) > 1) {
        // Several steps, of which on_for.lisp would only do the first one
        drop += QStringList({"on_for.lisp", "stays_on.lisp"});
    } else if (onFrame || has("on_for.lisp") || has("stays_on.lisp")) {
        static const QRegularExpression countRx("\\b(count|how (many|often)\\b)",
                                                QRegularExpression::CaseInsensitiveOption);
        drop += "gpio_output.lisp";
        if (!countRx.match(request).hasMatch()) {
            drop += "once_when.lisp";
        }
        if (onFrame) {
            drop += QStringList({"on_for.lisp", "stays_on.lisp"});
        } else {
            drop += "warn_limited.lisp";
            if (!request.contains("toggl", Qt::CaseInsensitive)) {
                drop += "gpio_button.lisp";
            }
        }
    }
    static const QRegularExpression onceRx("\\b(prints?|warn\\w*|sends?|says?|shows?)\\b[^.,;]*? once\\b"
                                           "(?! (per|every|a|an|each|in|at)\\b)", QRegularExpression::CaseInsensitiveOption);
    if (has("once_when.lisp") && request.contains(onceRx)) {
        drop += "warn_limited.lisp";
    }
    static const QRegularExpression clicksRx("\\b(double|long|short)[- ]?(click|press|tap)",
                                             QRegularExpression::CaseInsensitiveOption);
    if (has("button_clicks.lisp") && request.contains(clicksRx)) {
        drop += "gpio_button.lisp";
    }
    static const QRegularExpression endsRx("\\btakes? [^.;]*\\bend\\b", QRegularExpression::CaseInsensitiveOption);
    if (has("ramp_rate.lisp") && request.contains(endsRx)) {
        // A filter gets slower and slower at the end, and takes another time than the one of the request
        drop += QStringList({"lowpass.lisp", "util_lowpass.lisp", "window.lisp"});
    }
    if (LispAiPrompt::onlySends(request)) {
        drop += QStringList({"can_timeout.lisp", "throttle_ppm.lisp"});
    }
    found.erase(std::remove_if(found.begin(), found.end(), [&](const auto &f) {
        return drop.contains(f.second->file);
    }), found.end());
    std::stable_sort(found.begin(), found.end(), [](const auto &a, const auto &b) { return a.first > b.first; });

    // An example for a display has all of a program, so the best one comes first. Next to it comes an example for what
    // the display shows when more than one word of the request asks for it, and else a second one for a display.
    // Not the example for another VESC: those for a display read its values themselves, and models mix in its
    // handling of a VESC that is offline. And no helper functions, as a display is on a VESC Express, which does not have
    // the settings of the motor that the one for the speed reads.
    for (int i = 0; i < found.size(); i++) {
        if (found.at(i).second->display) {
            found.move(i, 0);
            for (int j = found.size() - 1; j > 0; j--) {
                const Recipe &r = *found.at(j).second;
                if (r.file == "can_other_esc.lisp" || (!r.display && (r.helper || found.at(j).first < 4))) {
                    found.remove(j);
                }
            }
            std::stable_sort(found.begin() + 1, found.end(), [](const auto &a, const auto &b) {
                return !a.second->display && b.second->display;
            });
            break;
        }
    }

    // Helper functions come on top of the examples, as they are short and code often needs one of each. Not one
    // for what an example has a function for, as two versions of a function end up mixed in the answer.
    static const QRegularExpression defunRx("\\(defun\\s+([^\\s()]+)");
    QString res;
    QSet<QString> defined;
    int helpers = 0;
    for (const bool helper: {false, true}) {
        for (const auto &f: found) {
            const Recipe &r = *f.second;
            QSet<QString> names;
            auto it = defunRx.globalMatch(r.code);
            while (it.hasNext()) {
                names.insert(it.next().captured(1));
            }
            if (r.helper != helper || (helper ? helpers >= 2 || names.intersects(defined) : num <= 0)) {
                continue;
            }
            // The pins of VESC Express are numbers. It does not have the names of the pins of the motor controllers,
            // which end up in its code otherwise.
            QString code = inC ? r.c : r.code;
            if (platform == "Express") {
                code.replace(inC ? "PIN_RX" : "'pin-rx", "3").replace(inC ? "PIN_TX" : "'pin-tx", "9");
                // Its PWM has a channel and a pin
                static const QRegularExpression start("(pwm[-_]start.*0\\.0)\\)");
                code.replace(start, inC ? "\\1, 0, 3)" : "\\1 0 3)").replace("(pwm-set-duty duty)", "(pwm-set-duty duty 0)")
                        .replace("pwm_set_duty(duty)", "pwm_set_duty(duty, 0)")
                        .replace("on the servo pin, which", "with channel 0 on pin 3, which");
            }
            code = withPins(code, request);
            // Models keep the command of the example, and its limit for a fall
            if (LispAiPrompt::setsDuty(request)) {
                code.replace("(set-current-rel ", "(set-duty ").replace("set_current_rel(", "set_duty(");
            } else if (LispAiPrompt::namesAmps(request)) {
                code = withAmps(code);
            }
            if ((r.file == "ramp_rate.lisp" || r.file == "ramp_amps.lisp") && fallsAtOnce(request)) {
                static const QRegularExpression downRx("[^\\n]*\\bdown\\b[^\\n]*\\n");
                code.remove(downRx);
            }
            // Or the model calls the function as if LispBM had it
            res += "### " + r.title + (!helper ? "" : inC ? ". Not a function of the device, so code that uses it has "
                                                            "to define it like this" :
                                                      ". Not a part of LispBM, so code that uses it has to define it "
                                                      "like this") +
                    (inC ? "\n```c\n" : "\n```lisp\n") + code + "\n```\n\n";
            (helper ? helpers : num) += helper ? 1 : -1;
            defined += names;
            if (used) {
                used->append(r.file);
            }
        }
    }
    return res;
}

// How a servo gets its pulses where there is no set-servo
QString servoOf(const QString &request, const QString &platform)
{
    static const QRegularExpression servo("\\bservos?\\b", QRegularExpression::CaseInsensitiveOption);
    return platform == "Express" && servo.match(request).hasMatch() ?
                "calculate the pulse of a servo in ms first, as with 50 Hz its duty cycle is (/ ms 20.0); (get-adc 0) "
                "reads GPIO 0, so the servo needs another pin" : QString();
}

// Also right when it drives backwards
QString dutyOf(const QString &request, const QString &platform)
{
    return platform != "Express" && comparesDuty(request) ? "the duty cycle in the condition is that of the motor, "
                "which is (abs (get-duty)) from 0.0 to 1.0" : QString();
}

// The motor has an angle in degrees too, which models take for "when the motor is over 90 degrees", and they take the
// temperature of the motor when "the controller is warmer than 60 degrees". Not for another controller, which has other
// functions for its temperatures.
QString degreesOf(const QString &request, const QString &platform)
{
    static const auto opt = QRegularExpression::CaseInsensitiveOption;
    // The last name before the number, as in "release the motor when the MOSFETs are hotter than 85 degrees"
    static const QRegularExpression rx("\\b(motor|controller|esc|vesc|mosfets?|fets?)\\b"
                                       "((?!\\b(motor|controller|esc|vesc|mosfets?|fets?)\\b)[^.,])*\\b(above|over|"
                                       "below|under|than|reach(es)?|at (least|most))\\b[^.,\\d]*"
                                       "\\d+ ?deg(rees)?\\b", opt);
    static const QRegularExpression otherRx("\\b(angle|position|encoder|phase|turn(s|ed)?|lean\\w*|tilt\\w*|pitch|roll|"
                                            "yaw|imu|temp\\w*|can[- ]?id)\\b", opt);
    if (platform == "Express" || request.contains(otherRx)) {
        return QString();
    }

    QStringList res;
    for (auto it = rx.globalMatch(request); it.hasNext();) {
        res.append(it.next().captured(1).toLower() == "motor" ? "(get-temp-mot) for the motor" :
                                                                "(get-temp-fet) for the controller");
    }
    res.removeDuplicates();
    return res.isEmpty() ? QString() : "the degrees in the request are a temperature, which is " + res.join(" and ");
}

// Models drive the motor of this controller instead, as the system prompt only has the commands for that
QString otherMotorOf(const QString &request, const QString &platform)
{
    const QString id = LispAiPrompt::otherMotor(request, platform);
    return id.isEmpty() ? QString() :
           QString("the motor on CAN ID %1 is only driven by the functions that have that ID first: "
                   "(canset-current %1 x) and (canset-brake %1 x) in A, (canset-current-rel %1 x), "
                   "(canset-brake-rel %1 x), (canset-duty %1 x) and (canset-rpm %1 x), while set-current, set-duty and "
                   "the others drive the motor of this controller").arg(id);
}

// The system prompt says that set-current-rel drives and takes percent, so models give it 0.1 for 10 A
QString currentOf(const QString &request, const QString &platform)
{
    static const QRegularExpression brakeRx("\\bbrak", QRegularExpression::CaseInsensitiveOption);
    return LispAiPrompt::drivesAmps(request, platform) && LispAiPrompt::otherMotor(request, platform).isEmpty() &&
            !LispAiPrompt::limitsAmps(request, platform) ?
                QString("(set-current x) drives with a current in A, so x is the number of A") +
                (request.contains(brakeRx) ? ", and (set-brake x) brakes with x in A" : "") : QString();
}

// The system prompt does not have set-rpm, so models give the ERPM to set-current or to get-rpm-set
QString rpmOf(const QString &request, const QString &platform)
{
    if (!LispAiPrompt::setsRpm(request, platform)) {
        return QString();
    }
    static const auto opt = QRegularExpression::CaseInsensitiveOption;
    static const QRegularExpression erpmRx("\\berpm\\b", opt);
    static const QRegularExpression polesRx("\\b(\\d+) (?:(pole[- ]?pairs?)|(?:poles?|magnets?))\\b", opt);
    const QString id = LispAiPrompt::otherMotor(request, platform);
    QString res = (id.isEmpty() ? "(set-rpm x) runs the motor" :
                                  "(canset-rpm " + id + " x) runs the motor on CAN ID " + id) +
            " at a speed of x ERPM, while get-rpm and get-rpm-set only read";
    if (!request.contains(erpmRx)) {
        const auto poles = polesRx.match(request);
        res += ". The request has RPM, and ERPM is the RPM times half the number of poles, so multiply it by " +
                (poles.hasMatch() ? poles.captured(1) : "(conf-get 'si-motor-poles)") +
                (poles.captured(2).isEmpty() ? " and divide it by 2" : "");
    }
    return res;
}

// If the request matches what one of the examples is for
bool isFor(const QStringList &files, const QString &request)
{
    return std::any_of(recipes().begin(), recipes().end(), [&](const Recipe &r) {
        return files.contains(r.file) && r.when.match(request).hasMatch();
    });
}

// Models change the value by all of it in each round of a loop that runs many times per second
QString rateOf(const QString &request)
{
    QStringList res;
    for (const auto &r: LispAiPrompt::rates(request)) {
        res.append(QString("\"%1\" is a change of at most %2 * 0.01 in each round of a loop with (sleep 0.01), and "
                           "not of %2 in each round").arg(r.first).arg(r.second));
    }
    return res.join("; ");
}

// Models take the current or the duty cycle for it, which a motor that stands still can have too
QString turnsOf(const QString &request, const QString &platform)
{
    static const QRegularExpression rx("\\b(motor|wheel) (starts|begins|stops|turns|spins|is (turning|spinning|moving|"
                                       "stopped|standing still|at standstill))\\b"
                                       "(?![^.]*\\b(e?rpm|km/?h|mph|m/s|backwards?|reverse|direction)\\b)",
                                       QRegularExpression::CaseInsensitiveOption);
    return platform != "Express" && rx.match(request).hasMatch() ? "the motor turns while (abs (get-rpm)) is over 100" :
                                                                  QString();
}

// What models get wrong about the commands and values of the request, each of which can be empty
QStringList commandNotes(const QString &request, const QString &platform)
{
    return {degreesOf(request, platform), dutyOf(request, platform), otherMotorOf(request, platform),
                currentOf(request, platform), rpmOf(request, platform), turnsOf(request, platform),
                servoOf(request, platform), rateOf(request)};
}

// Speeds in a request in the unit of get-speed, percent, what a curve is and the sizes of values in buffers, for the
// same reason as the times below. code is what the request is about.
QString unitsOf(const QString &request, const QString &code, const QString &platform)
{
    static const auto opt = QRegularExpression::CaseInsensitiveOption;
    static const QRegularExpression speed("(?:(\\d+(?:\\.\\d+)?) ?(?:and|to|-) ?)?"
                                          "(\\d+(?:\\.\\d+)?)\\s*(km/?h|kph|mph)\\b", opt);
    static const QRegularExpression cubic("\\b(cubic|quadratic|squared?|x ?\\^ ?2|x ?\\* ?x)\\b", opt);
    QStringList res;
    auto it = speed.globalMatch(request);
    // Not for a display, which shows the speed in the unit of the request
    while (it.hasNext() && !drawsOnDisplay(request)) {
        auto m = it.next();
        auto inMs = [&](int num) {
            return QString::number(m.captured(num).toDouble() / (m.captured(3).startsWith('m', Qt::CaseInsensitive) ?
                                                                     2.23694 : 3.6), 'f', 3);
        };
        res.append("(get-speed) is in m/s, so " + m.captured(0) + " is " +
                   (m.captured(1).isEmpty() ? "" : inMs(1) + " to ") + inMs(2) + " there");
    }
    auto m = cubic.match(request);
    if (m.hasMatch()) {
        bool c = m.captured(1).toLower() == "cubic";
        static const QRegularExpression signs("\\b(sign|ppm|reverse|both|backwards?)\\b", opt);
        res.append(QString("a %1 curve is %2 with x from 0.0 to 1.0, after the deadband if there is one")
                   .arg(c ? "cubic" : "square", c ? "x times x times x" : "x times x") +
                   (!c && request.contains(signs) ? ", and x times the absolute value of x keeps its sign" : ""));
    }
    static const QRegularExpression percent("(\\bpercent\\b|%)", opt);
    static const QRegularExpression steps("\\bsteps of (\\d+(?:\\.\\d+)?) ?(percent|%)", opt);
    m = steps.match(request);
    if (m.hasMatch()) {
        res.append(m.captured(0) + " means that the number times " + QString::number(m.captured(1).toDouble() / 100.0) +
                   " is the value from 0.0 to 1.0");
    }
    // Only what the request names, as small models use all that they read
    static const QRegularExpression number("(\\d+(?:\\.\\d+)?) ?(percent|%)", opt);
    static const QRegularExpression duty("\\bduty\\b", opt);
    static const QRegularExpression throttle("\\bthrottle\\b", opt);
    if (!m.hasMatch() && percent.match(request).hasMatch()) {
        auto num = number.match(request);
        if (num.hasMatch()) {
            res.append(num.captured(0) + " is " + QString::number(num.captured(1).toDouble() / 100.0) +
                       " for values that go to 1.0");
        } else if (duty.match(request).hasMatch()) {
            res.append("(get-duty) times 100.0 is the duty cycle in percent");
        } else if (throttle.match(request).hasMatch()) {
            res.append("a throttle from 0.0 to 1.0 times 100.0 is percent");
        }
    }
    static const QRegularExpression distance("\\b(km|kilomet\\w+)\\b(?! ?(/|per) ?h)", opt);
    static const QRegularExpression way("\\b(dist\\w*|range|trip|odometer|"
                                        "travel\\w*|driven|ridden|per (km|kilomet\\w+))\\b", opt);
    if (request.contains(distance) && request.contains(way) && !drawsOnDisplay(request)) {
        res.append("(get-dist) is in m, so divide it by 1000.0 for km");
    }
    // Models give no current at all when the limit does not hold
    static const QRegularExpression switched("\\b(while|when|as long as|if)\\b[^.,]*\\b(switch|button)\\b[^.]*\\b(at most|"
                                             "limit\\w*|no more than|half)\\b", opt);
    static const QRegularExpression reverse("\\b(backwards?|revers\\w*|direction)\\b", opt);
    if (request.contains(switched) && request.contains("throttle", Qt::CaseInsensitive) && !request.contains(reverse)) {
        res.append("otherwise the throttle drives without that limit, and not with 0");
    }
    // At rest a throttle or lever is often below its range, which gives a command below 0 or one to brake
    static const QRegularExpression volts("\\b([0-3]\\.\\d+) ?(?:V|volts?)? ?"
                                          "(?:to|and|-|\u2013) ?([0-3](?:\\.\\d+)?) ?(?:V|volts?)\\b", opt);
    static const QRegularExpression input("\\b(adc ?\\d?|throttle|lever|pedal|potentiometer|pot)\\b", opt);
    m = volts.match(request);
    if (m.hasMatch() && request.contains(input) && m.captured(1).toDouble() > 0.0) {
        res.append("the voltage also goes below " + m.captured(1) + " V and above " + m.captured(2) +
                   " V, so limit what comes from it to 0.0 to 1.0");
    }
    static const QRegularExpression draw("\\b(limit\\w*|under|below|at most|no more than|max\\w*|exceed\\w*|cap)\\b[^.;]*"
                                         "\\b(battery|input) (current|draw)|\\b(battery|input) (current|draw)\\b[^.;]*"
                                         "\\b(under|below|at most|no more than|max\\w*|exceed\\w*|limit\\w*|to \\d)", opt);
    static const QRegularExpression reads("\\b(prints?|warn\\w*|plots?|shows?|logs?|send|light|led|lamp|relay)\\b", opt);
    if (request.contains(draw) && !request.contains(reads) && platform != "Express") {
        res.append("(conf-set 'l-in-current-max x) once at the start limits the current from the battery to x A");
    }
    static const QRegularExpression clock("\\bminutes? and seconds?\\b", opt);
    if (request.contains(clock)) {
        res.append("the minutes are a whole number, so round x / 60 down, and the seconds are what is left, x - 60 * minutes");
    }
    static const QRegularExpression angles("\\b(roll|pitch|yaw|tilt\\w*|tips?|tipp\\w*|flip\\w*|lean\\w*)\\b[^.]*"
                                           "(\\bdeg(rees?)?\\b|\u00b0)|"
                                           "(\\bdeg(rees?)?\\b|\u00b0)[^.]*\\b(roll|pitch|yaw)\\b", opt);
    if (request.contains(angles) && platform != "Express") {
        res.append("(get-imu-rpy) is in radians, and (rad2deg x) makes degrees of that");
    }
    static const QRegularExpression orMore("\\b\\d[\\d.]* ?[a-z%/]* (or|and) (more|above|higher|over)\\b *=", opt);
    if (request.contains(orMore)) {
        res.append("the value stays the same from there on, so limit it to that");
    }
    if (LispAiPrompt::limitsAmps(request, platform)) {
        res.append("(conf-set 'l-current-max x) limits the motor current to x A, and the throttle works as before");
    }
    static const QRegularExpression opens("^(?=[\\s\\S]*\\bswitch\\b[^.,;]*?\\b(rx|tx)\\b)[\\s\\S]*"
                                          "\\b(when|while|if|is|as long as|it)\\b[^.,;]*\\bopens?\\b", opt);
    m = opens.match(request);
    if (m.hasMatch() && platform != "Express") {
        res.append("the switch connects the pin to ground while it is closed, so (gpio-read 'pin-" + m.captured(1).toLower() +
                   ") is 0 then, and 1 while it is open");
    }
    // Without a speed in the request, for which the note above has it
    static const QRegularExpression mph("\\bmph\\b|\\bmiles per hour\\b", opt);
    static const QRegularExpression miles("\\bmiles?\\b(?! per hour)", opt);
    if (request.contains(mph) && !request.contains(speed) && !drawsOnDisplay(request)) {
        res.append("(get-speed) times 2.237 is in mph");
    }
    if (request.contains(miles) && !drawsOnDisplay(request)) {
        res.append("(get-dist) divided by 1609.3 is in miles");
    }
    // Models leave out the space between the two values, or take a part of the time for all of it
    if (isFor({"latch.lisp"}, request)) {
        res.append("between the two values it stays as it was, so each of them needs its own condition");
    }
    static const QRegularExpression cells("\\b(\\d+) ?(?:cells? in series|"
                                          "s(?: battery| pack)?\\b(?=[^.]*\\bcells?\\b))", opt);
    static const QRegularExpression perCell("\\b(per|each|every|cell) (cell|voltage)\\b", opt);
    m = cells.match(request);
    if (m.hasMatch() && request.contains(perCell) && platform != "Express") {
        res.append("the voltage per cell is (get-vin) divided by " + m.captured(1) + ".0");
    }
    static const QRegularExpression average("\\b(average|mean)\\b[\\s\\S]*"
                                            "\\b(?:last|past) (\\d+) ?(?:s|secs?|seconds)\\b", opt);
    m = average.match(request);
    if (m.hasMatch()) {
        const int secs = m.captured(2).toInt();
        res.append(QString("the last %1 seconds are %2 samples with (sleep 0.1) between them").arg(secs).arg(secs * 10));
    }
    static const QRegularExpression pairs("\\b(\\d+) pole[- ]?pairs?\\b", opt);
    m = pairs.match(request);
    if (m.hasMatch() && !LispAiPrompt::setsRpm(request, platform) && !drawsOnDisplay(request)) {
        res.append("(get-rpm) is the ERPM, and divided by " + m.captured(1) + ".0 it is the RPM of the motor");
    }
    // Models multiply by it
    static const QRegularExpression ratio("\\b(\\d+(?:\\.\\d+)?) ?: ?1\\b");
    m = ratio.match(request);
    if (m.hasMatch()) {
        res.append("with gears of " + m.captured(0) + " what the motor drives turns slower than the motor, so its RPM "
                   "is the RPM of the motor divided by " + m.captured(1));
    }
    static const QRegularExpression bytes("\\b(two|four|2|4) bytes\\b|\\b(16|32)[- ]?bits?\\b", opt);
    if (code.contains("bufget-") || code.contains("bufset-") || request.contains(bytes)) {
        res.append("bufget- and bufset- end with the type: u8 and i8 are one byte, u16 and i16 two, u32, i32 and f32 "
                   "four. i is signed. Big endian is the default, and 'little-endian at the end changes that, as in "
                   "(bufget-i16 data 0 'little-endian)");
    }
    // The list of the pins in the documentation is longer than what is shown of it
    static const QRegularExpression ppmPin("\\bppm[- ]pin\\b", opt);
    if (platform != "Express" && ppmPin.match(request).hasMatch()) {
        res.append("the PPM pin is 'pin-ppm for the gpio functions");
    }
    res += commandNotes(request, platform);
    res.removeAll(QString());
    return res.isEmpty() ? QString() : "Note: " + res.join("; ") + ".";
}

// The times in a request in seconds, as small models get them wrong
QString timingOf(const QString &request)
{
    static const QHash<QString, double> words = {{"once", 1.0}, {"twice", 2.0}, {"two", 2.0}, {"three", 3.0},
        {"four", 4.0}, {"five", 5.0}, {"ten", 10.0}, {"half", 0.5}, {"one", 1.0}};
    static const QString number = "(\\d+(?:\\.\\d+)?|once|twice|one|two|three|four|five|ten|half)";
    static const auto opt = QRegularExpression::CaseInsensitiveOption;
    static const QRegularExpression perSecond("\\b" + number + "(?:\\s+times)?\\s+(?:per|a|every|each)\\s+second\\b", opt);
    static const QRegularExpression hz("\\b(\\d+(?:\\.\\d+)?)\\s*hz\\b", opt);
    static const QString unit = "(ms|milliseconds?|s|seconds?|minutes?)";
    static const QRegularExpression every("\\b(?:every|each)\\s+(?:" + number + "\\s*)?" + unit + "\\b", opt);
    static const QRegularExpression cycle("\\b" + number + "\\s*" + unit + "\\s+(?:for|per)\\s+(?:(?:each|every|one|a)\\s+)?"
                                          "(?:cycle|period|breath|pulse|round)\\b", opt);
    static const QRegularExpression blink("\\b(blink|flash|toggl|on and off\\b)", opt);
    static const QRegularExpression toggle("\\btoggl", opt);
    static const QRegularExpression fade("\\b(fad(e|es|ing)|dim|breath|puls(e|es|ing) (the|an?) (led|light|lamp)|sweep|up and down)", opt);
    static const QRegularExpression filter("\\b(low|high|band)[- ]?pass\\b|\\bcut-?off", opt);
    // The frequency of a sound or of a signal is not how often a loop runs either
    static const QRegularExpression tone("\\b(beep\\w*|tones?|sounds?|buzz\\w*|notes?|pwm|switching|frequency of)\\b"
                                         "[^.;]*$", opt);

    auto value = [](const QString &s) {
        return s.isEmpty() ? 1.0 : words.value(s.toLower(), s.toDouble());
    };
    QStringList res;
    static const QRegularExpression limit("\\b(at most|(no|not) more (often )?than|max(imum)?)\\s+(\\w+\\s+)?$", opt);
    auto secs = [](double v) {
        QString t = QString::number(v, 'g', 4);
        if (t.contains('e')) {
            t = QString::number(v, 'f', 7);
            while (t.endsWith('0')) {
                t.chop(1);
            }
        }
        return t.contains('.') ? t : t + ".0";
    };
    auto add = [&](const QRegularExpressionMatch &match, double period) {
        QString what = match.captured(0);
        QString t = secs(period);
        // A limit on how often something happens says nothing about how often the loop runs
        if (limit.match(request.left(match.capturedStart())).hasMatch()) {
            res.append("\"" + what + "\" is a limit, so at least " + t + " seconds from one to the next, while the "
                       "loop checks more often");
            return;
        }
        // To toggle every second is on for one and off for one, but at 1 Hz it is on and off again in one
        if (request.contains(toggle) && every.match(what).capturedStart() == 0) {
            res.append("\"" + what + "\" is from one change to the next, so on for " + t + " and off for " + t + " seconds");
            return;
        }
        QString half = secs(period / 2.0);
        res.append("\"" + what + "\" is a period of " + t + " seconds" +
                   (blink.match(request).hasMatch() ? ", so on for " + half + " and off for " + half + " seconds" :
                    fade.match(request).hasMatch() ? ", so up for " + half + " and down for " + half + " seconds" :
                                                     ", which is (sleep " + t + ")"));
    };

    QString rest = request;
    for (const auto &rx: {every, cycle}) {
        auto m = rx.match(rest);
        // Every second is the same as once per second, which is found below when there is a number of times
        while (m.hasMatch()) {
            if (!perSecond.match(request).hasMatch() || !m.captured(1).isEmpty()) {
                QString u = m.captured(2).toLower();
                double f = u.startsWith("ms") || u.startsWith("milli") ? 0.001 : (u.startsWith("min") ? 60.0 : 1.0);
                add(m, value(m.captured(1)) * f);
            }
            m = rx.match(rest, m.capturedEnd());
        }
    }
    auto m = perSecond.match(rest);
    while (m.hasMatch()) {
        if (value(m.captured(1)) > 0.0) {
            add(m, 1.0 / value(m.captured(1)));
        }
        m = perSecond.match(rest, m.capturedEnd());
    }
    m = hz.match(rest);
    // The frequency of a filter is not how often it runs
    while (m.hasMatch() && !filter.match(request).hasMatch()) {
        const double f = m.captured(1).toDouble();
        if (f > 0.0 && f <= 1000.0 && !tone.match(request.left(m.capturedStart())).hasMatch()) {
            add(m, 1.0 / f);
        }
        m = hz.match(rest, m.capturedEnd());
    }

    // What fades or ramps for a time needs a clock. Models take the ticks of systime, whose length depends on the device,
    // for seconds or microseconds, or ask for the time that the loop started in the loop. Not for other requests, such as
    // those to blink, and not when the time starts with something that happens.
    const bool overTime = isFor({"fade.lisp", "ramp.lisp"}, request) &&
            !isFor({"time_after.lisp", "ramp_held.lisp", "ramp_up_down.lisp"}, request);
    static const QRegularExpression lasts("(?<!every )(?<!each )\\b" + number + "\\s*(?:s|secs?|seconds?|minutes?)\\b", opt);
    if (overTime && lasts.match(request).hasMatch()) {
        res.append("for what goes on for a time set start to (systime) once before the loop, and (secs-since start) in "
                   "the loop is then the time in seconds, while (systime) itself is not in seconds" +
                   QString(isFor({"fade.lisp"}, request) ?
                               ". What repeats uses the remainder of the time, (mod time period)" : ""));
    }
    return res.isEmpty() ? QString() : "Timing: " + res.join("; ") + ".";
}

// Outputs 1 to 4 of the 39-pin connector
const QStringList connectorOutputs = {"18", "19", "31", "32"};

// The examples for the servo pin, a pin of the processor and the motor current with that output. file is what can
// import the library already.
QString forOutput(QString examples, const QString &pin, const QString &file)
{
    static const QRegularExpression pwmRx("\\(pwm-start 500[^\\n]*\\n");
    static const QRegularExpression currentRx("; From 2 A to 10 A[^\\n]*(\\n\\s*)\\(set-current \\(ramp [^()]*(\\([^()]*\\))[^\\n]*");
    const QString imports = LispIndex::instance().libraryImports(file + " (io-init)");
    const QString setup = imports.isEmpty() ? QString() : imports + "\n(io-init 2)\n\n";
    return examples.remove(pwmRx)
            .replace("(gpio-configure 'pin-rx 'pin-mode-out)\n\n", setup)
            .replace("(def start (systime))", setup + "(def start (systime))")
            .replace("(pwm-set-duty duty)", "(io-pwm " + pin + " 500 duty)")
            .replace("(gpio-write 'pin-rx", "(io-write " + pin)
            .replace(currentRx, "; From 0 % to 100 % in 3 seconds\\1(io-pwm " + pin + " 500 (ramp \\2 0.0 1.0 3.0))");
}

// Small models take the pin of the documentation or one of the processor, so this has the one of the request
QString outputsOf(const QStringList &pins)
{
    QStringList res;
    for (const auto &p: pins) {
        res.append(QString("output %1 is pin %2 of the connector, which (io-write %2 1) turns on, (io-write %2 0) turns "
                           "off and (io-pwm %2 500 duty) dims with a duty from 0.0 to 1.0")
                   .arg(connectorOutputs.indexOf(p) + 1).arg(p));
    }
    return res.isEmpty() ? QString() : "Outputs: " + res.join("; ") + ".";
}

// Without a device the code is for an ESC, unless the request is about what only Express has
QString docPlatform(const QString &platform, const QString &request, const QString &code)
{
    static const QRegularExpression rx("\\b(express|esp32|esp-?now|wi-?fi|ble|bluetooth|display|nvs|rgb\\w*)\\b",
                                       QRegularExpression::CaseInsensitiveOption);
    if (!platform.isEmpty()) {
        return platform;
    }
    return rx.match(request + " " + code).hasMatch() ? QString() : QString("ESC");
}

QString codeBlock(QString code)
{
    if (code.size() > 8000) {
        code = code.left(8000) + "\n; ... (the rest is left out)";
    }
    return "```lisp\n" + code + "\n```\n\n";
}

// The most of the file that goes in a prompt
int fileChars()
{
    return qEnvironmentVariableIsSet("LISPAI_FILE_CHARS") ? qEnvironmentVariableIntValue("LISPAI_FILE_CHARS") : 4000;
}

QString fileMessage(const LispAiEdit &edit, const QString &view)
{
    if (!edit.hasSelection()) {
        return "The file in the editor:\n" + codeBlock(view);
    }
    return (view == "<selected code>" ? QString() : "The file in the editor, with <selected code> in place of the "
                                                   "selected code:\n" + codeBlock(view)) +
            "The selected code in the editor:\n" + codeBlock(edit.selection());
}

// The definitions in imported files of what the code uses, with the comments above them, as F1 shows in the editor, and
// of what those use. Short functions are whole, as the model does not see those files otherwise.
QString importedDefinitions(QStringList names, const QString &context, int maxChars)
{
    const int begin = context.indexOf(LispCheck::fileMark());
    if (begin < 0) {
        return QString();
    }

    const QString code = context.mid(begin);
    const auto forms = formsOf(code);
    QHash<QString, int> defs;
    for (int i = forms.size() - 1; i >= 0; i--) {
        defs.insert(definedName(forms.at(i)), i);
    }
    defs.remove(QString());

    QString res;
    QStringList others;
    QSet<QString> have;
    const int direct = names.size();
    for (int i = 0; i < names.size(); i++) {
        const QString name = names.at(i);
        if (have.contains(name) || !defs.contains(name)) {
            continue;
        }
        have.insert(name);

        const Node &f = forms.at(defs.value(name));
        int start = lineStart(code, f.start);
        QString text = code.mid(start, f.end - start);
        if (text.size() > 600) {
            text = text.section('\n', 0, 2) + "\n    ; ... (the rest is left out)";
        }
        const QString uses = text;
        while (start > 0) {
            int prev = lineStart(code, start - 1);
            QString line = code.mid(prev, start - prev - 1);
            if (!line.trimmed().startsWith(';') || line.startsWith(LispCheck::fileMark())) {
                break;
            }
            text.prepend(line + "\n");
            start = prev;
        }

        const int mark = code.lastIndexOf(LispCheck::fileMark(), f.start) + LispCheck::fileMark().size();
        const QString file = code.mid(mark, code.indexOf('\n', mark) - mark);
        text = "; In " + file + "\n" + text + "\n\n";
        if (res.size() + text.size() <= maxChars) {
            res += text;
            if (i < direct) {
                names += LispIndex::symbols(uses);
            }
        } else if (others.size() < 30) {
            others.append(name + " (" + file + ")");
        }
    }

    if (!res.isEmpty()) {
        res = "Definitions from the files that are imported:\n```lisp\n" + res.trimmed() + "\n```\n\n";
    }
    if (!others.isEmpty()) {
        res += (res.isEmpty() ? "Defined in the files that are imported: " : "Also defined in them: ") +
                others.join(", ") + ".\n\n";
    }
    return res;
}

// What the check says about the code to explain, as the model cannot know from the reference which functions exist
QString checkResult(const LispAiEdit &edit, const QString &context, const QString &platform, const QString &firmware)
{
    QString found;
    QStringList outside;
    for (const auto &i: edit.problems(context, platform, firmware, &outside)) {
        found += "- " + i.text + "\n";
    }
    QString res = "Result of the check by VESC Tool, which the user sees below your answer: ";
    if (found.isEmpty()) {
        res += "no problems. All functions exist, the brackets match and every endless loop sleeps.";
    } else {
        res += "\n" + found.trimmed();
    }
    if (!outside.isEmpty()) {
        const int num = outside.size();
        res += "\nNot in this file, so probably defined in another file of the project, which is normal and not a problem: " +
                outside.mid(0, 12).join(", ") + (num > 12 ? QString(" and %1 more").arg(num - 12) : QString()) + ".";
    }
    return res + "\n\n";
}

// For what the user only tells about the code, which can be right for that already
QString tellInstruction(const LispAiEdit &edit)
{
    return QString("\n\nThis is information and not a request for new code. If the code has another pin, number, ID or level "
                   "for something than the user says, it is wrong there: change only that and give the complete new version "
                   "of %1. If the code fits already, say so in one short sentence and give no code.")
            .arg(edit.isEmpty() ? "the code" : edit.hasSelection() ? "the selected code, which it replaces" :
                                  "each function, global or loop that changes, which replaces the old one");
}

QString editInstruction(const LispAiEdit &edit)
{
    bool loop = edit.isInLoop();
    if (edit.hasSelection()) {
        return QString("\n\nGive the complete new version of the selected code, with this change in it. It replaces the "
                       "selected code, so leave out the rest of the file.") +
                (loop ? " The selected code is inside a loop that runs all the time, so it needs no loop." : "");
    }
    // New code next to the old would leave that as it is
    if (!edit.without.isEmpty()) {
        return QString("\n\nThis changes what the file does already. Give the complete new version of the function, "
                       "global or loop that has `%1`, without it and with all the rest that it does, which replaces the "
                       "old one. What has to run once goes before the loop.").arg(edit.without.join("` and `"));
    }
    return QString("\n\nGive only the new code for the place marked with <new code goes here>.") +
            (loop ? " That place is inside a loop that runs all the time, so write what one iteration of it does, "
                    "without a loop. New globals can come first, with def." :
                    " Code that runs all the time needs its own (loopwhile-thd 150 t { ... (sleep x) }), as the file has "
                    "its own loops.") +
            " To change something that is in the file already, give the complete new version of that function, global or "
            "loop instead, which replaces the old one.";
}

} // namespace

// The outputs of the 39-pin connector that the request is about, as the numbers of their pins. have is all that can
// name a controller with that connector. In a script on the Express of those the outputs have other numbers.
QStringList LispAiPrompt::outputs(const QString &request, const QString &have, const QString &platform)
{
    static const auto opt = QRegularExpression::CaseInsensitiveOption;
    static const QRegularExpression connector("(?<![a-z0-9])(pronto|maximp?|39[- ]?p(in)?)(?![a-z0-9])", opt);
    static const QRegularExpression rx("\\b(pin|output)s? ?#?(\\d+)(?:(?:,| and| &) ?(\\d+))?\\b", opt);
    QStringList res;
    auto it = rx.globalMatch(platform == "Express" || !connector.match(have).hasMatch() ? QString() : request);
    while (it.hasNext()) {
        const auto m = it.next();
        for (const QString &num: {m.captured(2), m.captured(3)}) {
            const bool output = m.captured(1).toLower() == "output" && num.toInt() >= 1 && num.toInt() <= 4;
            const QString pin = output ? connectorOutputs.at(num.toInt() - 1) : num;
            if (connectorOutputs.contains(pin) && !res.contains(pin)) {
                res.append(pin);
            }
        }
    }
    return res;
}

// If a request asks for no more than an explanation of the code, as "Explain this code." or "What does it do?". Such a
// request has no word that tells what it is about. One that names a part, as "What does this function do?", is a
// question about that part.
static bool asksOnlyToExplain(const QString &request)
{
    static const QSet<QString> plain = {"please", "can", "could", "you", "explain", "describe", "summarize", "summarise",
                                        "what", "how", "does", "do", "is", "this", "that", "the", "my", "it", "code",
                                        "script", "file", "program", "work", "works", "doing", "for", "me", "to",
                                        "here", "lisp", "lispbm"};
    static const QRegularExpression wordRx("[\\w'\\-]+");
    auto words = wordRx.globalMatch(request);
    while (words.hasNext()) {
        if (!plain.contains(words.next().captured(0).toLower())) {
            return false;
        }
    }
    return true;
}

// Without the "can" that is no bus, as in "Can you make" and "it can be", which finds examples and functions for CAN
static QString withoutVerbCan(const QString &request)
{
    static const QRegularExpression canRx("\\bcan(?='?t\\b| (you|u|we|i|it|he|she|they|be|only|also|not|someone|somebody|rise|"
                                          "fall|change|go|do|tell|turn|happen|still)\\b)|(?<![^.!?\\s] )\\bcan(?= the\\b)",
                                          QRegularExpression::CaseInsensitiveOption);
    return QString(request).remove(canRx);
}

QString LispAiPrompt::userMessage(const LispAiTask &task, const QString &asked, const QString &code,
                                  const LispAiEdit &edit, const QString &target, const QString &platform,
                                  const QString &firmware, int budgetChars, QStringList *usedDocs,
                                  const QString &context, const QString &facts, bool *inC)
{
    auto &index = LispIndex::instance();
    const QString request = withoutVerbCan(asked);
    QString file = edit.isAbout(request) ? edit.view(fileChars(), request) : QString();
    // The file takes a part of the room for the reference, so that the prompt does not grow with all of it
    Reference ref(budgetChars - (edit.isInside() ? qMin(int(file.size()), budgetChars / 3) : 0), usedDocs,
                  docPlatform(platform, request, code + edit.file), firmware,
                  target + " " + request + " " + code + edit.file);

    for (const auto &s: task.sections) {
        for (const auto &h: index.search(s, {LispIndex::Section}, 1)) {
            ref.add(h.chunk, 1500);
        }
    }
    for (const auto &s: task.symbols) {
        ref.add(index.function(s), 700);
    }

    const QString have = QStringList({target, request, code, edit.file}).join(' ');
    const QStringList pins = task.writesCode ? outputs(request, have, platform) : QStringList();
    if (!pins.isEmpty()) {
        ref.addTopics({"#io-init", "#io-write", "#io-pwm"});
        ref.lispOnly = true;
    }
    ref.addHardware(request, code + edit.file);
    ref.addLibraries(request);
    ref.addTopics(topicFunctions(request, platform));
    // An answer in C would have to write the examples of a controller or a library again in C, and the lists that
    // their functions take have no form there
    if (inC && ref.lispOnly) {
        *inC = false;
    }
    const bool asC = inC && *inC;
    const bool inFile = !file.isEmpty() && task.writesCode;
    const bool editing = inFile && edit.isInside();

    // The functions that the code uses, shortly. The model knows the basic ones from the system prompt. An explanation
    // needs all that there is room for, and the result of the check says that the others exist too.
    static const QSet<QString> basic = {"def", "define", "defun", "setq", "var", "let", "if", "cond", "progn", "t", "nil",
                                        "loopwhile", "loopwhile-thd", "sleep", "print", "and", "or", "not", "+", "-",
                                        "*", "/", "<", ">", "<=", ">=", "="};
    int fromCode = 0;
    for (const auto &s: LispIndex::symbols(code + " " + edit.selection() + " " + edit.enclosing())) {
        auto f = (editing || !task.writesCode) && basic.contains(s) ? nullptr : index.function(s);
        if (f && (fromCode < 15 || !task.writesCode)) {
            ref.add(f, task.writesCode ? 350 : 250);
            fromCode++;
        }
    }

    // Selected code is the example for its new version
    QString examples = task.writesCode && !edit.hasSelection() ?
                recipesFor(request, task.id, editing ? 1 : 2, platform, asC, usedDocs) : QString();
    if (!pins.isEmpty()) {
        examples = forOutput(examples, pins.first(), code + edit.file);
    }
    if (!task.writesCode) {
        // Only for what the request asks about, as examples from other files end up in the explanation
        if (!request.trimmed().isEmpty()) {
            ref.search(request, 2, 0, false);
        }
    } else if (examples.isEmpty() && !editing) {
        // What the search finds is only partly useful, so there is less of it when there is something better
        ref.search(request, 8, 2);
    } else {
        // What the selected code uses and what the topics have is nearly always enough
        ref.search(request, edit.hasSelection() ? 1 : (editing ? 2 : 3), 0, false);
    }

    QString msg;
    if (!ref.text.isEmpty()) {
        msg += "Reference from the VESC Tool documentation:\n\n" + ref.text.trimmed() + "\n\n";
    }
    if (!examples.isEmpty()) {
        msg += (editing ? "An example of the way to do things, from another file. Use only the parts that the request needs:"
                          "\n\n" :
                          "Examples that work. Follow their way of doing things, with the values, pins, IDs and signals "
                          "of the request:\n\n") + examples;
    }

    msg += "Target: " + (target.isEmpty() ? QString("not connected, so write code for a VESC motor controller "
                                                    "unless the request says otherwise") : target) + ".\n\n";

    if (!file.isEmpty()) {
        msg += fileMessage(edit, file);
    }
    if (!code.trimmed().isEmpty()) {
        msg += "The file in the editor:\n" + codeBlock(code);
    }

    msg += importedDefinitions(LispIndex::symbols(request + " " + code + " " + edit.selection() + " " +
                                                    edit.enclosing()), context, budgetChars / 3);
    if (!task.writesCode) {
        msg += checkResult(edit.hasSelection() ? edit : LispAiEdit(code, 0, 0), context, platform, firmware);
    }
    msg += facts;

    if (!task.writesCode && !asksOnlyToExplain(request)) {
        // How to explain a whole file does not apply to a question, and makes the answer long
        msg += "Task: Answer the request about the code in a few sentences. Take numbers and units from the code, and "
               "leave out what the request does not ask about.\n\n";
    } else if (!task.instruction.isEmpty()) {
        msg += "Task: " + (asC ? proseInC(QString(task.instruction).remove(" made with def")) : task.instruction) +
                "\n\n";
    }

    if (!request.trimmed().isEmpty()) {
        msg += "Request: " + asked.trimmed();
        QString timing = task.writesCode ? timingOf(request) : QString();
        if (!timing.isEmpty()) {
            msg += "\n" + (asC ? proseInC(timing).replace("mod(", "fmodf(") : timing);
        }
        QString units = task.writesCode ? unitsOf(request, edit.selection(), platform) : QString();
        if (!units.isEmpty()) {
            static const QRegularExpression absRx("\\(abs (get_\\w+\\(\\))\\)");
            msg += "\n" + (asC ? proseInC(units).replace(absRx, "fabsf(\\1)") : units);
        }
        if (!pins.isEmpty()) {
            // Else the output gets the duty cycle of the motor
            msg += "\n" + (comparesDuty(request) ? outputsOf(pins).replace("duty) dims with a duty", "x) dims with x") :
                                                   outputsOf(pins));
        }
    }

    // Only when the request is to drive the motor, as small models otherwise add it to code that only reads
    // values. The recipes of the throttle and hill hold tasks have it already. And only for input that arrives and
    // can stop to do so, as models make up a time for a voltage on a pin too, which is there all the time. A CAN ID is
    // also that of the controller to drive, for which models make up an input.
    static const QRegularExpression drivesRe("\\b(throttle|brak\\w*|driv\\w*|spin|set-(current|duty|rpm|brake|handbrake)"
                                             "\\S*|(use|take|as) .*\\b(current|duty|speed|rpm))\\b",
                                             QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression arrivesRe("\\b(can(?![- ]?id\\b)|uart|serial|frames?|messages?|receiv\\w*|"
                                              "arriv\\w*|remote|ble|bluetooth|esp-?now|wifi|app|qml|phone|ppm)\\b",
                                              QRegularExpression::CaseInsensitiveOption);
    if (task.id == "ask" && !editing && !onlySends(request) && drivesRe.match(request).hasMatch() &&
            arrivesRe.match(request).hasMatch() && !drawsOnDisplay(request)) {
        // The last value of the PPM input stays when its signal is gone, and only its age tells. Models make up a clock
        // for that when they do not get the code.
        static const QRegularExpression ppmRx("\\bppm\\b", QRegularExpression::CaseInsensitiveOption);
        if (request.contains(ppmRx)) {
            msg += "\n\nGive the motor a command in each round, also when ppm is 0.0, as it otherwise goes on with the "
                   "last one. Read the PPM input with this, as its last value stays when the signal is gone: " +
                    QString(asC ? "float ppm = get_ppm_age() < 0.5 ? get_ppm() : 0.0;" :
                                  "(var ppm (if (< (get-ppm-age) 0.5) (get-ppm) 0.0))");
        } else {
            msg += "\n\nThe code drives the motor, so command zero current when the input is gone or older than "
                   "0.5 seconds.";
        }
    }

    if (inFile) {
        msg += editInstruction(edit);
    }

    return msg.trimmed();
}

QString LispAiPrompt::namedPlatform(const QString &request)
{
    static const auto opt = QRegularExpression::CaseInsensitiveOption;
    static const QString place = "\\b(?:in|on|for|using) (?:the |my |an? |this )*(?:vesc )?";
    // Not the verb, as in "express the speed in percent"
    static const QRegularExpression express("\\b(express\\b(?! (the|it|this|that|as|in)\\b)|esp-?32)", opt);
    static const QRegularExpression onExpress(place + "(express\\b|esp-?32)", opt);
    static const QRegularExpression onMotor(place + "(esc|motor controller)\\b", opt);
    // Then the Express can be what the code talks to
    static const QRegularExpression can("\\b(can|can-?bus|frames?|status|sends?|receives?)\\b", opt);
    // What only the Express has. Not bluetooth, as that can be a module on the UART.
    static const QRegularExpression wireless("\\b(wi-?fi|ble|esp-?now)\\b", opt);
    const bool here = onExpress.match(request).hasMatch();
    if (onMotor.match(request).hasMatch()) {
        return here ? QString() : "ESC";
    }
    return here || (express.match(request).hasMatch() && !can.match(request).hasMatch()) || drawsOnDisplay(request) ||
            !dash(request).isEmpty() ||
            wireless.match(request).hasMatch() ? "Express" : QString();
}

QString LispAiPrompt::toldPlatform(const QString &request)
{
    static const QRegularExpression rx("\\b(?:code|script|program|version|same|it|this|that|runs?)\\b[^.,;]{0,20} (?:on|for) "
                                       "(?:the |my |an? |this )*(?:vesc )?(?:(express|esp(?:-?32)?)|esc|motor controller|"
                                       "stm(?:-?32)?)\\b", QRegularExpression::CaseInsensitiveOption);
    // "I installed it on the Express" is about a package
    static const QRegularExpression other("\\b(install|flash|load|updat)\\w*", QRegularExpression::CaseInsensitiveOption);
    const auto m = rx.match(request);
    if (!m.hasMatch() || other.match(request.left(m.capturedEnd())).hasMatch()) {
        return QString();
    }
    return m.captured(1).isEmpty() ? "ESC" : "Express";
}

bool LispAiPrompt::onlyTells(const QString &request)
{
    static const auto opt = QRegularExpression::CaseInsensitiveOption;
    // A request starts with a verb, and what is told with what it is about. That something is wrong asks for a fix.
    static const QRegularExpression subject("^\\W*(?:(?:thanks|thank you|great|good|nice|perfect|ok(?:ay)?|sorry|yes|no|"
                                            "well|by the way|btw|note(?: that)?|and|but|oh|assume(?: that)?)\\b\\W*)*"
                                            "(?:$|(?:the|this|that|these|those|it|its|my|our|i|we|there|here|both|pin|"
                                            "output|input|adc ?\\d)\\b.*(?:\\b(?:is|are|was|were|am|has|have|had|can|will|"
                                            "runs?|goes|gets?|works?|gives?|uses?|listens?|switch(?:es)?|connects?|sends?|"
                                            "reaches|reads?|comes|sits|(?:install|chang|connect|mov|swapp|add|us)ed|"
                                            "bought)\\b|'(?:s|m|re|ve)\\b))", opt | QRegularExpression::DotMatchesEverythingOption);
    static const QRegularExpression asks("\\?|n't\\b|\\b(?:should|must|shall|needs?|(?:has|have|had) to|wants?|would|could|"
                                         "please|instead|rather|like to|let|not|never|no longer|any ?more|still|always|too|"
                                         "all the time|nothing (?:happens|is|gets|comes)|stops? (?:with|after|working)|"
                                         "errors?|wrong|fail\\w*|crash\\w*|broken|hangs?|stuck|problems?|mistakes?|bugs?)\\b|"
                                         "(?:[,.;:!\\n]|\\b(?:so|and|then)\\b)\\W*(?:(?:so|and|then|now|just|also)\\W+)*"
                                         "(?:make|use|change|add|remove|set|turn|show|print|send|fix|do|put|keep|give|write|"
                                         "read|start|stop|replace|move|try|invert|adapt|adjust|update|correct)\\b", opt);
    return subject.match(request).hasMatch() && !asks.match(request).hasMatch();
}

// An amount in A that is not only compared with, as the numbers of "0-3.3 V to 0-35 A"
static bool hasAmps(const QString &request)
{
    static const QRegularExpression ampsRx("((?<!above |over |below |under |than |least |most |exceeds |[\\d.]|[^\\d]-)-?"
                                           "\\d+(\\.\\d+)? ?|\\bin )(A|[Aa]mps?)\\b");
    return ampsRx.match(request).hasMatch();
}

bool LispAiPrompt::namesAmps(const QString &request)
{
    // Not the percent of something else, such as the battery
    static const QRegularExpression relativeRx("\\brelative\\b|(%|\\bpercent)\\s*(of )?"
                                               "(the )?((max\\w*|full|motor|phase|battery) )*"
                                               "(current|throttle|power|brak\\w*|boost)\\b|"
                                               "\\b(current|throttle|power)\\b"
                                               "(?:(?!\\b(when|while|if|below|above|under|over)\\b)[^.,;])*?"
                                               "(%|\\bpercent\\b)(?! (of )?(the )?(battery|charge))",
                                               QRegularExpression::CaseInsensitiveOption);
    return hasAmps(request) && !request.contains(relativeRx);
}

// A limit for the current of the motor and no command for it. The throttle is that of an app, which the request does not say.
bool LispAiPrompt::limitsAmps(const QString &request, const QString &platform)
{
    static const auto opt = QRegularExpression::CaseInsensitiveOption;
    static const QRegularExpression limitRx("\\b(limit\\w*|allow\\w*|cap|reduc\\w*|lower\\w*|max\\w*|no more than|at most)\\b"
                                            "[^.;]*\\bmotor current\\b", opt);
    static const QRegularExpression drivesRx("\\b(throttle|gas|adc ?\\d?|ppm|pedal|lever|remote|"
                                             "driv\\w*|run\\w*|spin\\w*|brak\\w*|"
                                             "prints?|plots?|logs?|shows?|send|input)\\b", opt);
    return platform != "Express" && namesAmps(request) && request.contains(limitRx) && !request.contains(drivesRx) &&
            otherMotor(request, platform).isEmpty();
}

// Not for a current that is compared, a limit or only read, and not for a ramp, as the example for that has set-current
bool LispAiPrompt::drivesAmps(const QString &request, const QString &platform)
{
    static const QRegularExpression drivesRx("^(?![\\s\\S]*\\b(limit|ramp))("
                                             "[\\s\\S]*\\b(driv(e|es|ing)|spin|run the motor)\\b|"
                                             "(?![\\s\\S]*\\b(prints?|plots?|shows?|logs?|reads?|send|graph)\\b)[\\s\\S]*"
                                             "(\\b(motor current|(give|through|to) the motor)\\b|"
                                             "\\bwith (up to |at most )?\\d+(\\.\\d+)? ?a(mps?)?\\b))",
                                             QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression throttleRx("\\b(throttle|pedal|lever|ppm)\\b", QRegularExpression::CaseInsensitiveOption);
    return platform != "Express" && !drawsOnDisplay(request) && hasAmps(request) &&
            (drivesRx.match(request).hasMatch() || (namesAmps(request) && request.contains(throttleRx)));
}

bool LispAiPrompt::setsRpm(const QString &request, const QString &platform)
{
    static const auto opt = QRegularExpression::CaseInsensitiveOption;
    // Not a speed that is compared or read, as in "while the motor runs at 3000 ERPM"
    static const QString clause = "((?!\\b(when|if|while|until)\\b)[^.,])*";
    static const QString speed = "(?<!above |over |below |under |than |least |most |exceeds |reaches |[-\\d.])"
                                 "-?\\d+ ?e?rpm\\b";
    static const QRegularExpression runsRx("\\b(run|spin|drive|go|(keep|hold|turn) the motor)\\b" + clause + speed,
                                           opt);
    static const QRegularExpression speedRx(speed + "|\\bin e?rpm\\b", opt);
    static const QRegularExpression readsRx("\\b(prints?|plots?|shows?|logs?|send|graph|leds?|lights?|lamp|relay|"
                                            "output|pin \\d+|pedals?|wheel|limit|servo|"
                                            "(when|if|while|until) (the )?(motor|speed|erpm)\\b[^.,]*rpm)\\b", opt);
    return platform != "Express" && !drawsOnDisplay(request) &&
            (runsRx.match(request).hasMatch() ||
             (speedRx.match(request).hasMatch() && !readsRx.match(request).hasMatch()));
}

QVector<QPair<QString, double>> LispAiPrompt::rates(const QString &request)
{
    static const QRegularExpression rx("(\\d+(?:\\.\\d+)?) ?(%|percent|[a-z]+)? ?(?:per |\\ba |/ ?)(?:second|sec|s)\\b",
                                       QRegularExpression::CaseInsensitiveOption);
    QVector<QPair<QString, double>> res;
    for (auto it = rx.globalMatch(request); isFor({"ramp_rate.lisp"}, request) && it.hasNext();) {
        const auto m = it.next();
        const QString unit = m.captured(2).toLower();
        res.append({m.captured(0), m.captured(1).toDouble() / (unit == "%" || unit == "percent" ? 100.0 : 1.0)});
    }
    return res;
}

bool LispAiPrompt::timesEvent(const QString &request)
{
    return isFor({"time_after.lisp"}, request);
}

QString LispAiPrompt::otherMotor(const QString &request, const QString &platform)
{
    static const auto opt = QRegularExpression::CaseInsensitiveOption;
    static const QString drives = "\\b(?:runs?|spins?|drives?|brakes?|turns?|gives?|releases?|stops?|keeps?|holds?)\\b";
    // Not in a condition, as in "when the motor on CAN ID 9 is hot", and not the ID of a frame
    static const QString clause = "(?:(?!\\b(?:when|if|while|until|as long as|than|unless|frames?|messages?|from|"
                                  "bytes?)\\b)[^.\\n])*?";
    static const QString id = "\\b(?:can[- ]?id|id(?= \\d+ on (?:the )?can\\b)) (\\d+)\\b";
    static const QRegularExpression rx(drives + clause + id + "|" +
                                       id + "[\\s\\S]*" + drives + " (?:its|that|the other|the second) motor\\b", opt);
    const auto m = rx.match(request);
    return platform == "Express" || drawsOnDisplay(request) ? QString() : m.captured(1) + m.captured(2);
}

QString LispAiPrompt::toldNumbers(const QString &request, const QString &code)
{
    // Not a part of a name, as in "VL IO 39P", "ADC2" and "output 2", which code has as other numbers
    static const QRegularExpression rx("(?<![\\w.])(?<!adc )(?<!output )(?:0x([0-9a-f]+)|(\\d+(?:\\.\\d+)?))"
                                       "(?=[VA%]?(?!\\w|\\.\\d))", QRegularExpression::CaseInsensitiveOption);
    auto numbers = [](const QString &text) {
        QList<QPair<double, QString>> res;
        auto it = rx.globalMatch(text);
        while (it.hasNext()) {
            const auto m = it.next();
            res.append({m.captured(1).isEmpty() ? m.captured(2).toDouble() : m.captured(1).toULongLong(nullptr, 16),
                        m.captured()});
        }
        return res;
    };
    const auto has = numbers(code);
    QStringList res;
    for (const auto &n: numbers(request)) {
        if (std::none_of(has.begin(), has.end(), [&](const QPair<double, QString> &h) { return h.first == n.first; })) {
            res.append(n.second);
        }
    }
    return res.isEmpty() ? QString() : "Not in the code so far: " + res.join(", ") + ".\n\n";
}

QString LispAiPrompt::dash(const QString &text)
{
    static const QRegularExpression rx("\\b(?:(vdisp ?900|dash ?35 ?b)|(dash ?35 ?s)|(dash ?16))\\b",
                                       QRegularExpression::CaseInsensitiveOption);
    const auto m = rx.match(text);
    return !m.captured(1).isEmpty() ? "35b" : !m.captured(2).isEmpty() ? "35s" : m.hasMatch() ? "16" : QString();
}

QString LispAiPrompt::dashTarget(const QString &target, const QString &dash, bool withButtons)
{
    const bool small = dash == "16";
    QString res = (dash == LispAiPrompt::dash(target) ? target : "VESC Express, hardware Dash" + dash.toUpper()) +
            ". It is a display with " + (small ? "172 x 320 pixels, which start at x 34 for disp-render" : "480 x 320 pixels") +
            ". What it shows is drawn in images";
    if (dash != "35s") {
        res += ". It has 64 kB of memory, so an image as large as the display has at most the four colors of 'indexed4";
    }
    if (withButtons) {
        res += ". VESC Tool adds the code that starts it, so leave that and the backlight out. (button-read) gives the "
               "button that is pressed, " + QString(small ? "0 for the left and 1 for the right one" :
                                                            "0, 1, 2 or 3 from the left") + ", or -1, without any setup";
    }
    return res;
}

QString LispAiPrompt::forDash(QString message, const QString &dash)
{
    if (dash.isEmpty()) {
        return message;
    }
    const bool small = dash == "16";
    static const QRegularExpression widthRx("\\b(disp[-_]w (?:= )?)320\\b");
    static const QRegularExpression heightRx("\\b(disp[-_]h (?:= )?)240\\b");
    static const QRegularExpression pullRx("[^\\n]*\\bgpio[-_]configure[( ][39]\\b[^\\n]*\\n");
    // The pins of a button in the examples
    static const QRegularExpression readRx("\\(gpio-read [39]\\)");
    static const QRegularExpression readCRx("\\bgpio_read\\([39]\\)");
    message.replace(widthRx, small ? "\\1172" : "\\1480").replace(heightRx, "\\1320").remove(pullRx)
            .replace(readRx, "(button-read)").replace(readCRx, "button_read()");
    if (small) {
        message.replace("(disp-render img 0 0 ", "(disp-render img 34 0 ").replace("disp_render(img, 0, 0,", "disp_render(img, 34, 0,")
                .replace("at x 0 and y 0 of the display", "at x 34 and y 0, where the display starts");
    }
    return message;
}

QString LispAiPrompt::namedTarget(const QString &platform)
{
    // As short as for a connected device. That it does not have the functions of motor controllers makes small models
    // avoid the ones that it has too.
    return platform == "Express" ? "VESC Express, which is an ESP32. Its pins are the numbers of the GPIOs" :
           platform == "ESC" ? "a VESC motor controller" : QString();
}

QStringList LispAiPrompt::unwanted(const QString &request, const QString &code, const QString &platform)
{
    static const QString without = "\\b(?:(?:do|does)(?: not|n'?t) (?:have|use|know|support)|has no|have no|without|"
                                   "instead of|rather than|remove|replace|not use|there is no) (?:the |any |an? )?"
                                   "(?:function )?[`'(]?";
    QStringList res;
    for (const auto &s: LispIndex::symbols(code)) {
        // Not words of the language, such as in "replace the if"
        if (!s.contains('-')) {
            continue;
        }
        const QRegularExpression rx(without + QRegularExpression::escape(s) + "(?![\\w-])",
                                    QRegularExpression::CaseInsensitiveOption);
        const auto f = LispIndex::instance().function(s, platform);
        if (f && (request.contains(rx) || !LispIndex::isAvailable(*f, platform, QString()))) {
            res.append(s);
        }
    }
    return res;
}

bool LispAiPrompt::asksForFunction(const LispAiTask &task, const QString &request, const LispAiEdit &edit)
{
    // Only new code that stands by itself. A change follows the code that is there.
    if (task.id != "ask" || edit.hasSelection() || edit.isInside()) {
        return false;
    }

    static const auto opt = QRegularExpression::CaseInsensitiveOption;
    static const QRegularExpression functionRx("\\bfunctions?\\b", opt);
    // What the translation does not have, and what is more than a calculation: something that takes time or that
    // the function does to the device
    static const QRegularExpression otherRx("\\b(lists?|strings?|texts?|symbols?|print\\w*|threads?|events?|forever|"
                                            "continuous\\w*|periodic\\w*|background|every [\\d.]+ ?\\w+|each time|"
                                            "whenever|waits?|blinks?|beeps?|(turn|switch)(s|es)? (\\w+ )*(on|off)|"
                                            "(sends?|sets?|logs?|stores?|saves?|starts?|stops?|drives?|plays?|shows?|"
                                            "displays?|draws?|toggles?|enables?|disables?) (the|an?|it|them|all))\\b", opt);
    if (!functionRx.match(request).hasMatch() || otherRx.match(request).hasMatch()) {
        return false;
    }

    // A function of LispBM or of the firmware in the request means code that works with it
    static const QRegularExpression nameRx("[a-z][a-z0-9]*(?:-[a-z0-9]+)+");
    auto names = nameRx.globalMatch(request);
    while (names.hasNext()) {
        if (LispIndex::instance().function(names.next().captured())) {
            return false;
        }
    }
    return true;
}

bool LispAiPrompt::isHelper(const QString &code, const QString &request)
{
    const QVector<Node> forms = Reader(code).readAll();
    const int ind = LispAiFix::requestedForm(request, code, forms);
    if (ind < 0) {
        return false;
    }

    const QString body = bodyOf(code, forms.at(ind));
    for (const auto &r: recipes()) {
        if (!r.helper) {
            continue;
        }
        for (const Node &f: Reader(r.code).readAll()) {
            if (symbolAt(f, 0).startsWith("defun") && bodyOf(r.code, f) == body) {
                return true;
            }
        }
    }
    return false;
}

bool LispAiPrompt::asksForCProgram(const LispAiTask &task, const QString &request, const QString &code,
                                   const LispAiEdit &edit)
{
    // Only a new program. A change follows the code that is there, which is LispBM.
    if (!task.writesCode || task.usesCode || !edit.isEmpty() || !code.trimmed().isEmpty()) {
        return false;
    }
    if (task.id == "ask" && drawsOnDisplay(request)) {
        return true;
    }
    // Not what is about LispBM itself or what it has that C does not, and not a single function, which has a step
    // through C of its own
    static const QRegularExpression lispRx("\\b(lists?|macros?|lambdas?|closures?|symbols?|assoc\\w*|"
                                           "quoted?|mailbox\\w*|recv|foldl)\\b",
                                           QRegularExpression::CaseInsensitiveOption);
    return !lispRx.match(request).hasMatch() && !asksForFunction(task, request, edit);
}

QString LispAiPrompt::cProgramSystemPrompt()
{
    return "You are an assistant in VESC Tool, the configuration tool for VESC motor controllers. You write C code "
           "for scripts that run on VESC motor controllers (ESC) and on VESC Express. VESC Tool translates the C "
           "code to LispBM, the language of the scripts, so use only this subset of C:\n"
           "- Globals, functions and void main(void), which runs once when the script starts. A script that keeps "
           "running has an endless loop in main. Every endless loop must sleep. sleep takes seconds: sleep(1.0) "
           "runs the loop once per second and sleep(0.01) at 100 Hz. sleep only pauses the script, the motor "
           "control continues.\n"
           "- The types int, float, bool, uint32_t for what systime() gives and char * for a text. Bytes, as CAN "
           "frames and the UART have them, are an array: uint8_t tx[8]; Any other value of the device, such as an "
           "image or a font, is an lbm_value, which is NULL where the reference says nil. A list is an array of "
           "them: lbm_value colors[] = {0x000000, 0xffffff};\n"
           "- if, else, for, while, switch, return and the usual operators. 1 is an integer and 1.0 is a float. "
           "Division of integers truncates, so use floats for math.\n"
           "- The functions of the device are those of LispBM, which the reference shows in the form of LispBM. In C "
           "the name has _ for - and the arguments are in ( ) with commas: (canget-rpm 10) is canget_rpm(10) and "
           "(img-clear img) is img_clear(img).\n"
           "- A name that the reference writes with ' is a symbol, which is in capitals in C: 'indexed4 is INDEXED4 "
           "and 'pin-mode-in-pu is PIN_MODE_IN_PU. An option such as '(thickness 3) is THICKNESS(3), and '(filled) "
           "is FILLED.\n"
           "- A text with a number in it is made with sprintf: char txt[16]; sprintf(txt, \"%.1f V\", volts); "
           "strlen(txt) is its length, and printf prints a line.\n"
           "- The functions of math.h for float, such as sinf, cosf, sqrtf, fabsf, powf and floorf.\n"
           "- A second loop that has to keep a rate of its own is a function with an endless loop, which main "
           "starts as a thread with spawn(150, name); where 150 is the size of its stack.\n"
           "- What arrives is given to a function with a fixed name, which you define when the code needs it: "
           "void on_can_sid(int id, uint8_t *data) for each CAN frame with a standard ID, on_can_eid for those "
           "with an extended ID and void on_data_rx(uint8_t *data) for data from a QML page.\n"
           "- No includes, no structs, no pointers other than char * and uint8_t *, and no malloc.\n"
           "- Comments are one short line. They say what the code does, never what you consider or doubt.\n\n" +
           // The signals of a motor controller as the other prompt has them, in the form of C
           proseInC(commonSignals()).replace("(* get_vin() get_current_in())", "get_vin() * get_current_in()")
               .replace("canget- and canset-", "canget_ and canset_").trimmed() + "\n"
           "- VESC Express does not have these. It gets the values of a motor controller from its status messages on "
           "the CAN-bus, with its CAN ID: canget_rpm(id) is the ERPM, canget_current(id) the motor current and "
           "canget_current_in(id) the battery current in A, canget_vin(id) the battery voltage, canget_duty(id) the "
           "duty cycle from -1.0 to 1.0, canget_temp_fet(id) the temperature of the controller and "
           "canget_temp_motor(id) that of the motor in degrees C.\n\n"
           "Only use functions that are in this text, in the reference that you get or that the code defines. If "
           "something cannot be done with them, say so instead of making up a function.\n"
           "When you write code, first say in two to four short lines which signals in which units, which numbers "
           "and which timing the request needs. Then give the complete code in one ```c block, and nothing after it. "
           "Write the shortest code that does what is asked, without extra features.";
}

QString LispAiPrompt::cSystemPrompt()
{
    return "You write C functions for a VESC motor controller. VESC Tool translates the C code to LispBM, so use only "
           "this subset of C:\n"
           "- Functions, local variables, if, else, for, while, return and the usual operators.\n"
           "- The types float, int, int32_t, uint32_t, uint8_t and bool. Byte arrays are uint8_t pointers as "
           "parameters.\n"
           "- The functions of math.h for float, such as sinf, cosf, sqrtf, fabsf, powf, logf, expf, floorf and fmodf.\n"
           "- No includes, no main, no structs, no globals, no static and no malloc.\n"
           "Give the function the name of the request, with _ where the request has -. Its parameters are in the order "
           "of the request.\n"
           "Answer with the code in one ```c block and nothing else.";
}

QString LispAiPrompt::cMessage(const QString &request, const QString &name, const QStringList &params)
{
    // The function as LispBM has it, in the form of C
    QString msg = request.trimmed();
    if (!name.isEmpty()) {
        msg += "\n\nIn C that is " + QString(name).replace('-', '_') + "(" + params.join(", ").replace('-', '_') + ").";
    }
    return msg;
}

QString LispAiPrompt::followUpMessage(const LispAiTask &task, const QString &asked, const LispAiEdit &edit,
                                      bool withFile, const QString &platform, const QString &firmware, int budgetChars,
                                      QStringList *usedDocs, const QString &context, const QString &facts,
                                      const QString &target)
{
    const QString request = withoutVerbCan(asked);
    Reference ref(budgetChars, usedDocs, docPlatform(platform, request, edit.file), firmware, request + " " + edit.file);
    if (!task.writesCode) {
        for (const auto &s: LispIndex::symbols(request + " " + (withFile ? edit.selection() : QString()))) {
            ref.add(LispIndex::instance().function(s), 250);
        }
    }
    // Something that is only told needs no examples or articles, which small models take for what they have to write
    const bool tells = task.writesCode && onlyTells(request);
    const QStringList pins = task.writesCode ? outputs(request, request + " " + edit.file, platform) : QStringList();
    if (!pins.isEmpty()) {
        ref.addTopics({"#io-init", "#io-write", "#io-pwm"});
    }
    ref.addHardware(request, edit.file);
    ref.addTopics(topicFunctions(request, platform));
    // For something new that the request asks for. What is selected is the example for its new version. When a function
    // has to be replaced it is there again if the conversation has it already, and not next to one from other files.
    const bool replaces = !edit.without.isEmpty();
    QString example = task.writesCode && !tells && !edit.hasSelection() ?
                recipesFor(request, QString(), 1, platform, false, replaces ? nullptr : usedDocs) : QString();
    if (!tells) {
        ref.search(request + " " + edit.selection(), 4, replaces && !example.isEmpty() ? 0 : 1);
    }

    QString msg;
    if (!ref.text.isEmpty()) {
        msg += "More reference:\n\n" + ref.text.trimmed() + "\n\n";
    }
    if (!pins.isEmpty()) {
        example = forOutput(example, pins.first(), edit.file);
    }
    if (!example.isEmpty()) {
        msg += "An example that works. Follow its way of doing things, with the values, pins and outputs of the "
               "conversation:\n\n" + example;
    }
    if (!target.isEmpty()) {
        msg += "Target from here on: " + target + ".\n\n";
    }
    QStringList notes = commandNotes(request, platform);
    notes.removeAll(QString());
    const QString note = task.writesCode && !notes.isEmpty() ? "\nNote: " + notes.join("; ") + "." : QString();
    msg += importedDefinitions(LispIndex::symbols(request + " " + (withFile ? edit.selection() : QString())), context,
                               budgetChars / 3);
    if (tells) {
        // Nothing has to go to the cursor
        if (withFile && !edit.isEmpty()) {
            static const QRegularExpression markRx(" *; <new code goes here>\\n?");
            msg += fileMessage(edit, edit.view(fileChars() / 2, request).remove(markRx));
        }
        return msg + facts + "The user says about the code: " + request.trimmed() + note + tellInstruction(edit);
    }
    if (withFile && !edit.isEmpty()) {
        msg += fileMessage(edit, edit.view(fileChars() / 2, request));
        if (!task.writesCode) {
            return msg + checkResult(edit, context, platform, firmware) + facts + "Request: " + asked.trimmed();
        }
        return msg + facts + "Request: " + asked.trimmed() + note + editInstruction(edit);
    }
    return msg + facts + asked.trimmed() + note;
}
