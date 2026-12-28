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

#include "dbcfile.h"
#include <QFile>
#include <QHash>
#include <QLocale>
#include <QRegularExpression>
#include <QSet>
#include <QStringDecoder>
#include <cstring>

// A type that does not fit the number of bits is not used, but it stays in the file
bool DbcSignal::isFloat() const
{
    return (valType == 1 && length == 32) || (valType == 2 && length == 64);
}

// Only a signal with 32 or 64 bits can be a float
void DbcSignal::setFloat(bool on)
{
    valType = on && length == 32 ? 1 : on && length == 64 ? 2 : -1;
}

// The start is the lowest bit of a little endian signal and the highest bit of a big endian one, so it changes too. The
// signal keeps its bits when it is within a byte or has whole bytes. Otherwise it keeps its bytes, and how many bits it
// has in each of them.
void DbcSignal::setBigEndian(bool on)
{
    if (on != bigEndian) {
        int bit = startBit % 8;
        bool inByte = bigEndian ? bit - length + 1 >= 0 : bit + length <= 8;
        startBit += !inByte ? 7 - 2 * bit : bigEndian ? 1 - length : length - 1;
        bigEndian = on;
    }
}

// The place in the frame (byte * 8 + bit) of bit ind of the signal, counted from its most significant bit
int DbcSignal::bitPos(int ind) const
{
    if (bigEndian) {
        int pos = (startBit / 8) * 8 + 7 - startBit % 8 + ind;
        return (pos / 8) * 8 + 7 - pos % 8;
    }

    return startBit + length - 1 - ind;
}

bool DbcSignal::raw(const QByteArray &data, qint64 &value) const
{
    if (length < 1 || length > 64) {
        return false;
    }

    quint64 res = 0;
    for (int i = 0;i < length;i++) {
        int pos = bitPos(i);
        if (pos / 8 >= data.size()) {
            return false;
        }
        res = (res << 1) | ((quint8(data.at(pos / 8)) >> (pos % 8)) & 1);
    }

    if (isSigned && length < 64 && (res >> (length - 1))) {
        res |= ~quint64(0) << length;
    }

    value = qint64(res);
    return true;
}

void DbcSignal::setRaw(QByteArray &data, qint64 value) const
{
    for (int i = 0;i < length;i++) {
        int pos = bitPos(i);
        if (pos / 8 < data.size()) {
            int bit = (quint64(value) >> (length - 1 - i)) & 1;
            data[pos / 8] = char((quint8(data.at(pos / 8)) & ~(1 << (pos % 8))) | (bit << (pos % 8)));
        }
    }
}

// The number that the bits of the signal are, before the factor and the offset
double DbcSignal::rawToNumber(qint64 raw) const
{
    if (isFloat() && valType == 1) {
        float res;
        quint32 bits = quint32(raw);
        memcpy(&res, &bits, sizeof(res));
        return double(res);
    } else if (isFloat()) {
        double res;
        memcpy(&res, &raw, sizeof(res));
        return res;
    }

    return isSigned ? double(raw) : double(quint64(raw));
}

qint64 DbcSignal::numberToRaw(double number) const
{
    if (isFloat() && valType == 1) {
        float val = float(number);
        quint32 bits;
        memcpy(&bits, &val, sizeof(bits));
        return bits;
    } else if (isFloat()) {
        qint64 bits;
        memcpy(&bits, &number, sizeof(bits));
        return bits;
    }

    return qRound64(number);
}

// The ID as it is in the file, where the highest bit says that it is an extended one
quint32 DbcMessage::rawId() const
{
    return id | (isExtended ? 0x80000000 : 0);
}

// The value of a signal in a frame. There is none when the frame is too short or has another group of
// multiplexed signals.
bool DbcMessage::value(int ind, const QByteArray &data, qint64 &raw, double &val) const
{
    const DbcSignal &sig = sigs.at(ind);
    if (!sig.raw(data, raw)) {
        return false;
    }

    if (sig.mux.startsWith('m')) {
        for (const DbcSignal &s: sigs) {
            qint64 sel = 0;
            if (s.mux == "M" && (!s.raw(data, sel) || sig.mux != "m" + QString::number(sel))) {
                return false;
            }
        }
    }

    val = sig.rawToNumber(raw) * sig.factor + sig.offset;
    return true;
}

