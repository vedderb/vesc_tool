/*
    Copyright 2022 Benjamin Vedder	benjamin@vedder.se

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

#ifndef PAGELISP_H
#define PAGELISP_H

#include <QWidget>
#include <QPointer>
#include "vescinterface.h"
#include "widgets/scripteditor.h"
#include "widgets/unsavedcode.h"
#include "codeloader.h"
#include "lisptools/lisptrial.h"

namespace Ui {
class PageLisp;
}

class LispServerPort;

class PageLisp : public QWidget
{
    Q_OBJECT

public:
    explicit PageLisp(QWidget *parent = nullptr);
    ~PageLisp();

    void saveStateToSettings();
    VescInterface *vesc() const;
    void setVesc(VescInterface *vesc);
    void reloadParams();
    void loadExamples();
    bool hasUnsavedTabs();
    void disablePolling();
    bool openFileTab(QString fileName);
    bool openUnsavedCode();
    // Turns the language server for other editors on or off as it is set in the preferences. tell is for when that was
    // just changed, so that it matters if it does not work.
    void updateLispServer(bool tell);
    ScriptEditor *currentEditor();
    // In a new tab, with the indentation of the editor
    void openCode(const QString &code);
    void closeAssistant();
    void openDash(int type); // The window of a simulated display, which starts with what it has stored
    // The files that were opened in the page before and that still exist, the last one first
    static QStringList recentFiles();

private slots:
    void on_openRecentButton_clicked();
    void on_removeSelectedButton_clicked();
    void on_clearRecentButton_clicked();
    void on_recentList_doubleClicked();
    void on_openExampleButton_clicked();
    void on_runButton_clicked();
    void on_stopButton_clicked();
    void on_uploadButton_clicked();
    void on_readExistingButton_clicked();
    void on_eraseButton_clicked();
    void on_rescaleButton_clicked();
    void on_helpButton_clicked();
    void on_docButton_clicked();
    void on_replEdit_returnPressed();
    void on_replHelpButton_clicked();
    void on_streamButton_clicked();
    void on_recentFilterEdit_textChanged(const QString &arg1);
    void on_infoButton_clicked();
    void on_checkButton_clicked();

private:
    Ui::PageLisp *ui;
    VescInterface *mVesc;
    QStringList mRecentFiles;
    QString mDirNow;
    QTimer mPollTimer;
    QMap<QString, QVector<QPair<qint64, double> > > mBindingData;
    CodeLoader mLoader;
    LispTrial *mSimulation;
    UnsavedCode *mUnsavedCode;
    LispServerPort *mLispServer;
    int mUploadDash = -1; // The simulated display that the Upload button runs the code on, -1 for the connected device
    QWidget *mAssistant = nullptr; // Made when it is opened for the first time

    typedef QList<QPair<QPointer<ScriptEditor>, int> > NavHistory;
    NavHistory mNavBack;
    NavHistory mNavForward;

    void updateRecentList();
    void makeEditorConnections(ScriptEditor *editor);
    void createEditorTab(QString fileName, QString content);
    void showLine(ScriptEditor *editor, QString fileName, int line);
    void removeEditor(ScriptEditor *editor);
    void setEditorDirty(ScriptEditor * editor);
    void setEditorClean(ScriptEditor * editor);
    void openExample(const QString &path);
    void openRecentList();
    void showAssistant(bool show);
    bool eraseCode(int size);
    void navigate(NavHistory &from, NavHistory &to);
    void updateTarget(ScriptEditor *editor);
    void simulate(const QString &expression, int setupEnd);
    void showSimulated(const LispTrial::Result &res);
    void printNote(const QString &text);
    void createUploadMenu();
    void setUploadDash(int dash);
    void runOnDash();
    void dashPrint(int canId, const QString &str);
    ScriptEditor *editorOf(const QString &fileName);
    QByteArray packCode(ScriptEditor *editor, bool reduce);
    QByteArray uploadCode(bool compile);
    void setRunning(bool running);
    void evalCode(const QString &code, bool program);
    VirtualVesc *runningDash();
    void updateReplPrompt();

};

#endif // PAGELISP_H
