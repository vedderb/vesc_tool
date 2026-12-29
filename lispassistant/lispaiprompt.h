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

#ifndef LISPAIPROMPT_H
#define LISPAIPROMPT_H

#include "lispaiedit.h"
#include <QList>
#include <QString>
#include <QStringList>

struct LispAiTask
{
    QString id;
    // Those without a name are not in the panel, but are chosen from the request
    QString name;
    QString placeholder;
    QString instruction;
    QStringList symbols;
    QStringList sections;
    // The selection or file is put in the prompt
    bool usesCode = false;
    // The answer is code that is checked
    bool writesCode = true;
};

class LispAiPrompt
{
public:
    static QList<LispAiTask> tasks();
    static LispAiTask task(const QString &id);
    // The task with more specific help for a request to write code, such as for a plot, or the same task
    static LispAiTask taskFor(const LispAiTask &task, const QString &request, const LispAiEdit &edit);
    // edit is for a change of something in a file and explain for tasks that write no code
    static QString systemPrompt(bool edit = false, bool explain = false);
    // The first message of a conversation: the reference, the code and the request. context is other code that is in
    // scope, such as that of the imports. facts is what VESC Tool found in the file, as text that ends with an empty
    // line. inC is if the answer is to be a program in C, which gives the examples in C. It is set to false when
    // the request is about what only a controller has or about a library among the packages, as their documentation
    // has its examples in LispBM.
    static QString userMessage(const LispAiTask &task, const QString &request, const QString &code,
                               const LispAiEdit &edit, const QString &target, const QString &platform,
                               const QString &firmware, int budgetChars, QStringList *usedDocs = nullptr,
                               const QString &context = QString(), const QString &facts = QString(),
                               bool *inC = nullptr);
    // A later message of a conversation, with reference that the earlier ones did not have. target is only given when it
    // is another one than before.
    static QString followUpMessage(const LispAiTask &task, const QString &request, const LispAiEdit &edit, bool withFile,
                                   const QString &platform, const QString &firmware, int budgetChars,
                                   QStringList *usedDocs, const QString &context = QString(),
                                   const QString &facts = QString(), const QString &target = QString());
    // The platform that a request says the code is for, as in "on the ESP32" or with what only that has, such as a
    // display, or nothing. Not one that is only the other end of the CAN-bus. For when no device is connected.
    static QString namedPlatform(const QString &request);
    // The same for a later request that only says where the code runs, as "it runs on the ESP32". There the Express and a
    // display are often another device, such as in "the display listens to ID 5".
    static QString toldPlatform(const QString &request);
    // If a later request only tells something, as "the LED is on the rx pin" or "thanks, it works", and asks for nothing
    static bool onlyTells(const QString &request);
    // The numbers in such a request that the code does not have, as text for the facts of the message
    static QString toldNumbers(const QString &request, const QString &code);
    // If a request has the current in A that the motor should get, which is for set-current and not for set-current-rel
    static bool drivesAmps(const QString &request, const QString &platform);
    // If it has amounts in A for something, and none relative to the maximum
    static bool namesAmps(const QString &request);
    // If it is about the limit for the current, which leaves the throttle as it is, and not about a command
    static bool limitsAmps(const QString &request, const QString &platform);
    // If it sends values on the CAN-bus and does nothing with the motor
    static bool onlySends(const QString &request);
    // If the motor should get a duty cycle, and not when it is read or that of an output
    static bool setsDuty(const QString &request);
    // If it has the speed in RPM or ERPM that the motor should run at, which is for set-rpm
    static bool setsRpm(const QString &request, const QString &platform);
    // The CAN ID of another controller whose motor the request drives, which is for the functions with canset-
    static QString otherMotor(const QString &request, const QString &platform);
    // How much something may change per second, as in the request and as a number, which is 0.2 for 20 %
    static QVector<QPair<QString, double>> rates(const QString &request);
    // If it is about the first seconds after something that happens, and not after the start of the script
    static bool timesEvent(const QString &request);
    // The dash of VESC Labs that a text names, as 35b, 35s or 16, or nothing
    static QString dash(const QString &text);
    // The target for the prompt with what the display of it is like. withButtons is for a new program, which gets the
    // function for the buttons from LispAiFix::fixDash.
    static QString dashTarget(const QString &target, const QString &dash, bool withButtons);
    // The examples in a message for that display
    static QString forDash(QString message, const QString &dash);
    // What the prompt says about such a platform
    static QString namedTarget(const QString &platform);
    // The functions that code calls and that the request says to do without, as in "it does not have set-servo", or
    // that platform does not have
    static QStringList unwanted(const QString &request, const QString &code, const QString &platform = QString());
    // The outputs of the 39-pin connector that a request is about, as the numbers of their pins. have is all that can name
    // a controller with that connector.
    static QStringList outputs(const QString &request, const QString &have, const QString &platform);
    // If the request is for a new function that may only calculate with numbers and bytes. Small models write those
    // better in C, which VESC Tool translates to LispBM.
    static bool asksForFunction(const LispAiTask &task, const QString &request, const LispAiEdit &edit);
    // If the function of code that the request is for is one of the helper functions word for word
    static bool isHelper(const QString &code, const QString &request);
    // If the request is for a new program, which small models write better in C: VESC Tool translates the answer to
    // LispBM, which is what is checked, tried and shown. The first message then has its examples in C, and the system
    // prompt is the one for a program in C. Not a change of code that is there, a single function or a request that
    // is about what only LispBM has, such as lists.
    // When the program in C cannot be translated or still has errors after the repairs, the request is asked once
    // more in LispBM.
    static bool asksForCProgram(const LispAiTask &task, const QString &request, const QString &code,
                                const LispAiEdit &edit);
    static QString cProgramSystemPrompt();
    // The messages that ask for a single function in C, see asksForFunction
    static QString cSystemPrompt();
    static QString cMessage(const QString &request, const QString &name, const QStringList &params);
};

#endif // LISPAIPROMPT_H
