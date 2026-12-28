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

#include "llmsettings.h"
#include "llmlog.h"
#include "widgets/helplog.h"
#include "widgets/logfiles.h"
#include <QCheckBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QGroupBox>
#include <QLabel>
#include <QSettings>
#include <QSpinBox>
#include <QVBoxLayout>

// The width of the mark of a check box with its gap, for the text below it
static const int kIndent = 24;

bool LlmSettings::store(const QString &key, const QVariant &value, const QVariant &def)
{
    QSettings s;
    const bool differs = s.value(key, def).toString() != value.toString();
    if (differs) {
        s.setValue(key, value);
    }
    return differs;
}

QCheckBox *LlmSettings::newCheckBox(const QString &key, bool def, const QString &text)
{
    auto box = new QCheckBox(text);
    box->setChecked(QSettings().value(key, def).toBool());
    QObject::connect(box, &QCheckBox::toggled, box, [key, def](bool checked) { store(key, checked, def); });
    return box;
}

QSpinBox *LlmSettings::newSpinBox(const QString &key, int def, int min, int max, const QString &suffix)
{
    auto box = new QSpinBox;
    box->setRange(min, max);
    box->setSuffix(suffix);
    box->setValue(QSettings().value(key, def).toInt());
    QObject::connect(box, QOverload<int>::of(&QSpinBox::valueChanged), box, [key, def](int value) { store(key, value, def); });
    return box;
}

QGridLayout *LlmSettings::newGroup(const QString &title, QGroupBox **group)
{
    *group = new QGroupBox(title);
    auto layout = new QGridLayout(*group);
    layout->setVerticalSpacing(4);
    layout->setColumnStretch(0, 1);
    return layout;
}

void LlmSettings::addRow(QGridLayout *layout, QWidget *left, QWidget *right, const QString &hint)
{
    const int row = layout->rowCount();
    layout->addWidget(left, row, 0);
    if (right) {
        right->setMinimumWidth(120);
        layout->addWidget(right, row, 1);
    }
    auto label = new QLabel(hint);
    label->setWordWrap(true);
    label->setIndent(qobject_cast<QCheckBox*>(left) ? kIndent : 0);
    label->setProperty("hint", true);
    layout->addWidget(label, row + 1, 0, 1, 2);
}

QWidget *LlmSettings::newAssistantPage()
{
    auto temperature = new QDoubleSpinBox;
    temperature->setRange(0.0, 2.0);
    temperature->setSingleStep(0.1);
    temperature->setValue(QSettings().value("lispAi/temperature", 0.2).toDouble());
    QObject::connect(temperature, QOverload<double>::of(&QDoubleSpinBox::valueChanged), temperature, [](double value) {
        store("lispAi/temperature", value, 0.2);
    });
    auto reference = newSpinBox("lispAi/contextChars", 6000, 0, 100000, tr(" characters"));
    reference->setSingleStep(1000);

    QGroupBox *group;
    auto rows = newGroup(tr("Writing Code"), &group);
    addRow(rows, newCheckBox("lispAi/cFunctions", true, tr("Ask for Calculations in C Too")), nullptr,
           tr("Small models make fewer mistakes in C. VESC Tool translates a function that only calculates to LispBM and uses "
              "it in place of the first answer. That takes one more request."));
    addRow(rows, new QLabel(tr("Attempts to Fix Code")), newSpinBox("lispAi/fixAttempts", 2, 0, 5),
           tr("How many times the model is asked to fix code in which the check finds errors."));
    addRow(rows, new QLabel(tr("Reference in a Request")), reference,
           tr("How much documentation and example code goes with a request. More helps the model, but the answer starts later "
              "and a server needs a larger context."));
    addRow(rows, new QLabel(tr("Temperature")), temperature,
           tr("How much the code varies between answers to the same request. Low values are better for code."));

    auto page = new QWidget;
    auto layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(group);
    layout->addStretch();
    return page;
}

QGroupBox *LlmSettings::newLogGroup()
{
    auto keep = new QCheckBox(tr("Keep a Log"));
    keep->setChecked(LlmLog::enabled());
    // LISPAI_LOG decides for the run that has it
    keep->setEnabled(!qEnvironmentVariableIsSet("LISPAI_LOG"));
    QObject::connect(keep, &QCheckBox::toggled, keep, [](bool checked) { LlmLog::setEnabled(checked); });

    auto exportZip = [](const QString &title, const QString &name, const std::function<QStringList()> &files) {
        return [title, name, files](QWidget *parent, QString *message) {
            const QString path = HelpLog::askForFile(parent, title, name, ".zip", tr("Zip files (*.zip)"));
            if (path.isEmpty()) {
                return true;
            }
            const bool ok = LlmLog::exportZip(path, files());
            *message = (ok ? tr("Exported to %1") : tr("Could not write %1")).arg(QDir::toNativeSeparators(path));
            return ok;
        };
    };
    auto code = []() { return LlmLog::files(LlmLog::Code); };
    auto all = []() { return LlmLog::files(); };

    QGroupBox *group;
    auto rows = newGroup(tr("Log of the Language Model"), &group);
    addRow(rows, keep, nullptr,
           tr("For finding out why an answer was not good. The log has your requests and questions, the code and documentation "
              "that went with them, and the answers. The key of a server is never in it. The questions to the help are in the "
              "files of the help, and Code has what the Lisp Assistant was asked."));
    rows->addWidget(new LogFiles(tr("Code"), code, tr("Export as Zip..."),
                                 exportZip(tr("Export Code Questions"), "vesc_tool_code_questions", code)),
                    rows->rowCount(), 0, 1, 2);
    rows->addWidget(new LogFiles(tr("Code and help"), all, tr("Export as Zip..."),
                                 exportZip(tr("Export Log"), "vesc_tool_log", all)), rows->rowCount(), 0, 1, 2);
    return group;
}
