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

#ifndef LLMSETTINGS_H
#define LLMSETTINGS_H

#include <QCoreApplication>
#include <QGridLayout>
#include <QVariant>

class QCheckBox;
class QGroupBox;
class QSpinBox;

// The settings of the language model in the preferences, other than which model is used, see LlmModels. They are stored when
// they are changed.
class LlmSettings
{
    Q_DECLARE_TR_FUNCTIONS(LlmSettings)

public:
    // The page of the Lisp Assistant
    static QWidget *newAssistantPage();
    // For the page with the feedback: if a log is kept, and the files of it
    static QGroupBox *newLogGroup();

    // Only what differs is stored, so that the defaults can change and an empty choice stays one. Returns true if it did.
    static bool store(const QString &key, const QVariant &value, const QVariant &def = QString());
    static QCheckBox *newCheckBox(const QString &key, bool def, const QString &text);
    static QSpinBox *newSpinBox(const QString &key, int def, int min, int max, const QString &suffix = QString());

    // A group as those on the other pages. A row has a control, or a name and a control, and below it what it does.
    static QGridLayout *newGroup(const QString &title, QGroupBox **group);
    static void addRow(QGridLayout *layout, QWidget *left, QWidget *right, const QString &hint);
};

#endif // LLMSETTINGS_H
