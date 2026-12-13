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

#include "preferences.h"
#include "ui_preferences.h"
#include <QDebug>
#include <cmath>
#include <QFileDialog>
#include <QColorDialog>
#include "utility.h"

// Default poll rates in Hz of realtime data, app data, IMU data and BMS data
static const double pollDefaults[] = {50.0, 50.0, 50.0, 10.0};

Preferences::Preferences(QWidget *parent) :
    QDialog(parent),
    ui(new Ui::Preferences)
{
    mVesc = nullptr;

    ui->setupUi(this);

    ui->pollRestoreButton->setIcon(Utility::getIcon("icons/Restart-96.png"));
    ui->pathScriptInputChooseButton->setIcon(Utility::getIcon("icons/Open Folder-96.png"));
    ui->pathRtLogChooseButton->setIcon(Utility::getIcon("icons/Open Folder-96.png"));
    ui->pathScriptOutputChooseButton->setIcon(Utility::getIcon("icons/Open Folder-96.png"));
    ui->pathLocalLogChooseButton->setIcon(Utility::getIcon("icons/Open Folder-96.png"));
    ui->estopNoteIcon->setPixmap(Utility::getIcon("icons/About-96.png"));
    ui->pollNoteIcon->setPixmap(Utility::getIcon("icons/About-96.png"));
    ui->pollNoteLabel->setText(tr("Each rate can be set from %1 to %2 Hz. Defaults: RT %3, App %4, IMU %5, BMS %6 Hz.").
                               arg(ui->pollRtDataBox->minimum()).arg(ui->pollRtDataBox->maximum()).
                               arg(pollDefaults[0]).arg(pollDefaults[1]).arg(pollDefaults[2]).arg(pollDefaults[3]));

    ui->uiScaleBox->setValue(mSettings.value("app_scale_factor", 1.0).toDouble());
    ui->uiPlotWidthBox->setValue(mSettings.value("plot_line_width",4.0).toDouble());
    ui->pathRtLogEdit->setText(mSettings.value("path_rt_log", "./log").toString());
    ui->pathScriptInputEdit->setText(mSettings.value("path_script_input", "./log").toString());
    ui->pathScriptOutputEdit->setText(mSettings.value("path_script_output", "./log").toString());
    ui->pathLocalLogEdit->setText(mSettings.value("path_local_log", "./log_local").toString());
    ui->pollRtDataBox->setValue(mSettings.value("poll_rate_rt_data", pollDefaults[0]).toDouble());
    ui->pollAppDataBox->setValue(mSettings.value("poll_rate_app_data", pollDefaults[1]).toDouble());
    ui->pollImuDataBox->setValue(mSettings.value("poll_rate_imu_data", pollDefaults[2]).toDouble());
    ui->pollBmsDataBox->setValue(mSettings.value("poll_rate_bms_data", pollDefaults[3]).toDouble());
    mBackground = QColor(mSettings.value("appearance/background").toString());
    if (!mBackground.isValid()) {
        mBackground = Utility::getAppQColor("darkBackground");
    }
    mAccent = QColor(mSettings.value("appearance/accent").toString());
    const int theme = mSettings.value("classicColors", false).toBool() ? 2 : 0;
    ui->themeBox->setCurrentIndex(mSettings.value("appearance/custom", false).toBool()
                                  ? CustomTheme : theme + (Utility::isDarkMode() ? 0 : 1));
    ui->underlinedTabsBox->setChecked(mSettings.value("appearance/underlinedTabs", false).toBool());
    connect(ui->underlinedTabsBox, &QCheckBox::toggled, this, &Preferences::underlinedTabsChanged);
    updateColorPreviews();
    connect(ui->backgroundButton, &QPushButton::clicked, this, [this] {
        const QColor chosen = QColorDialog::getColor(mBackground, this, tr("Choose background color"));
        if (chosen.isValid()) {
            mBackground = chosen;
            updateColorPreviews();
        }
    });
    connect(ui->backgroundResetButton, &QPushButton::clicked, this, [this] {
        mBackground = defaultBackground();
        updateColorPreviews();
    });
    connect(ui->accentButton, &QPushButton::clicked, this, [this] {
        QColor chosen = QColorDialog::getColor(accentColor(),
                                               this, tr("Choose accent color"));
        if (chosen.isValid()) {
            mAccent = chosen;
            updateColorPreviews();
        }
    });
    connect(ui->accentResetButton, &QPushButton::clicked, this, [this] {
        mAccent = QColor();
        updateColorPreviews();
    });
    ui->estopTimeBox->setValue(mSettings.value("estop_ms", 5000).toInt());

    ui->uploadContentEditorButton->setChecked(mSettings.value("scripting/uploadContentEditor", true).toBool());
    ui->uploadContentFileButton->setChecked(!mSettings.value("scripting/uploadContentEditor", true).toBool());
    ui->reconnectCanBox->setChecked(mSettings.value("reconnectLastCan", true).toBool());
    ui->reduceLispBox->setChecked(mSettings.value("reduceLisp", false).toBool());
    ui->compileLispBox->setChecked(mSettings.value("compileLisp", true).toBool());
    ui->replMaxLineBox->setValue(mSettings.value("scripting/replMaxLines", 5000).toInt());

    connect(ui->tabWidget, &QTabWidget::currentChanged, this, [this] {
        QTimer::singleShot(0, this, &Preferences::fitToTab);
    });

    saveSettingsChanged();
}

