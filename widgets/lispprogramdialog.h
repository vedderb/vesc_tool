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

#ifndef LISPPROGRAMDIALOG_H
#define LISPPROGRAMDIALOG_H

#include <QDialog>
#include <QLabel>
#include <QPointer>
#include <QTabWidget>
#include <QTimer>
#include "codeloader.h"
#include "llm/llmspelling.h"
#include "scripteditor.h"

class LispRowView;

// What is wrong in the files of a LispBM program, what its functions compile to, and the spelling in its comments
class LispProgramDialog : public QDialog
{
    Q_OBJECT

public:
    LispProgramDialog(ScriptEditor *editor, CodeLoader *loader, QWidget *parent);

signals:
    // A line of the tab that the dialog is about, or of a file when editor is empty
    void lineTriggered(ScriptEditor *editor, QString fileName, int line);

private:
    QPointer<ScriptEditor> mEditor;
    CodeLoader *mLoader;
    QTabWidget *mTabs;
    QLabel *mProblemInfo;
    LispRowView *mProblems;
    QLabel *mBytecodeInfo;
    LispRowView *mBytecode;
    bool mBytecodeDone = false;
    QLabel *mSpellingInfo = nullptr; // Only when the spelling check is on
    LispRowView *mSpellings = nullptr;
    bool mSpellingDone = false;

    // The files are checked one by one, so that a large program does not block the window
    struct Check;
    QSharedPointer<Check> mCheck;
    QTimer mCheckTimer;

    LlmSpelling mSpelling;

    void refresh();
    void checkNext();
    void showBytecode();
    void checkSpelling();
    void spellingAnswered(const QVector<LlmSpelling::Suggestion> &found);
    void spellingDone(LlmSpelling::Result result, const QString &error);
    QString codeOf(int file) const;
    QString nameOf(int file) const;
};

#endif // LISPPROGRAMDIALOG_H
