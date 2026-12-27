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

#ifndef HELPREPORT_H
#define HELPREPORT_H

#include <QDialog>
#include <QJsonObject>

class QLabel;
class QPlainTextEdit;
class QPushButton;
class QRadioButton;

// Asks for feedback on a text of the help: what is wrong or could be better, and what it should say. Or for what the
// user did not find in the help, or a feature that VESC Tool or the firmware should have. That is kept on this
// computer, see LlmHelpLog, until the user exports it.
class HelpReport : public QDialog
{
    Q_OBJECT

public:
    // report has what is known already: the page with its title, place and link, the selected text, and for an answer
    // of the language model the question and the answer. With missing, which can be empty, it is about something that
    // was not found, and has what was searched for.
    explicit HelpReport(const QJsonObject &report, QWidget *parent = nullptr);
    void reject() override;

private:
    QJsonObject mReport;
    QPlainTextEdit *mIncorrect;
    QPlainTextEdit *mCorrect;
    // Only for what was not found
    QRadioButton *mFeature = nullptr;
    QLabel *mStatus;
    // Asks for the text, and is hidden once it is saved
    QWidget *mForm;
    QPushButton *mSave;
    QPushButton *mCancel;
    QPushButton *mExport;
    bool mSaved = false;

    QString written() const;
    void save();
};

#endif // HELPREPORT_H