// The value of a signal in a frame as text, empty when the frame does not have it
QString DbcMessage::valueText(int ind, const QByteArray &data) const
{
    const DbcSignal &sig = sigs.at(ind);
    qint64 raw = 0;
    double val = 0.0;
    if (!value(ind, data, raw, val)) {
        return QString();
    }

    for (const auto &v: sig.values) {
        if (sig.isFloat() ? v.first * sig.factor + sig.offset == val : v.first == raw) {
            return v.second + " (" + QString::number(v.first) + ")";
        }
    }

    // A float32 has about 7 digits
    int digits = sig.isFloat() && sig.valType == 1 ? 7 : 10;
    return QString::number(val, 'g', digits) + (sig.unit.isEmpty() ? "" : " " + sig.unit);
}

bool DbcFile::load(const QString &fileName)
{
    QFile file(fileName);
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }

    // Files from older tools are not in UTF-8
    QByteArray data = file.readAll();
    QStringDecoder decoder(QStringDecoder::Utf8);
    QString text = decoder(data);
    mLatin1 = decoder.hasError();
    if (mLatin1) {
        text = QString::fromLatin1(data);
    }

    parse(text);
    return true;
}

bool DbcFile::save(const QString &fileName) const
{
    QFile file(fileName);
    if (!file.open(QIODevice::WriteOnly)) {
        return false;
    }

    QString text = toString();
    QByteArray data = mLatin1 ? text.toLatin1() : text.toUtf8();
    return file.write(data) == data.size();
}