Preferences::~Preferences()
{
    saveSettingsChanged();
    delete ui;
}

VescInterface *Preferences::vesc() const
{
    return mVesc;
}

void Preferences::setVesc(VescInterface *vesc)
{
    mVesc = vesc;

    if (mVesc) {
        ui->useImperialBox->setChecked(vesc->useImperialUnits());

        connect(mVesc, &VescInterface::useImperialUnitsChanged,
                [this](bool useImperialUnits) {
            ui->useImperialBox->setChecked(useImperialUnits);
        });
    }
}

bool Preferences::underlinedTabs() const
{
    return ui->underlinedTabsBox->isChecked();
}

void Preferences::closeEvent(QCloseEvent *event)
{
    if (ui->themeBox->currentIndex() != mLastTheme ||
            (mLastTheme == CustomTheme && mBackground.name() != mSettings.value("appearance/background").toString()) ||
            mAccent != QColor(mSettings.value("appearance/accent").toString())) {
        mVesc->emitMessageDialog("Theme Changed",
                                 "Please restart VESC Tool for the theme changes to take effect.",
                                 false, false);
    }

    if (!Utility::almostEqual(mLastScaling,
                              mSettings.value("app_scale_factor", 1.0).toDouble(), 0.001)) {
        mVesc->emitMessageDialog("Scaling Changed",
                                 "Please restart VESC Tool for the scaling change to take effect.",
                                 false, false);
    }

    saveSettingsChanged();
    event->accept();
}

void Preferences::reject()
{
    close();
}

void Preferences::showEvent(QShowEvent *event)
{
    if (mVesc) {
        ui->loadQmlUiConnectBox->setChecked(mVesc->getLoadQmlUiOnConnect());
        ui->qmlUiAskBox->setChecked(mVesc->askQmlLoad());
        ui->qmlUiShowBox->setChecked(mVesc->showQmlUiOnConnect());
        ui->showFwUpdateBox->setChecked(mVesc->showFwUpdateAvailable());
    }

    QTimer::singleShot(0, this, &Preferences::fitToTab);
    event->accept();
}

