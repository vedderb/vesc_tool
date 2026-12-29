/*
    Copyright 2021 - 2022 Benjamin Vedder	benjamin@vedder.se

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

#ifndef QMLEDITOR_H
#define QMLEDITOR_H

#include <QWidget>
#include <QTabWidget>
#include <QCodeEditor>
#include <QFileSystemWatcher>
#include <QTimer>
#include <QLabel>
#include <QLispCompleter>
#include <QToolButton>
#include <functional>
#include "ctolisp.h"
#include "lisptools/lispcheck.h"
#include "lisptools/lisppart.h"

class SpellCheck;

namespace Ui {
class ScriptEditor;
}

class ScriptEditor : public QWidget
{
    Q_OBJECT

public:
    explicit ScriptEditor(QWidget *parent = nullptr);
    ~ScriptEditor();

    QCodeEditor *codeEditor();
    QString fileNow();
    void setFileNow(QString fileName);
    void setModeQml();
    void setModeLisp();
    void reloadLispDocs();
    QString contentAsText();
    bool hasUnsavedContent();
    bool gotoDefinition(QString symbol);
    void jumpTo(int start, int end);
    // ESC or Express and the firmware version for the check of the code, empty without a connected device. simulated is
    // the name of the simulated display when the Upload button is set to one, which is then what the code is checked for.
    void setLispTarget(const QString &platform, const QString &firmware, const QString &simulated);
    // The simulated display that Upload is set to, or nothing
    QString simulated() const { return mSimulated; }
    QString lispFirmware() const { return mFirmware; }
    // The other files that are open or were opened before, among which the check looks for the programs of this one
    void setOtherFiles(std::function<QStringList()> files) { mOtherFiles = files; }
    // The programs that code in a file is part of, and what the check finds in it, for the device of this editor
    LispCheck::Program program(const QString &code, const QString &fileName);
    QList<LispCheck::Issue> issues(const QString &code, const LispCheck::Program &program);
    // The folder that the imports are relative to
    QString importDir();

    bool isDirty = false;

    static QWidget *fileButtons(QTabWidget *tabs, QWidget *first);

public slots:
    void openFile();
    void save();
    void saveAs();
    void reload();

protected:
    void keyPressEvent(QKeyEvent *event);
    void showEvent(QShowEvent *event) override;
    bool eventFilter(QObject *obj, QEvent *event) override;

signals:
    void fileOpened(QString fileName);
    void openInNewTab(QString fileName);
    void fileSaved(QString fileName);
    void fileNameChanged(QString newName);
    void gotoDefinitionInFile(QString fileName, QString symbol);
    void navigatedFrom(int position);
    void runPartTriggered(const LispPart &part);

private slots:
    void on_searchEdit_textChanged(const QString &arg1);
    void on_searchPrevButton_clicked();
    void on_searchNextButton_clicked();
    void on_replaceThisButton_clicked();
    void on_replaceAllButton_clicked();
    void on_searchHideButton_clicked();
    void on_searchCaseSensitiveBox_toggled(bool checked);
    void on_searchEdit_returnPressed();
    void on_fileChangeIgnoreButton_clicked();
    void on_fileChangedReloadButton_clicked();

private:
    Ui::ScriptEditor *ui;
    bool mIsModeLisp;
    QFileSystemWatcher mFsWatcher;
    QTimer mDefinitionTimer;
    QTimer mCompileLispTimer;
    QString mMarkerSettings;
    QString mPlatform;
    QString mFirmware;
    QString mSimulated;
    std::function<QStringList()> mOtherFiles;
    LispCheck::Program mProgram; // Of the code when the typing stopped the last time
    QList<QTextEdit::ExtraSelection> mMarkers;
    QToolButton *mRunButton = nullptr;
    QTimer mRunTimer;
    LispPart mRunPart;
    QList<LispDoc> mFileDefinitions;
    QList<LispDoc> mLocalDefinitions;
    QList<CToLisp::Block> mCBlocks;
    QLabel *mCPopup = nullptr;
    QTimer mCPopupTimer;
    QString mCPopupLisp;
    SpellCheck *mSpellCheck;

    QString localScopeCode(int *start);
    static QString markerSettings();
    void updateMarkers();
    void addMarkers(const QList<LispCheck::Issue> &issues);
    void showMarkers();
    void updateRunButton();
    void placeRunButton();
    void showCBlockLisp(const QString &lisp);
    int cBlockAt(const QPoint &pos);

};

#endif // QMLEDITOR_H
