/*
    Copyright 2021 Benjamin Vedder	benjamin@vedder.se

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

#ifndef PAGESCRIPTING_H
#define PAGESCRIPTING_H

#include <QWidget>
#include <QDebug>

#include "vescinterface.h"
#include "mobile/qmlui.h"
#include "widgets/scripteditor.h"
#include "utility.h"
#include "codeloader.h"

class QQmlContext;

namespace Ui {
class PageScripting;
}

class PageScripting : public QWidget
{
    Q_OBJECT

public:
    explicit PageScripting(QWidget *parent = nullptr);
    ~PageScripting();

    void saveStateToSettings();
    VescInterface *vesc() const;
    void setVesc(VescInterface *vesc);
    void reloadParams();
    void loadExamples();
    bool hasUnsavedTabs();
    bool openFileTab(QString fileName);

signals:
    void reloadQml(QString str, QString fileUrl);

public slots:
    void debugMsgRx(QtMsgType type, const QString msg);

private slots:
    void on_runButton_clicked();
    void on_stopButton_clicked();
    void on_reloadAndRunButton_clicked();
    void on_runWindowButton_clicked();
    void on_fullscreenButton_clicked();
    void on_openRecentButton_clicked();
    void on_recentList_doubleClicked();
    void on_removeSelectedButton_clicked();
    void on_clearRecentButton_clicked();
    void on_openExampleButton_clicked();
    void on_helpButton_clicked();
    void on_exportCArrayHwButton_clicked();
    void on_exportCArrayAppButton_clicked();
    void on_openQmluiHwButton_clicked();
    void on_openQmluiAppButton_clicked();
    void on_uploadButton_clicked();
    void on_eraseOnlyButton_clicked();
    void on_calcSizeButton_clicked();
    void on_recentFilterEdit_textChanged(const QString &arg1);

private:
    Ui::PageScripting *ui;
    VescInterface *mVesc;
    QmlUi mQmlUi;
    QStringList mRecentFiles;
    Utility mUtil;
    QQmlContext *mQmlContext = nullptr;
    CodeLoader mLoader;

    void updateRecentList();
    void makeEditorConnections(ScriptEditor *editor);
    void createEditorTab(QString fileName, QString content);
    void openDeviceQml(QString tabName, QString uiName, QString url);
    void removeEditor(ScriptEditor *editor);
    void setEditorDirty(ScriptEditor *editor);
    void setEditorClean(ScriptEditor *editor);
    QString qmlToRun(bool prependImports = true);
    QString qmlFileUrl();
    bool exportCArray(QString name);
    bool eraseQml(int size, bool reload = true);
    void openExample(const QString &path);
    void openRecentList();

};

#endif // PAGESCRIPTING_H