void DbcFile::parse(const QString &text)
{
    static const QString str = "\"((?:[^\"\\\\]|\\\\.)*)\"";
    static const QRegularExpression reBo("^BO_\\s+(\\d+)\\s+(\\w+)\\s*:\\s*(\\d+)(?:\\s+(\\w+))?$");
    static const QRegularExpression reSg("^SG_\\s+(\\w+)(?:\\s+(M|m\\d+M?))?\\s*:\\s*(\\d+)\\|(\\d+)@([01])([+-])\\s*"
                                         "\\(([^,()]+),([^,()]+)\\)\\s*\\[([^|\\[\\]]*)\\|([^|\\[\\]]*)\\]\\s*" +
                                         str + "\\s*(.*)$");
    static const QRegularExpression reCm("^CM_\\s+(BO_|SG_)\\s+(\\d+)\\s+(?:(\\w+)\\s+)?" + str + "\\s*;$");
    static const QRegularExpression reVal("^VAL_\\s+(\\d+)\\s+(\\w+)\\s(.*);$",
                                          QRegularExpression::DotMatchesEverythingOption);
    static const QRegularExpression reValItem("(-?\\d+)\\s+" + str);
    static const QRegularExpression reValType("^SIG_VALTYPE_\\s+(\\d+)\\s+(\\w+)(?:\\s*:\\s*|\\s+)(\\d)\\s*;$");
    static const QRegularExpression reCycle("^BA_\\s+\"GenMsgCycleTime\"\\s+BO_\\s+(\\d+)\\s+(\\d+)\\s*;$");
    static const QRegularExpression reKeyEnd("[\\s:]");
    static const QHash<QString, int> ranks = {
        {"BO_", 1}, {"SG_", 1}, {"BO_TX_BU_", 2}, {"EV_", 2}, {"ENVVAR_DATA_", 2}, {"SGTYPE_", 2}, {"CM_", 3},
        {"BA_DEF_", 4}, {"BA_DEF_REL_", 4}, {"BA_DEF_SGTYPE_", 4}, {"BA_DEF_DEF_", 5}, {"BA_DEF_DEF_REL_", 5},
        {"BA_", 6}, {"BA_REL_", 6}, {"BA_SGTYPE_", 6}, {"VAL_", 7}, {"CAT_DEF_", 8}, {"CAT_", 8}, {"FILTER", 8},
        {"SIG_TYPE_REF_", 8}, {"SIG_GROUP_", 8}, {"SIG_VALTYPE_", 8}, {"SIGTYPE_VALTYPE_", 8}, {"SG_MUL_VAL_", 9}};

    messages.clear();
    mOther.clear();
    badLines = 0;
    mCrlf = text.contains("\r\n");

    QHash<quint32, int> ids;
    int now = -1;
    int rank = 0;
    const QStringList lines = QString(text).remove('\r').split('\n');

    auto findSig = [this, &ids](const QString &id, const QString &name) -> DbcSignal* {
        int ind = ids.value(id.toUInt(), -1);
        for (int i = 0;ind >= 0 && i < messages.at(ind).sigs.size();i++) {
            if (messages.at(ind).sigs.at(i).name == name) {
                return &messages[ind].sigs[i];
            }
        }
        return nullptr;
    };

    for (int i = 0;i < lines.size();i++) {
        // A text in quotes can go on over several lines, but not in a signal or over the start of a message
        QString line = lines.at(i);
        int quotes = line.count('"') - line.count("\\\"");
        while (quotes % 2 && i + 1 < lines.size() && !line.trimmed().startsWith("SG_") &&
               !reBo.match(lines.at(i + 1).trimmed()).hasMatch()) {
            i++;
            line += "\n" + lines.at(i);
            quotes += lines.at(i).count('"') - lines.at(i).count("\\\"");
        }

        QString st = line.trimmed();
        if (st.isEmpty()) {
            if (rank == 0) {
                mOther.append({0, ""});
            }
            continue;
        }

        // The names under NS_ are keywords too, but they are indented
        QString key = st.left(st.indexOf(reKeyEnd));
        if (!line.at(0).isSpace() || key == "SG_" || key == "BO_") {
            rank = ranks.value(key, rank);
        }

        QRegularExpressionMatch m;
        bool ok = false;
        DbcSignal *sig = nullptr;

        if (key == "BO_") {
            m = reBo.match(st);
            quint32 id = m.captured(1).toUInt(&ok);
            now = -1;
            if (ok) {
                DbcMessage msg;
                msg.id = id & 0x7FFFFFFF;
                msg.isExtended = id & 0x80000000;
                msg.name = m.captured(2);
                msg.dlc = m.captured(3).toInt();
                msg.sender = m.captured(4) == "Vector__XXX" ? QString() : m.captured(4);
                now = messages.size();
                ids.insert(id, now);
                messages.append(msg);
            } else {
                badLines++;
                mOther.append({1, line});
            }
        } else if (key == "SG_") {
            // A signal with a place that no frame has is kept as it is
            m = reSg.match(st);
            int start = m.captured(3).toInt(&ok);
            int length = m.captured(4).toInt();
            if (m.hasMatch() && now >= 0 && ok && start < 512 && length >= 1 && length <= 64) {
                DbcSignal s;
                s.name = m.captured(1);
                s.mux = m.captured(2);
                s.startBit = start;
                s.length = length;
                s.bigEndian = m.captured(5) == "0";
                s.isSigned = m.captured(6) == "-";
                s.factor = m.captured(7).toDouble();
                s.offset = m.captured(8).toDouble();
                s.min = m.captured(9).toDouble();
                s.max = m.captured(10).toDouble();
                s.unit = m.captured(11).replace("\\\"", "\"");
                s.receivers = m.captured(12).remove(' ').remove("Vector__XXX");
                messages[now].sigs.append(s);
            } else if (now >= 0) {
                badLines++;
                messages[now].other.append(line);
            } else {
                badLines++;
                mOther.append({1, line});
            }
        } else if (key == "CM_" && (m = reCm.match(st)).hasMatch() && m.captured(1) == "BO_" &&
                   ids.contains(m.captured(2).toUInt())) {
            messages[ids.value(m.captured(2).toUInt())].comment = m.captured(4).replace("\\\"", "\"");
        } else if (key == "CM_" && m.hasMatch() && (sig = findSig(m.captured(2), m.captured(3)))) {
            sig->comment = m.captured(4).replace("\\\"", "\"");
        } else if (key == "VAL_" && (m = reVal.match(st)).hasMatch() && (sig = findSig(m.captured(1), m.captured(2)))) {
            auto it = reValItem.globalMatch(m.captured(3));
            while (it.hasNext()) {
                QRegularExpressionMatch item = it.next();
                sig->values.append({item.captured(1).toLongLong(), item.captured(2).replace("\\\"", "\"")});
            }
        } else if (key == "SIG_VALTYPE_" && (m = reValType.match(st)).hasMatch() &&
                   (sig = findSig(m.captured(1), m.captured(2)))) {
            sig->valType = m.captured(3).toInt();
        } else if (key == "BA_" && (m = reCycle.match(st)).hasMatch() && ids.contains(m.captured(1).toUInt()) &&
                   m.captured(2).toInt() > 0) {
            messages[ids.value(m.captured(1).toUInt())].cycleTime = m.captured(2).toInt();
        } else {
            mOther.append({rank, line});
        }
    }
}