void Preferences::fitToTab()
{
    // The dialog takes the height of the open tab, so that a short tab does not leave an empty window
    QWidget *page = ui->tabWidget->currentWidget();
    for (int i = 0;i < ui->tabWidget->count();i++) {
        ui->tabWidget->widget(i)->setSizePolicy(QSizePolicy::Preferred,
                                                ui->tabWidget->widget(i) == page ?
                                                    QSizePolicy::Preferred : QSizePolicy::Ignored);
    }
    ui->tabWidget->updateGeometry();
    layout()->activate();

    int pageHeight = page->hasHeightForWidth() ?
                page->heightForWidth(page->width()) : page->minimumSizeHint().height();
    resize(width(), qMax(minimumHeight(), height() - page->height() + pageHeight));
}

void Preferences::on_uiScaleBox_valueChanged(double arg1)
{
    mSettings.setValue("app_scale_factor", arg1);
}

void Preferences::on_uiPlotWidthBox_valueChanged(double arg1)
{
    mSettings.setValue("plot_line_width", arg1);
}

void Preferences::on_loadQmlUiConnectBox_toggled(bool checked)
{
    if (mVesc) {
        mVesc->setLoadQmlUiOnConnect(checked);
    }
}

void Preferences::on_qmlUiAskBox_toggled(bool checked)
{
    if (mVesc) {
        mVesc->setAskQmlLoad(checked);
    }
}

void Preferences::on_qmlUiShowBox_toggled(bool checked)
{
    if (mVesc) {
        mVesc->setShowQmlUiOnConnect(checked);
    }
}

void Preferences::on_pathRtLogChooseButton_clicked()
{
    QString dir = QFileDialog::getExistingDirectory(this, "Choose RT log output directory");
    if (!dir.isEmpty()) {
        ui->pathRtLogEdit->setText(dir);
    }
}

void Preferences::on_pathScriptInputChooseButton_clicked()
{
    QString dir = QFileDialog::getExistingDirectory(this, "Choose script input file directory");
    if (!dir.isEmpty()) {
        ui->pathScriptInputEdit->setText(dir);
    }
}

void Preferences::on_pathRtLogEdit_textChanged(const QString &arg1)
{
    mSettings.setValue("path_rt_log", arg1);
    mSettings.sync();
}

void Preferences::on_pathScriptInputEdit_textChanged(const QString &arg1)
{
    mSettings.setValue("path_script_input", arg1);
    mSettings.sync();
}

void Preferences::on_pathScriptOutputChooseButton_clicked()
{
    QString dir = QFileDialog::getExistingDirectory(this, "Choose script output file directory");
    if (!dir.isEmpty()) {
        ui->pathScriptOutputEdit->setText(dir);
    }
}

void Preferences::on_pathScriptOutputEdit_textChanged(const QString &arg1)
{
    mSettings.setValue("path_script_output", arg1);
    mSettings.sync();
}

void Preferences::on_pollRtDataBox_valueChanged(double arg1)
{
    mSettings.setValue("poll_rate_rt_data", arg1);
    emit pollRateChanged();
}

void Preferences::on_pollAppDataBox_valueChanged(double arg1)
{
    mSettings.setValue("poll_rate_app_data", arg1);
    emit pollRateChanged();
}

void Preferences::on_pollImuDataBox_valueChanged(double arg1)
{
    mSettings.setValue("poll_rate_imu_data", arg1);
    emit pollRateChanged();
}

void Preferences::on_pollBmsDataBox_valueChanged(double arg1)
{
    mSettings.setValue("poll_rate_bms_data", arg1);
    emit pollRateChanged();
}

void Preferences::on_pollRestoreButton_clicked()
{
    ui->pollRtDataBox->setValue(pollDefaults[0]);
    ui->pollAppDataBox->setValue(pollDefaults[1]);
    ui->pollImuDataBox->setValue(pollDefaults[2]);
    ui->pollBmsDataBox->setValue(pollDefaults[3]);
}

void Preferences::on_themeBox_currentIndexChanged(int index)
{
    Q_UNUSED(index)
    updateColorPreviews();
}

