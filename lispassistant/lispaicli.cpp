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

#include "lispaicli.h"
#include "lispaiconversation.h"
#include "lispindex.h"
#include "lisptrial.h"
#include "pages/pagelisp.h"
#include "utility.h"
#include <QApplication>
#include <QTextStream>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QElapsedTimer>
#include <QTimer>
#include <QFile>
#include <QFileInfo>
#include <QDebug>

int LispAiCli::run(int argc, char **argv, const QString &lispAiCheckPath, const QString &lispAiPromptArgs,
                   const QString &lispAiSearchQuery, const QString &lispAiRunArgs)
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication appTmp(argc, argv);
    QTextStream out(stdout);
    QString platform = qEnvironmentVariable("LISPAI_PLATFORM");
    QString firmware = qEnvironmentVariable("LISPAI_FIRMWARE");

    if (!lispAiSearchQuery.isEmpty()) {
        auto &index = LispIndex::instance();
        out << index.size() << " pieces\n";
        const QStringList kinds = {"function", "section", "example", "glossary"};
        for (int k = 0; k < kinds.size(); k++) {
            for (const auto &h: index.search(lispAiSearchQuery, {LispIndex::Kind(k)}, 6, platform, firmware,
                                              qEnvironmentVariable("LISPAI_HARDWARE"))) {
                out << kinds.at(k) << "\t" << QString::number(h.score, 'f', 2) << "\t" << h.chunk->source
                    << "\t" << h.chunk->name << "\n";
            }
        }
        return 0;
    }

    if (!lispAiCheckPath.isEmpty()) {
        // The platform and firmware of the target can follow the path, as in file.lisp:ESC:6.05
        auto p = lispAiCheckPath.split(":");
        QFile f(p.value(0));
        if (!f.open(QIODevice::ReadOnly)) {
            qCritical() << "Could not open" << p.value(0);
            return 1;
        }

        bool error = false;
        QString code = QString::fromUtf8(f.readAll());

        // file.lisp::trial or file.lisp:scenario.json:trial prints what the code does when it runs. The task can
        // follow, as in file.lisp::trial:hillhold.
        if (p.value(2) == "trial") {
            QFile fs(p.value(1));
            QJsonObject scenario = fs.open(QIODevice::ReadOnly) ?
                        QJsonDocument::fromJson(fs.readAll()).object() : LispTrial::defaultScenario(code, p.value(3));
            LispTrial trial;
            LispTrial::Result r;
            QObject::connect(&trial, &LispTrial::finished, [&](LispTrial::Result res) {
                r = res;
                appTmp.quit();
            });
            if (!trial.start(code, scenario)) {
                return 1;
            }
            appTmp.exec();
            out << QJsonDocument(QJsonObject({{"events", r.events}, {"errors", QJsonArray::fromStringList(r.errors)},
                                              {"problems", QJsonArray::fromStringList(LispTrial::problems(r, p.value(3)))},
                                              {"incomplete", r.incomplete}, {"at_rest", r.drivesAtRest}, {"ran", r.ran}})).toJson(QJsonDocument::Compact);
            return 0;
        }

        // file.lisp::apply:code.lisp prints the file with the code at the place that is marked in it
        if (p.value(2) == "apply") {
            QFile c(p.value(3));
            if (!c.open(QIODevice::ReadOnly)) {
                qCritical() << "Could not open" << p.value(3);
                return 1;
            }
            QString where;
            auto edit = LispAiEdit::fromMarked(code);
            out << edit.applied(edit.parts(QString::fromUtf8(c.readAll()), &where));
            qDebug().noquote() << where;
            return 0;
        }

        // file.lisp::fix prints the code with its brackets and function bodies fixed instead
        if (p.value(2) == "fix") {
            QString fixed = LispAiFix::fixBrackets(code);
            fixed = LispAiFix::fixCalls(LispAiFix::fixNames(LispAiFix::fixBodies(fixed), platform, firmware), QString());
            out << fixed;
            return fixed.isEmpty() ? 1 : 0;
        }

        // answer.txt::c prints the LispBM of an answer with code in C, as it is made for the request in the file
        // that can follow
        if (p.value(2) == "c") {
            QFile r(p.value(3));
            QString reason;
            QStringList params;
            const QString name = LispAiFix::requestedFunction(r.open(QIODevice::ReadOnly) ?
                                                                    QString::fromUtf8(r.readAll()) : QString(),
                                                                QString(), &params);
            out << LispAiFix::translateC(code, name, params, &reason);
            if (!reason.isEmpty()) {
                qCritical().noquote() << reason;
            }
            return reason.isEmpty() ? 0 : 1;
        }

        // As in the editor
        const auto program = LispCheck::program(code, p.value(0), PageLisp::recentFiles());
        const QString target = p.value(1).isEmpty() ? program.platform : p.value(1);
        for (const auto &i: program.issues + LispCheck::check(code, program.code, target, p.value(2))) {
            out << i.line << "\t" << (i.error ? "error" : "warning") << "\t" << i.text << "\n";
            error = error || i.error;
        }
        return error ? 1 : 0;
    }

    auto p = (lispAiRunArgs.isEmpty() ? lispAiPromptArgs : lispAiRunArgs).split(":");
    auto readFile = [](const QString &path) {
        QFile f(path);
        return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
    };

    if (!lispAiRunArgs.isEmpty() && p.value(0) == "raw") {
        // raw:requestFile:systemFile sends only those two to the model, for trying another way to ask it
        LlmClient client;
        QString text;
        QObject::connect(&client, &LlmClient::finished, [&](QString answer, QString error) {
            text = answer;
            if (!error.isEmpty()) {
                qCritical().noquote() << error;
            }
            appTmp.quit();
        });
        client.chat(QJsonArray({QJsonObject({{"role", "system"}, {"content", readFile(p.value(2))}}),
                                QJsonObject({{"role", "user"}, {"content", readFile(p.value(1))}})}));
        appTmp.exec();
        out << QJsonDocument(QJsonObject({{"text", text}})).toJson();
        return text.isEmpty() ? 1 : 0;
    }

    if (!lispAiRunArgs.isEmpty()) {
        // A whole conversation with the server of the settings or of LISPAI_URL, for evaluating models
        const LispAiTask task = LispAiPrompt::task(p.value(0));
        if (task.id.isEmpty()) {
            qCritical() << "Unknown task" << p.value(0);
            return 1;
        }

        // The request file can hold a conversation, with each further request below a line that starts with ---.
        // After the dashes can be what the user did before that request: insert for the Insert button, which
        // puts the code of the last answer in the file and selects it, or the path of the file as it is then,
        // with the place marked. retry asks the request before again, with the text below it as what the user
        // says is wrong with the answer.
        QStringList requests = {QString()};
        QStringList steps = {QString()};
        for (const auto &line: readFile(p.value(1)).split('\n')) {
            if (line.startsWith("---")) {
                requests.append(QString());
                steps.append(line.mid(3).trimmed());
            } else {
                requests.last() += line + "\n";
            }
        }
        int requestNow = 0;
        QJsonArray answers;

        QString request = requests.first().trimmed();
        QString code = readFile(p.value(2));
        // The file in the editor and the place in it
        LispAiEdit here = LispAiEdit::fromMarked(code);
        const QString dir = QFileInfo(p.value(2)).absolutePath();
        QString target;
        const auto program = LispCheck::program(here.file, p.value(2), PageLisp::recentFiles());
        if (platform.isEmpty()) {
            platform = program.platform;
            target = LispAiPrompt::namedTarget(platform);
        } else {
            // As the panel names the controller that is connected, such as hardware Minim
            const QString hardware = qEnvironmentVariable("LISPAI_HARDWARE");
            target = (platform == "ESC" ? QString("VESC motor controller (ESC)") : "VESC " + platform) +
                     (hardware.isEmpty() ? QString() : ", hardware " + hardware) +
                     (firmware.isEmpty() ? QString() : ", firmware " + firmware);
        }

        LispAiConversation conv;
        QJsonArray turns;
        QJsonObject result;
        int exitCode = 1;
        QElapsedTimer timer;
        timer.start();

        QObject::connect(&conv, &LispAiConversation::status, [](QString s) { qDebug().noquote() << s; });
        QObject::connect(&conv, &LispAiConversation::answered,
                         [&](LispAiConversation::Answer a) {
            const auto &issues = a.issues;
            const QString &c = a.code;
            QJsonArray is;
            int errors = 0;
            int warnings = 0;
            for (const auto &i: issues) {
                is.append(QJsonObject({{"line", i.line}, {"error", i.error}, {"text", i.text}}));
                (i.error ? errors : warnings)++;
            }
            turns.append(QJsonObject({{"text", a.text}, {"code", c}, {"issues", is}, {"tried", a.tried},
                                      {"from_c", a.fromC}, {"replaced", a.replaced}, {"c", a.c}}));
            if (!a.fixing) {
                here.without = a.without;
                result["final_code"] = c;
                result["errors"] = errors;
                result["warnings"] = warnings;
                result["fix_attempts"] = a.attempt;
                result["tried"] = a.tried;
                result["final_file"] = a.file;
                result["where"] = a.where;
                exitCode = (errors == 0 && (!c.isEmpty() || !task.writesCode)) ? 0 : 1;
                // inserted is the file after the Insert button
                answers.append(QJsonObject({{"request", requests.at(requestNow).trimmed()}, {"text", a.text},
                                            {"code", c}, {"file", a.file}, {"where", a.where}, {"errors", errors},
                                            {"issues", is}, {"fix_attempts", a.attempt}, {"tried", a.tried},
                                            {"inserted", c.isEmpty() ? QString() : here.applied(here.parts(c))}}));
                requestNow++;
                if (requestNow >= requests.size()) {
                    appTmp.quit();
                    return;
                }

                const QString step = steps.at(requestNow);
                if (step == "retry") {
                    conv.retry(requests.at(requestNow).trimmed());
                    return;
                }
                if (step == "insert" && !c.isEmpty()) {
                    // As the panel does it, with the largest part of the new code selected
                    const auto parts = here.parts(c);
                    int from = 0;
                    int to = 0;
                    int moved = 0;
                    for (const auto &part: parts) {
                        if (part.text.size() > to - from) {
                            from = part.from + moved;
                            to = from + part.text.size();
                        }
                        moved += part.text.size() - (part.to - part.from);
                    }
                    here = LispAiEdit(here.applied(parts), from, to);
                } else if (step != "insert" && !step.isEmpty()) {
                    here = LispAiEdit::fromMarked(readFile(step));
                }
                conv.followUp(requests.at(requestNow).trimmed(), here,
                              program.extensions + LispCheck::importedCode(here.file, dir));
            }
        });
        QObject::connect(&conv, &LispAiConversation::failed, [&](QString text, QString error) {
            turns.append(QJsonObject({{"text", text}}));
            result["error"] = error;
            exitCode = 1;
            appTmp.quit();
        });

        // The file to explain, or the one that the code goes in, with the place marked
        LispAiEdit edit = here;
        if (!edit.hasSelection() && task.usesCode) {
            edit = LispAiEdit();
            code = here.file;
        } else {
            code.clear();
        }
        conv.start(task, request, code, edit, program.extensions + LispCheck::importedCode(code + edit.file, dir),
                   target, platform, firmware);
        appTmp.exec();

        result["task"] = task.id;
        result["request"] = request;
        result["answers"] = answers;
        result["turns"] = turns;
        result["seconds"] = timer.elapsed() / 1000.0;
        out << QJsonDocument(result).toJson();
        return exitCode;
    }

    for (const auto &task: LispAiPrompt::tasks()) {
        if (task.id == p.value(0)) {
            QStringList docs;
            QString code = readFile(p.value(2));
            LispAiEdit edit = LispAiEdit::fromMarked(code);
            if (!edit.hasSelection() && task.usesCode) {
                edit = LispAiEdit();
            } else {
                code.clear();
            }
            QString request = readFile(p.value(1));
            auto t = LispAiPrompt::taskFor(task, request, edit);
            qDebug() << "Task:" << t.id;
            const QString hardware = qEnvironmentVariable("LISPAI_HARDWARE");
            QString target = hardware.isEmpty() ? QString() : "hardware " + hardware;
            if (platform.isEmpty()) {
                platform = LispAiPrompt::namedPlatform(request);
                if (platform.isEmpty()) {
                    platform = LispCheck::program(code + edit.file, p.value(2), PageLisp::recentFiles()).platform;
                }
                target += LispAiPrompt::namedTarget(platform);
            }
            bool inC = LispAiConversation::cPrograms() &&
                    LispAiPrompt::asksForCProgram(t, request, code, edit);
            QString user = LispAiPrompt::userMessage(t, request, code, edit, target, platform, firmware,
                                                     LispAiConversation::budget(), &docs,
                                                     LispCheck::importedCode(code + edit.file,
                                                         QFileInfo(p.value(2)).absolutePath()), QString(), &inC);
            const QString system = inC ? LispAiPrompt::cProgramSystemPrompt() :
                                         LispAiPrompt::systemPrompt(edit.isInside() && task.writesCode,
                                                                    !task.writesCode);
            QJsonArray messages = {QJsonObject({{"role", "system"}, {"content", system}}),
                                   QJsonObject({{"role", "user"}, {"content", user}})};
            out << QJsonDocument(messages).toJson();
            if (LispAiConversation::cFunctions() && LispAiPrompt::asksForFunction(t, request, edit)) {
                // What follows when the answer to the messages above only calculates
                QStringList params;
                const QString name = LispAiFix::requestedFunction(request, QString(), &params);
                qDebug().noquote() << "Asked for in C too:" << LispAiPrompt::cSystemPrompt() << "\n" <<
                                      LispAiPrompt::cMessage(request, name, params);
            }
            qDebug() << "Reference:" << docs.join(", ");
            return 0;
        }
    }

    qCritical() << "Unknown task" << p.value(0);
    return 1;
}