QString DbcFile::toString() const
{
    QString out;
    bool header = false;
    bool cycleDef = false;
    bool cycle = false;

    static const QRegularExpression reSep("[\\s:]+");
    QSet<QString> known;
    for (const auto &o: mOther) {
        header = header || (o.first == 0 && !o.second.isEmpty());
        if (o.first == 0) {
            const QStringList words = o.second.split(reSep, Qt::SkipEmptyParts);
            known += QSet<QString>(words.begin(), words.end());
        }
        cycleDef = cycleDef || (o.first == 4 && o.second.contains("\"GenMsgCycleTime\""));
    }

    // The senders and receivers that the list of nodes does not have are added to it
    auto nodes = [this, &known](QString line) {
        for (const DbcMessage &msg: messages) {
            QStringList names(msg.sender);
            for (const DbcSignal &s: msg.sigs) {
                names += s.receivers.split(',');
            }
            for (const QString &name: names) {
                if (!name.isEmpty() && !known.contains(name)) {
                    known.insert(name);
                    line += " " + name;
                }
            }
        }
        return line;
    };
    auto others = [this, &out, &nodes](int rank) {
        for (const auto &o: mOther) {
            if (o.first == rank) {
                out += (rank == 0 && o.second.startsWith("BU_") ? nodes(o.second) : o.second) + "\n";
            }
        }
    };
    // A backslash at the end would take the closing quote with it
    auto quoted = [](QString s) {
        int slashes = 0;
        while (slashes < s.size() && s.at(s.size() - 1 - slashes) == '\\') {
            slashes++;
        }
        return "\"" + s.replace("\"", "\\\"") + (slashes % 2 ? " " : "") + "\"";
    };
    auto number = [](double d) {
        return QString::number(d, 'g', QLocale::FloatingPointShortest);
    };
    auto rawId = [](const DbcMessage &msg) {
        return QString::number(msg.rawId());
    };

    if (!header) {
        out += "VERSION \"\"\n\nNS_ :\n\nBS_:\n\n" + nodes("BU_:") + "\n\n";
    }
    others(0);

    for (const DbcMessage &msg: messages) {
        out += "BO_ " + rawId(msg) + " " + msg.name + ": " + QString::number(msg.dlc) + " " +
               (msg.sender.isEmpty() ? "Vector__XXX" : msg.sender) + "\n";
        for (const DbcSignal &s: msg.sigs) {
            out += " SG_ " + s.name + (s.mux.isEmpty() ? "" : " " + s.mux) + " : " + QString::number(s.startBit) + "|" +
                   QString::number(s.length) + "@" + (s.bigEndian ? "0" : "1") + (s.isSigned ? "-" : "+") +
                   " (" + number(s.factor) + "," + number(s.offset) + ") [" + number(s.min) + "|" + number(s.max) + "] " +
                   quoted(s.unit) + "  " + (s.receivers.isEmpty() ? "Vector__XXX" : s.receivers) + "\n";
        }
        for (const QString &o: msg.other) {
            out += o + "\n";
        }
        out += "\n";
        cycle = cycle || msg.cycleTime > 0;
    }
    others(1);
    others(2);

    for (const DbcMessage &msg: messages) {
        if (!msg.comment.isEmpty()) {
            out += "CM_ BO_ " + rawId(msg) + " " + quoted(msg.comment) + ";\n";
        }
        for (const DbcSignal &s: msg.sigs) {
            if (!s.comment.isEmpty()) {
                out += "CM_ SG_ " + rawId(msg) + " " + s.name + " " + quoted(s.comment) + ";\n";
            }
        }
    }
    others(3);

    if (cycle && !cycleDef) {
        out += "BA_DEF_ BO_ \"GenMsgCycleTime\" INT 0 65535;\n";
    }
    others(4);
    if (cycle && !cycleDef) {
        out += "BA_DEF_DEF_ \"GenMsgCycleTime\" 0;\n";
    }
    others(5);
    others(6);

    for (const DbcMessage &msg: messages) {
        if (msg.cycleTime > 0) {
            out += "BA_ \"GenMsgCycleTime\" BO_ " + rawId(msg) + " " + QString::number(msg.cycleTime) + ";\n";
        }
    }

    for (const DbcMessage &msg: messages) {
        for (const DbcSignal &s: msg.sigs) {
            if (!s.values.isEmpty()) {
                out += "VAL_ " + rawId(msg) + " " + s.name;
                for (const auto &v: s.values) {
                    out += " " + QString::number(v.first) + " " + quoted(v.second);
                }
                out += " ;\n";
            }
        }
    }
    others(7);
    others(8);

    for (const DbcMessage &msg: messages) {
        for (const DbcSignal &s: msg.sigs) {
            if (s.valType >= 0) {
                out += "SIG_VALTYPE_ " + rawId(msg) + " " + s.name + " : " + QString::number(s.valType) + ";\n";
            }
        }
    }
    others(9);

    return mCrlf ? out.replace("\n", "\r\n") : out;
}

