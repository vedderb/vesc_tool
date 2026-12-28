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

#include "lispcli.h"
#include "lispcheck.h"
#include "lispindex.h"
#include "lispparser.h"
#include "lisppart.h"
#include "lisptrial.h"
#include "pages/pagelisp.h"
#include <QApplication>
#include <QDebug>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QTextStream>

namespace {

bool readFile(const QString &path, QString *text)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        qCritical().noquote() << "Could not open" << path;
        return false;
    }
    *text = QString::fromUtf8(f.readAll());
    return true;
}

QString count(int num, const QString &what)
{
    return QString("%1 %2%3").arg(num).arg(what, num == 1 ? "" : "s");
}

// The problems of a file and of the others that are in its program, one on each line
int check(const QString &arg, QTextStream &out)
{
    // The platform and firmware of the target can follow the path, as in file.lisp:ESC:6.05
    static const QRegularExpression argRx("^(.*?)(?::(ESC|Express|BMS)?(?::([\\d.]+))?)?$");
    const auto m = argRx.match(arg);
    QString code;
    if (!readFile(m.captured(1), &code)) {
        return 1;
    }

    const QStringList others = PageLisp::recentFiles();
    const QStringList files = QStringList(m.captured(1)) + LispCheck::program(code, m.captured(1), others).files;
    int errors = 0, warnings = 0, notCompiled = 0;
    for (const auto &file: files) {
        const QString relative = QDir::current().relativeFilePath(file);
        const QString name = relative.startsWith("../../") ? file : relative;
        auto print = [&](const LispCheck::Issue &i, const QString &kind) {
            out << name << ":" << i.line << ": " << kind << ": " << QString(i.text).replace('\n', ' ') << "\n";
        };

        if (!readFile(file, &code)) {
            return 1;
        }
        LispCheck::Issue hidden;
        QStringList names;
        for (const auto &i: LispCheck::checkFile(code, LispCheck::program(code, file, others), m.captured(2), m.captured(3))) {
            if (i.hidden) {
                static const QRegularExpression nameRx("`([^`]+)`");
                hidden.line = names.isEmpty() ? i.line : hidden.line;
                names.append(nameRx.match(i.text).captured(1));
            } else {
                const bool isError = i.error && !i.unknown;
                (isError ? errors : warnings)++;
                print(i, isError ? "error" : "warning");
            }
        }
        if (!names.isEmpty()) {
            names.removeDuplicates();
            hidden.text = "Not found, which can be in a part of the program that is not known: " + names.join(", ");
            print(hidden, "note");
        }
        for (const auto &i: LispCheck::notCompiled(code)) {
            notCompiled++;
            print(i, "bytecode");
        }
    }
    out << "Checked " << count(files.size(), "file") << ": " << count(errors, "error") << ", " << count(warnings, "warning")
        << ", " << count(notCompiled, "function") << " not compiled to bytecode\n";
    return errors > 0 ? 1 : 0;
}

// The documentation of functions, or what is similar to a name that does not exist
int doc(const QString &names, QTextStream &out)
{
    auto &index = LispIndex::instance();
    int res = 0;
    for (const auto &name: names.split(' ', Qt::SkipEmptyParts)) {
        // One that differs between the platforms has an entry for each
        QList<const LispIndex::Chunk*> entries;
        for (const auto &platform: {"", "ESC", "Express"}) {
            const auto f = index.function(name, platform);
            if (f && !entries.contains(f)) {
                entries.append(f);
                out << index.render(f, 10000) << "\n\n";
            }
        }
        if (!entries.isEmpty()) {
            continue;
        }

        const QString other = LispIndex::otherName(name);
        const QStringList similar = index.similar(name, 8);
        const bool exists = index.isKnown(name) || LispTrial::functions().contains(name);
        out << name << (exists ? " exists, but it has no documentation." : " does not exist.");
        out << (other.isEmpty() ? QString() : " Use " + other + ".");
        out << (similar.isEmpty() ? QString() : " Similar: " + similar.join(", ")) << "\n";
        res = exists ? res : 1;
    }
    return res;
}

// Runs a file, or expressions after what a file defines, in the simulation
int simulate(const QString &arg, QApplication &app, QTextStream &out)
{
    if (!LispTrial::isAvailable()) {
        qCritical() << "This build of VESC Tool has no simulation";
        return 1;
    }

    // In file.lisp:(function 1) the path ends at the first : that has a file before it
    QString file, code, expression;
    int end = QFileInfo(arg).isFile() ? arg.size() : arg.indexOf(':');
    while (end >= 0 && end < arg.size() && !QFileInfo(arg.left(end)).isFile()) {
        end = arg.indexOf(':', end + 1);
    }
    if (end >= 0) {
        file = arg.left(end);
        if (!readFile(file, &code)) {
            return 1;
        }
    }
    expression = arg.mid(end + 1).trimmed();

    if (!expression.isEmpty()) {
        const int num = LispParser::formsOf(expression).size();
        const QString setup = LispPart::setup(code, INT_MAX);
        if (num == 0 || (setup.isEmpty() && !code.trimmed().isEmpty())) {
            qCritical().noquote() << "The brackets of the" << (num == 0 ? "expression" : "file") << "do not match";
            return 1;
        }
        // A comment can be last
        expression = num > 1 ? "{" + expression + "\n}" : expression;
        code = setup;
    }

    LispTrial trial;
    LispTrial::Result res;
    QObject::connect(&trial, &LispTrial::printed, [&out](const QString &text) {
        // The errors of LispBM come with empty lines
        static const QRegularExpression endRx("\\s+$");
        const QString line = QString(text).remove(endRx);
        if (!line.isEmpty()) {
            out << line << Qt::endl;
        }
    });
    QObject::connect(&trial, &LispTrial::finished, [&](const LispTrial::Result &r) {
        res = r;
        app.quit();
    });
    const QJsonObject scenario = expression.isEmpty() ? LispTrial::defaultScenario(code) : QJsonObject({{"seconds", 5.0}});
    if (!trial.start(code, scenario, expression, QFileInfo(file).absolutePath())) {
        qCritical() << "The simulation could not start. An import that is not found is one reason.";
        return 1;
    }
    app.exec();

    for (const auto &c: LispTrial::commands(res, 20)) {
        out << "Sent: " << c << "\n";
    }
    for (const auto &p: expression.isEmpty() ? LispTrial::problems(res) : QStringList()) {
        out << "Warning: " << p << "\n";
    }
    if (!res.screen.isNull()) {
        out << "Note: The code drew on a display with " << res.screen.width() << "x" << res.screen.height() << " pixels\n";
    }
    if (!res.ended) {
        out << "Note: Stopped after " << scenario["seconds"].toDouble() << " seconds\n";
    }
    if (res.incomplete) {
        out << "Note: The code uses functions that the simulation does not have, so a device can give another result\n";
    }
    return res.ran && res.errors.isEmpty() ? 0 : 1;
}

} // namespace

int LispCli::run(int argc, char **argv, const QString &checkPath, const QString &docNames, const QString &runCode)
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    QTextStream out(stdout);
    if (!checkPath.isEmpty()) {
        return check(checkPath, out);
    }
    return docNames.isEmpty() ? simulate(runCode, app, out) : doc(docNames, out);
}
