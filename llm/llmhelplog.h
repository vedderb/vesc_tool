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

#ifndef LLMHELPLOG_H
#define LLMHELPLOG_H

#include <QJsonObject>
#include <QString>

// The questions to the help in the log, and the feedback of the user on the help. They show what people look
// for, in their own words, and what the documentation does not answer yet or has wrong. Next to the requests to the
// model that belong to it, each question has an entry of the kind question with what was found for it and the answer.
// An entry of the kind feedback says if the user got an answer, with the ID of the question. An entry of the kind
// report is about anything in the help, about something that is not in it or a feature request, and is also kept when
// the log is off and without a language model.
class LlmHelpLog
{
public:
    // Returns the ID of the question, or nothing when there is no log
    static QString add(QJsonObject question);
    static void setAnswered(const QString &id, bool answered);
    // Returns false when it could not be written
    static bool addReport(QJsonObject report);

    static void count(int *questions, int *reports);
    // Writes all reports, and all questions with their answers, to a text file that is easy to read, as it is for
    // sending to someone. The requests to the model are not in it, and nothing of the Lisp Assistant. Without any no
    // file is written.
    static bool exportText(const QString &path);
};

#endif // LLMHELPLOG_H