// The statements that are kept as they are name a message by its ID and a signal by that ID and its name. They
// follow a new ID, or a new name when sig is given, and are taken away when to is empty.
void DbcFile::updateOther(const DbcMessage &msg, const QString &sig, const QString &to)
{
    QString id = QString::number(msg.rawId());
    QRegularExpression re(sig.isEmpty() ?
                              "\\b(?:BO_|SG_|BO_TX_BU_|SIG_GROUP_|SIG_VALTYPE_|SG_MUL_VAL_|VAL_)\\s+\\K" + id + "\\b" :
                              "\\b(?:SG_|SIG_VALTYPE_|SG_MUL_VAL_)\\s+" + id + "\\s+(?:\\w+\\s+)?\\K" + sig + "\\b");

    for (int i = mOther.size() - 1;i >= 0;i--) {
        if (mOther.at(i).first > 1 && mOther.at(i).second.contains(re)) {
            if (to.isEmpty()) {
                mOther.removeAt(i);
            } else {
                mOther[i].second.replace(re, to);
            }
        }
    }
}

// LispBM code that sends and reads the given messages
QString DbcFile::toLisp(const QList<int> &inds) const
{
    auto sym = [](QString name) {
        return name.toLower().replace('_', '-');
    };
    // LispBM reads a number with a point and digits after it only
    auto number = [](double d) {
        static const QRegularExpression zeros("(\\.\\d+?)0+$");
        return QString::number(d, 'f', 12).replace(zeros, "\\1");
    };
    auto bits = [](const DbcSignal &s, const QString &to, const QString &value) {
        return "(buf" + to + "-bits-" + (s.isFloat() ? "f32 " : s.isSigned ? "i " : "u ") +
               (to == "set" ? "buf " : "data ") + QString::number(s.startBit) +
               (s.isFloat() ? QString() : " " + QString::number(s.length)) + value +
               (s.bigEndian ? " 'dbc)" : " 'little-endian)");
    };
    // LispBM has functions for float32 only
    auto noDouble = [](const DbcSignal &s) {
        return s.isFloat() && s.valType == 2 ? "; " + s.name + " is a float64, which is not supported\n" : QString();
    };

    QString out = "; Made from a DBC file. The functions for the bits need firmware 7.01 or later.\n";
    QString sid, eid;

    // A signal with a name that several messages have is read into a variable with the name of its message in front
    QHash<QString, int> uses;
    for (int ind: inds) {
        for (const DbcSignal &s: messages.at(ind).sigs) {
            uses[sym(s.name)]++;
        }
    }

    for (int ind: inds) {
        const DbcMessage &msg = messages.at(ind);
        QString name = sym(msg.name);
        QString id = "0x" + QString::number(msg.id, 16).toUpper() + (msg.isExtended ? "u32" : "");
        const DbcSignal *muxer = nullptr;
        QStringList groups;
        auto var = [&](const DbcSignal &s) {
            return (uses.value(sym(s.name)) > 1 ? name + "-" : "") + sym(s.name);
        };

        for (const DbcSignal &s: msg.sigs) {
            if (s.mux == "M") {
                muxer = &s;
            } else if (!s.mux.isEmpty() && !groups.contains(s.mux)) {
                groups.append(s.mux);
            }
        }
        if (!muxer) {
            groups.clear();
        }

        // A multiplexed message has a function for each of its groups of signals
        out += "\n; " + msg.name + (msg.comment.isEmpty() ? "" : ": " + msg.comment.section('\n', 0, 0)) + "\n";
        for (const QString &g: groups.isEmpty() ? QStringList(QString()) : groups) {
            QString muxValue = QString(g).remove('m').remove('M');
            QStringList args;
            QString sets;
            for (const DbcSignal &s: msg.sigs) {
                QString value = sym(s.name);
                if (&s == muxer && !g.isEmpty()) {
                    value = muxValue;
                } else if (groups.isEmpty() || !s.mux.startsWith('m') || s.mux == g) {
                    if (!noDouble(s).isEmpty()) {
                        sets += "    " + noDouble(s);
                        continue;
                    }
                    args.append(value);
                    if (s.offset != 0.0) {
                        value = "(- " + value + " " + number(s.offset) + ")";
                    }
                    if (s.factor != 1.0 && s.factor != 0.0) {
                        value = "(/ " + value + " " + number(s.factor) + ")";
                        value = s.isFloat() ? value : "(round " + value + ")";
                    }
                } else {
                    continue;
                }
                sets += "    " + bits(s, "set", " " + value) + "\n";
            }
            out += "(defun send-" + name + (g.isEmpty() ? "" : "-" + g) + " (" + args.join(' ') + ") {\n" +
                   "    (var buf (bufcreate " + QString::number(msg.dlc) + "))\n" + sets +
                   "    (can-send-" + (msg.isExtended ? "eid " : "sid ") + id + " buf)\n})\n\n";
        }

        auto read = [&](const DbcSignal &s, const QString &indent) {
            if (!noDouble(s).isEmpty()) {
                return indent + noDouble(s);
            }
            QString value = bits(s, "get", "");
            if (s.factor != 1.0) {
                value = "(* " + value + " " + number(s.factor) + ")";
            }
            if (s.offset != 0.0) {
                value = "(+ " + value + " " + number(s.offset) + ")";
            }
            return indent + "(def " + var(s) + " " + value + ")" + (s.unit.isEmpty() ? "" : " ; " + s.unit) + "\n";
        };

        QString reads;
        for (const DbcSignal &s: msg.sigs) {
            if (groups.isEmpty() || !s.mux.startsWith('m')) {
                reads += read(s, "    ");
            }
        }
        for (const QString &g: groups) {
            reads += "    (if (= " + var(*muxer) + " " + QString(g).remove('m').remove('M') + ") {\n";
            for (const DbcSignal &s: msg.sigs) {
                if (s.mux == g) {
                    reads += read(s, "        ");
                }
            }
            reads += "    })\n";
        }
        if (!reads.isEmpty()) {
            out += "(defun read-" + name + " (data) {\n" + reads + "})\n";
            (msg.isExtended ? eid : sid) += "        ((= id " + id + ") (read-" + name + " data))\n";
        }
    }

    // The frames that come in go to the functions that read them
    if (!sid.isEmpty()) {
        out += "\n(defun proc-sid (id data)\n    (cond\n" + sid + "))\n";
    }
    if (!eid.isEmpty()) {
        out += "\n(defun proc-eid (id data)\n    (cond\n" + eid + "))\n";
    }
    if (!sid.isEmpty() || !eid.isEmpty()) {
        out += "\n(defun event-handler ()\n    (loopwhile t\n        (recv\n";
        out += sid.isEmpty() ? "" : "            ((event-can-sid . ((? id) . (? data))) (proc-sid id data))\n";
        out += eid.isEmpty() ? "" : "            ((event-can-eid . ((? id) . (? data))) (proc-eid id data))\n";
        out += "            (_ nil)\n)))\n\n(event-register-handler (spawn event-handler))\n";
        out += sid.isEmpty() ? "" : "(event-enable 'event-can-sid)\n";
        out += eid.isEmpty() ? "" : "(event-enable 'event-can-eid)\n";
    }

    return out;
}

