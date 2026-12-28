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

#ifndef LLMLOG_H
#define LLMLOG_H

#include <QJsonObject>
#include <QString>
#include <QStringList>

// Files with what the language model is asked and what it answers, for finding out why an answer was not good. They are
// only written when the setting lispAi/log is on. LISPAI_LOG names one file in place of those of HelpLog, or turns the log
// off when it is empty. The kinds of the lines are: request is what the user asked, model is one request to the model with
// all its messages and what came back, answer is what the user got with the result of the check and the trial run, inLisp
// is that a program in C could not be used and is asked for in LispBM, and failed is an error in place of an answer. For
// those of the help see HelpLog. The messages have the code of the user in them, and never the key of the server.
class LlmLog
{
public:
    // What the Lisp Assistant asks, and the questions to the help. Only the file of LISPAI_LOG has both.
    enum Type { Code, Help };

    static bool enabled();
    static void setEnabled(bool on);
    // For a run that only LISPAI_LOG turns the log on for, as the options that scripts use are not what the user asked
    static void ignoreSetting();
    static void add(const QString &kind, QJsonObject entry, Type type = Code);
    // The names of all files, and of those of a type, with the oldest first
    static QStringList files();
    static QStringList files(Type type);
    // Writes them to a zip file. Returns false when that failed.
    static bool exportZip(const QString &path, const QStringList &names);

private:
    static bool mIgnoreSetting;
};

#endif // LLMLOG_H
