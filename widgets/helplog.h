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

#ifndef HELPLOG_H
#define HELPLOG_H

#include <QJsonObject>
#include <QString>
#include <QStringList>

class QWidget;

// The feedback of the user on the help, which is kept on this computer until the user exports it. It shows what people
// look for, in their own words, and what the documentation does not answer yet or has wrong. The questions that a
// language model answered from the help are in the same files when their log is on, see LlmLog.
//
// Each run of VESC Tool that writes something has a file of its own in a folder of the data of VESC Tool. Each line of it
// is a JSON object with the time and a kind. An entry of the kind report is about anything in the help, about something
// that is not in it, or a feature request. The kind question has a question with what was found for it and the answer, and
// the kind feedback says if the user got an answer, with the ID of the question.
class HelpLog
{
public:
    // The end of the names of the files. Those with other ends in the folder are not of the help.
    static const QString ending;

    // The folder of the files. The oldest are removed when it has more than 200 MB.
    static QString dir();
    // The names of the files with an end, with the oldest first
    static QStringList files(const QString &ending);
    // The file of this run with an end, which starts a new one at 20 MB
    static QString file(const QString &ending);
    // Of files with these names together, in bytes
    static qint64 size(const QStringList &names);
    static void remove(const QStringList &names);
    // Adds a line to a file. Returns false when that failed.
    static bool write(const QString &path, const QString &kind, QJsonObject entry);
    static QString version();

    static bool addReport(QJsonObject report);
    static void count(int *questions, int *reports);
    // Writes all reports, and all questions with their answers, to a text file that is easy to read, as it is for sending
    // to someone. Without any no file is written.
    static bool exportText(const QString &path);
    // The same with a dialog for the name of the file. Returns false when it failed, and message is what to tell the user,
    // or nothing when it was canceled.
    static bool exportText(QWidget *parent, QString *message);
    // Asks for the name of a file to export to, with the date in it
    static QString askForFile(QWidget *parent, const QString &title, const QString &name, const QString &ending,
                              const QString &filter);
};

#endif // HELPLOG_H