// A document about the given messages for paper: a list of them, then each one with the place of its signals in
// the frame and a table of the signals. It is HTML of the kind that a QTextDocument reads.
QString DbcFile::toHtml(const QList<int> &inds, const QString &title) const
{
    static const QString table = "<table width=\"100%\" cellspacing=\"0\" cellpadding=\"3\" "
                                 "style=\"border-collapse:collapse; margin-top:8px; font-size:8pt;\"><tr>";

    auto esc = [](const QString &s) {
        return s.trimmed().toHtmlEscaped().replace("\n", "<br>");
    };
    auto grey = [](const QString &s) {
        return "<span style=\"color:#6b7280;\">" + s + "</span>";
    };
    auto th = [](const QString &s, bool right = false) {
        return QString("<th align=\"%1\" style=\"border-bottom:1px solid #9aa3ad; color:#6b7280; font-size:7pt;\">"
                       "%2</th>").arg(right ? "right" : "left", s);
    };
    auto td = [](const QString &s, bool right = false, bool wrap = false) {
        return QString("<td align=\"%1\" style=\"border-bottom:1px solid #e3e6ea; white-space:%2;\">%3</td>")
                .arg(right ? "right" : "left", wrap ? "normal" : "nowrap", s);
    };
    auto number = [](double d) {
        return QString::number(d, 'g', QLocale::FloatingPointShortest);
    };
    auto idText = [](const DbcMessage &msg) {
        return "0x" + QString("%1").arg(msg.id, msg.isExtended ? 8 : 3, 16, QLatin1Char('0')).toUpper();
    };

    int sigs = 0;
    for (int ind: inds) {
        sigs += messages.at(ind).sigs.size();
    }

    QString out = "<html><body style=\"color:#1c1f24;\">";
    out += "<p style=\"font-size:18pt; font-weight:bold; margin-bottom:0px;\">" + esc(title) + "</p>";
    out += "<p style=\"margin-top:2px;\">" +
           grey(QString("%1 CAN messages, %2 signals").arg(inds.size()).arg(sigs)) + "</p>";

    out += table + th("ID") + th("Message") + th("Bytes", true) + th("Cycle", true) + th("Sender") +
           th("Description") + "</tr>";
    for (int ind: inds) {
        const DbcMessage &msg = messages.at(ind);
        out += "<tr>" + td(idText(msg)) + td("<b>" + esc(msg.name) + "</b>") + td(QString::number(msg.dlc), true) +
               td(msg.cycleTime > 0 ? QString("%1 ms").arg(msg.cycleTime) : QString(), true) + td(esc(msg.sender)) +
               td(esc(msg.comment.trimmed().section('\n', 0, 0)), false, true) + "</tr>";
    }
    out += "</table>";

    for (int ind: inds) {
        const DbcMessage &msg = messages.at(ind);
        const DbcSignal *muxer = nullptr;
        QStringList groups;
        QString receivers = msg.sigs.isEmpty() ? QString() : msg.sigs.first().receivers;

        for (const DbcSignal &s: msg.sigs) {
            if (s.mux == "M") {
                muxer = &s;
            } else if (!s.mux.isEmpty() && !groups.contains(s.mux)) {
                groups.append(s.mux);
            }
            if (s.receivers != receivers) {
                receivers.clear();
            }
        }
        if (!muxer || groups.isEmpty()) {
            groups = QStringList(QString());
        }
        std::sort(groups.begin(), groups.end(), [](const QString &a, const QString &b) {
            return a.mid(1).toInt() < b.mid(1).toInt();
        });

        QStringList about = {msg.isExtended ? "Extended ID" : "Standard ID", QString("%1 bytes").arg(msg.dlc)};
        if (msg.cycleTime > 0) {
            about.append(QString("every %1 ms").arg(msg.cycleTime));
        }
        if (!msg.sender.isEmpty()) {
            about.append("from " + esc(msg.sender));
        }
        if (!receivers.isEmpty()) {
            about.append("to " + esc(receivers).replace(",", ", "));
        }

        out += "<p style=\"font-size:12pt; font-weight:bold; margin-top:22px; margin-bottom:0px;\">"
               "<span style=\"color:#0b74b8;\">" + idText(msg) + "</span>&nbsp;&nbsp;" + esc(msg.name) + "</p>";
        out += "<p style=\"margin-top:2px; margin-bottom:0px;\">" + grey(about.join(" &middot; ")) + "</p>";
        if (!msg.comment.trimmed().isEmpty()) {
            out += "<p style=\"margin-top:6px; margin-bottom:0px;\">" + esc(msg.comment) + "</p>";
        }

        // The frame, a row for each byte with bit 7 at the left. A multiplexed message has one for each group.
        for (const QString &g: msg.sigs.isEmpty() ? QStringList() : groups) {
            int bytes = qBound(1, msg.dlc, 64);
            QVector<int> own(bytes * 8, -1);
            QVector<bool> clash(bytes * 8, false);
            for (int i = 0;i < msg.sigs.size();i++) {
                const DbcSignal &s = msg.sigs.at(i);
                for (int j = 0;j < s.length && (g.isEmpty() || !s.mux.startsWith('m') || s.mux == g);j++) {
                    int pos = s.bitPos(j);
                    if (pos >= 0 && pos < own.size()) {
                        clash[pos] = own.at(pos) >= 0;
                        own[pos] = i;
                    }
                }
            }

            if (!g.isEmpty()) {
                out += "<p style=\"margin-top:10px; margin-bottom:0px;\">" +
                       grey(esc(muxer->name) + " = " + g.mid(1)) + "</p>";
            }
            out += QString("<table width=\"100%\" cellspacing=\"2\" cellpadding=\"2\" style=\"margin-top:%1px; "
                           "font-size:7pt;\"><tr><td width=\"4%\"></td>").arg(g.isEmpty() ? 10 : 2);
            for (int bit = 7;bit >= 0;bit--) {
                out += "<td width=\"12%\" align=\"center\">" + grey(QString::number(bit)) + "</td>";
            }
            out += "</tr>";

            // Signals next to each other have two tints in turn
            int last = -1;
            bool dark = false;
            for (int byte = 0;byte < bytes;byte++) {
                out += "<tr><td align=\"center\">" + grey(QString::number(byte)) + "</td>";
                for (int bit = 7;bit >= 0;bit--) {
                    int pos = byte * 8 + bit;
                    int sig = own.at(pos);
                    int span = 1;
                    while (sig >= 0 && bit > 0 && own.at(pos - 1) == sig && clash.at(pos - 1) == clash.at(pos)) {
                        span++;
                        bit--;
                        pos--;
                    }
                    if (sig >= 0 && sig != last) {
                        dark = !dark;
                        last = sig;
                    }

                    QString name = sig >= 0 ? esc(msg.sigs.at(sig).name) : QString();
                    if (name.size() > span * 11) {
                        name = name.left(span * 11 - 1) + "\u2026";
                    }
                    if (sig < 0) {
                        name = "<span style=\"color:#b3bac2;\">" + QString::number(pos) + "</span>";
                    }
                    out += QString("<td colspan=\"%1\" align=\"center\" bgcolor=\"%2\">%3</td>")
                            .arg(QString::number(span),
                                 clash.at(pos) ? "#f6d5d2" : sig < 0 ? "#f1f3f5" : dark ? "#c7dff2" : "#dcebf7", name);
                }
                out += "</tr>";
            }
            out += "</table>";
        }
        if (msg.sigs.isEmpty()) {
            continue;
        }

        out += table + th("Signal") + th("Start", true) + th("Bits", true) + th("Endian") + th("Sign") +
               th("Factor", true) + th("Offset", true) + th("Range", true) + th("Unit") +
               (muxer ? th("Mux") : QString()) + th("Description") + "</tr>";
        for (const DbcSignal &s: msg.sigs) {
            QStringList desc;
            if (!s.comment.trimmed().isEmpty()) {
                desc.append(esc(s.comment));
            }
            QStringList values;
            for (const auto &v: s.values) {
                values.append(QString::number(v.first) + " = " + esc(v.second));
            }
            if (!values.isEmpty()) {
                desc.append(grey(values.join(", ")));
            }
            if (receivers.isEmpty() && !s.receivers.isEmpty()) {
                desc.append(grey("to " + esc(s.receivers).replace(",", ", ")));
            }

            out += "<tr>" + td("<b>" + esc(s.name) + "</b>") + td(QString::number(s.startBit), true) +
                   td(QString::number(s.length), true) + td(s.bigEndian ? "Big" : "Little") +
                   td(s.isFloat() ? "Float" : s.isSigned ? "Signed" : "Unsigned") +
                   td(number(s.factor), true) + td(number(s.offset), true) +
                   td(s.min == 0.0 && s.max == 0.0 ? QString() : number(s.min) + " to " + number(s.max), true) +
                   td(esc(s.unit)) + (muxer ? td(s.mux == "M" ? "Selector" : s.mux.mid(1)) : QString()) +
                   td(desc.join("<br>"), false, true) + "</tr>";
        }
        out += "</table>";
    }

    return out + "</body></html>";
}
