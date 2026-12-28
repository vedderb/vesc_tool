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

#include "helplog.h"
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QStandardPaths>
#include <QVector>

const QString HelpLog::ending = "_help.jsonl";

QString HelpLog::dir()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/lispai_logs";
}

// Their names start with the time, so the oldest is first
QStringList HelpLog::files(const QString &ending)
{
    return QDir(dir()).entryList({"*" + ending}, QDir::Files, QDir::Name);
}

QString HelpLog::file(const QString &ending)
{
    static QHash<QString, QString> paths;
    QString &path = paths[ending];
    if (path.isEmpty() || QFileInfo(path).size() > 20 * 1024 * 1024) {
        path = dir() + "/" + QDateTime::currentDateTime().toString("yyyy-MM-dd_HH-mm-ss") + "_" +
               QString::number(QCoreApplication::applicationPid()) + ending;
        QFileInfoList all = QDir(dir()).entryInfoList({"*.jsonl"}, QDir::Files, QDir::Name);
        qint64 bytes = 0;
        for (const auto &f: std::as_const(all)) {
            bytes += f.size();
        }
        while (bytes > 200 * 1024 * 1024) {
            const QFileInfo oldest = all.takeFirst();
            bytes -= oldest.size();
            QFile::remove(oldest.filePath());
        }
    }
    return path;
}

qint64 HelpLog::size(const QStringList &names)
{
    qint64 res = 0;
    for (const auto &name: names) {
        res += QFileInfo(dir() + "/" + name).size();
    }
    return res;
}

void HelpLog::remove(const QStringList &names)
{
    for (const auto &name: names) {
        QFile::remove(dir() + "/" + name);
    }
}

bool HelpLog::write(const QString &path, const QString &kind, QJsonObject entry)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Append)) {
        return false;
    }
    entry.insert("time", QDateTime::currentDateTime().toString(Qt::ISODate));
    entry.insert("kind", kind);
    f.write(QJsonDocument(entry).toJson(QJsonDocument::Compact) + "\n");
    return f.flush();
}

QString HelpLog::version()
{
    return QString::number(VT_VERSION, 'f', 2);
}

// The entries of a kind, with the oldest first
static QVector<QJsonObject> entries(const QString &kind)
{
    QVector<QJsonObject> res;
    for (const auto &name: HelpLog::files(HelpLog::ending)) {
        QFile f(HelpLog::dir() + "/" + name);
        if (!f.open(QIODevice::ReadOnly)) {
            continue;
        }
        while (!f.atEnd()) {
            const QJsonObject entry = QJsonDocument::fromJson(f.readLine()).object();
            if (entry.value("kind").toString() == kind) {
                res.append(entry);
            }
        }
    }
    return res;
}

bool HelpLog::addReport(QJsonObject report)
{
    report.insert("version", version());
    return write(file(ending), "report", report);
}

void HelpLog::count(int *questions, int *reports)
{
    *questions = entries("question").size();
    *reports = entries("report").size();
}

// The parts that an entry has, each after its name
class EntryText
{
public:
    explicit EntryText(const QJsonObject &entry) : mEntry(entry) {}
    QString text;

    void start(const QString &mark)
    {
        const QString firmware = mEntry.value("firmware").toString();
        text += QString("\n%1\n%2, VESC Tool %3").arg(QString(80, '-'), mEntry.value("time").toString().replace('T', ' '),
                                                    mEntry.value("version").toString());
        text += (firmware.isEmpty() ? QString() : ", firmware " + firmware) + mark + "\n\n";
    }

    void add(const QString &name, const QString &value)
    {
        if (!value.trimmed().isEmpty()) {
            text += name + ": " + value.trimmed() + "\n";
        }
    }

    void add(const QString &name, const char *key) { add(name, mEntry.value(key).toString()); }

    void addPage(const QString &name)
    {
        const QJsonObject page = mEntry.value("page").toObject();
        const QString place = page.value("place").toString();
        add(name, page.value("title").toString() + (place.isEmpty() ? QString() : " (" + place + ")") + "  " +
                  page.value("link").toString());
    }

