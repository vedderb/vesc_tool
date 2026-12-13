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
#include "ctolisp.h"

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

    bool isDirty = false;

    static QWidget *fileButtons(QTabWidget *tabs, QWidget *first);

public slots:
    void openFile();
    void save();
    void saveAs();
    void reload();

protected:
    void keyPressEvent(QKeyEvent *event);
    bool eventFilter(QObject *obj, QEvent *event) override;

signals:
    void fileOpened(QString fileName);
    void openInNewTab(QString fileName);
    void fileSaved(QString fileName);
    void fileNameChanged(QString newName);
    void gotoDefinitionInFile(QString fileName, QString symbol);
    void navigatedFrom(int position);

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
    bool mCompileLisp = true;
    QList<LispDoc> mFileDefinitions;
    QList<LispDoc> mLocalDefinitions;
    QList<CToLisp::Block> mCBlocks;
    QLabel *mCPopup = nullptr;
    QTimer mCPopupTimer;
    QString mCPopupLisp;

    QStringList importedLispFiles();
    QString localScopeCode(int *start);
    void updateBytecodeMarkers();
    void showCBlockLisp(const QString &lisp);
    int cBlockAt(const QPoint &pos);

};

#endif // QMLEDITOR_H
