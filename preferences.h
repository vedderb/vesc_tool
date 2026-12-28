/*
    Copyright 2016 - 2019 Benjamin Vedder	benjamin@vedder.se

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

#ifndef PREFERENCES_H
#define PREFERENCES_H

#include <QDialog>
#include <QMap>
#include <QSettings>
#include <functional>

#include "vescinterface.h"

class QScrollArea;

namespace Ui {
class Preferences;
}

// The settings of VESC Tool, with a page for each section in the list to the left
class Preferences : public QDialog
{
    Q_OBJECT

public:
    enum Section { Interface, Connection, Folders, Scripting, LanguageModel, LispAssistant, Feedback, CachedFiles };

    explicit Preferences(QWidget *parent = nullptr);
    ~Preferences();

    // Shows the window of the running program, at a section or where it was the last time
    static void showWindow();
    static void showSection(Section section);

    VescInterface *vesc() const;
    void setVesc(VescInterface *vesc);
    void reject() override;

signals:
    void settingsSaved();

protected:
    void closeEvent(QCloseEvent *event) override;
    void showEvent(QShowEvent *event) override;
    bool eventFilter(QObject *object, QEvent *event) override;

private slots:
    void on_uiScaleBox_valueChanged(double arg1);
    void on_uiPlotWidthBox_valueChanged(double arg1);
    void on_loadQmlUiConnectBox_toggled(bool checked);
    void on_qmlUiAskBox_toggled(bool checked);
    void on_qmlUiShowBox_toggled(bool checked);
    void on_pathRtLogChooseButton_clicked();
    void on_pathScriptInputChooseButton_clicked();
    void on_pathRtLogEdit_textChanged(const QString &arg1);
    void on_pathScriptInputEdit_textChanged(const QString &arg1);
    void on_pathScriptOutputChooseButton_clicked();
    void on_pathScriptOutputEdit_textChanged(const QString &arg1);
    void on_pollRtDataBox_valueChanged(double arg1);
    void on_pollAppDataBox_valueChanged(double arg1);
    void on_pollImuDataBox_valueChanged(double arg1);
    void on_pollBmsDataBox_valueChanged(double arg1);
    void on_pollRestoreButton_clicked();
    void on_themeBox_currentIndexChanged(int index);
    void on_useImperialBox_toggled(bool checked);
    void on_showFwUpdateBox_toggled(bool checked);
    void on_estopTimeBox_valueChanged(int arg1);
    void on_pathLocalLogChooseButton_clicked();
    void on_pathLocalLogEdit_textChanged(const QString &arg1);

private:
    Ui::Preferences *ui;

    VescInterface *mVesc;
    QSettings mSettings;

    double mLastScaling;
    int mLastTheme;

    // The pages that are only made when they are opened, by their row in the list
    QMap<int, std::function<QWidget*()>> mNewPage;

    QScrollArea *addPage(Section section, const QString &name, const QString &icon);
    void addPage(Section section, const QString &name, const QString &icon, const std::function<QWidget*()> &newPage);
    void setPage(QScrollArea *area, QWidget *page);
    void showPage(int row);
    void saveSettingsChanged();
};

#endif // PREFERENCES_H