    void addFound()
    {
        const QJsonArray found = mEntry.value("found").toArray();
        text += found.isEmpty() ? "Found: nothing\n" : "Found:\n";
        for (int i = 0;i < found.size();i++) {
            const QJsonObject item = found.at(i).toObject();
            text += QString("  [%1] %2  %3\n").arg(i + 1).
                    arg(item.value("title").toString(), item.value("link").toString());
        }
    }

private:
    QJsonObject mEntry;
};

bool HelpLog::exportText(const QString &path)
{
    const auto questions = entries("question");
    const auto reports = entries("report");
    if (questions.isEmpty() && reports.isEmpty()) {
        return true;
    }

    // The last thing that the user said about an answer counts
    QHash<QString, bool> answered;
    for (const auto &f: entries("feedback")) {
        answered.insert(f.value("id").toString(), f.value("answered").toBool());
    }

    QString text;
    int missing = 0, features = 0;
    for (const auto &r: reports) {
        EntryText entry(r);
        if (r.contains("missing")) {
            const bool isFeature = r.value("feature").toBool();
            (isFeature ? features : missing)++;
            entry.start(isFeature ? ", FEATURE REQUEST" : ", NOT ANSWERED");
            entry.add(isFeature ? "Feature" : "Question", "missing");
            entry.add("Searched for", "words");
            if (r.contains("found")) {
                entry.addFound();
            }
            text += entry.text;
            continue;
        }
        entry.start(", FEEDBACK");
        entry.addPage("About");
        entry.add("Question", "question");
        entry.add("Selected text", "selected");
        entry.add("\nWhat is wrong or could be better", "incorrect");
        entry.add("\nWhat it should say", "correct");
        entry.add("\nText", "text");
        if (r.contains("answer")) {
            entry.add("\nAnswer", "answer");
            entry.text += "\n";
            entry.addFound();
        }
        text += entry.text;
    }

    int notAnswered = 0;
    for (const auto &q: questions) {
        const bool isAnswered = answered.value(q.value("id").toString(), true);
        notAnswered += isAnswered ? 0 : 1;
        EntryText entry(q);
        entry.start(isAnswered ? QString() : ", NOT ANSWERED");
        for (const auto &e: q.value("earlier").toArray()) {
            entry.add("Asked before", e.toString());
        }
        entry.add("Question", "question");
        entry.addPage("About the page");
        entry.add("Searched for", q.value("words").toString().simplified());
        entry.addFound();
        entry.add("\nAnswer", "answer");
        entry.add("\nError", "error");
        text += entry.text;
    }

    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        return false;
    }
    file.write(QString("The help of VESC Tool\nFeedback: %1\nFeature requests: %2\n"
                       "Questions: %3, marked as not answered: %4\n"
                       "The numbers in brackets in an answer are those of what was found.\n%5").
               arg(reports.size() - missing - features).arg(features).arg(questions.size() + missing).
               arg(notAnswered + missing).arg(text).toUtf8());
    return file.flush() && file.error() == QFile::NoError;
}

bool HelpLog::exportText(QWidget *parent, QString *message)
{
    int questions = 0, reports = 0;
    count(&questions, &reports);
    if (questions + reports == 0) {
        *message = QObject::tr("There is no feedback on the help yet");
        return false;
    }

    const QString path = askForFile(parent, questions > 0 ? QObject::tr("Export Help Questions and Feedback") :
                                                            QObject::tr("Export Feedback"),
                                    "vesc_tool_help", ".txt", QObject::tr("Text files (*.txt)"));
    if (path.isEmpty()) {
        return true;
    }
    const bool ok = exportText(path);
    *message = (ok ? QObject::tr("Exported to %1") : QObject::tr("Could not write %1")).arg(QDir::toNativeSeparators(path));
    return ok;
}

QString HelpLog::askForFile(QWidget *parent, const QString &title, const QString &name, const QString &ending,
                            const QString &filter)
{
    const QString file = name + "_" + QDate::currentDate().toString("yyyy-MM-dd") + ending;
    QString path = QFileDialog::getSaveFileName(parent, title,
            QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)).filePath(file), filter);
    if (!path.isEmpty() && !path.endsWith(ending, Qt::CaseInsensitive)) {
        path += ending;
    }
    return path;
}