QColor Preferences::defaultBackground() const
{
    return Utility::isDarkBackground(mBackground) ? QColor(25,24,28) : QColor(250,250,251);
}

QColor Preferences::accentColor() const
{
    if (mAccent.isValid()) {
        return mAccent;
    }

    const int theme = ui->themeBox->currentIndex();
    const bool classic = theme == 2 || theme == 3;
    const bool dark = theme == CustomTheme ? Utility::isDarkBackground(mBackground) : theme % 2 == 0;
    return classic ? (dark ? QColor(0,161,221) : QColor(0,114,178))
                   : (dark ? QColor(240,90,34) : QColor(232,80,26));
}

void Preferences::updateColorPreviews()
{
    const int theme = ui->themeBox->currentIndex();
    const bool custom = theme == CustomTheme;
    ui->backgroundLabel->setVisible(custom);
    ui->backgroundButton->setVisible(custom);
    ui->backgroundResetButton->setVisible(custom);
    ui->backgroundResetButton->setEnabled(mBackground.rgb() != defaultBackground().rgb());
    QPixmap swatch(16, 16);
    swatch.fill(mBackground);
    ui->backgroundButton->setIcon(QIcon(swatch));
    ui->backgroundButton->setText(mBackground.name().toUpper());

    swatch.fill(accentColor());
    ui->accentButton->setIcon(QIcon(swatch));
    ui->accentButton->setText(mAccent.isValid() ? mAccent.name().toUpper() : tr("Choose…"));
    ui->accentResetButton->setEnabled(mAccent.isValid());
}

void Preferences::on_okButton_clicked(){
    close();
}

void Preferences::saveSettingsChanged()
{
    mLastScaling = mSettings.value("app_scale_factor", 1.0).toDouble();
    mLastTheme = ui->themeBox->currentIndex();
    Utility::setDarkMode(mLastTheme == CustomTheme ? Utility::isDarkBackground(mBackground) : mLastTheme % 2 == 0);
    mSettings.setValue("classicColors", mLastTheme == 2 || mLastTheme == 3);
    mSettings.setValue("appearance/underlinedTabs", underlinedTabs());
    mSettings.setValue("appearance/custom", mLastTheme == CustomTheme);
    if (mLastTheme == CustomTheme) {
        mSettings.setValue("appearance/background", mBackground.name());
    }
    if (mAccent.isValid()) {
        mSettings.setValue("appearance/accent", mAccent.name());
    } else {
        mSettings.remove("appearance/accent");
    }
    mSettings.setValue("scripting/uploadContentEditor", ui->uploadContentEditorButton->isChecked());
    mSettings.setValue("reconnectLastCan", ui->reconnectCanBox->isChecked());
    mSettings.setValue("reduceLisp", ui->reduceLispBox->isChecked());
    mSettings.setValue("compileLisp", ui->compileLispBox->isChecked());
    mSettings.setValue("scripting/replMaxLines", ui->replMaxLineBox->value());

    mSettings.sync();
}

void Preferences::on_useImperialBox_toggled(bool checked)
{
    if (mVesc) {
        mVesc->setUseImperialUnits(checked);
        mVesc->commands()->emitEmptySetupValues();
    }
}

void Preferences::on_showFwUpdateBox_toggled(bool checked)
{
    if (mVesc) {
        mVesc->setShowFwUpdateAvailable(checked);
    }
}

void Preferences::on_estopTimeBox_valueChanged(int arg1)
{
    mSettings.setValue("estop_ms", arg1);
    mSettings.sync();
}

void Preferences::on_pathLocalLogChooseButton_clicked()
{
    QString dir = QFileDialog::getExistingDirectory(this, "Choose local log output file directory");
    if (!dir.isEmpty()) {
        ui->pathLocalLogEdit->setText(dir);
    }
}

void Preferences::on_pathLocalLogEdit_textChanged(const QString &arg1)
{
    mSettings.setValue("path_local_log", arg1);
    mSettings.sync();
}
