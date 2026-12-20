/*
    Copyright 2016 - 2017 Benjamin Vedder	benjamin@vedder.se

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

#include "parameditenum.h"
#include "ui_parameditenum.h"
#include <QDebug>
#include <QListView>
#include <QSignalBlocker>
#include <QStandardItemModel>
#include <QStylePainter>
#include <QStyleOptionComboBox>
#include "helpdialog.h"
#include "utility.h"

ParamEditEnum::ParamEditEnum(QWidget *parent) :
    QWidget(parent),
    ui(new Ui::ParamEditEnum)
{
    ui->setupUi(this);
    mConfig = 0;
    ui->valueBox->installEventFilter(this);

    ui->helpButton->setIcon(Utility::getIcon("icons/Help-96.png"));
    ui->readButton->setIcon(Utility::getIcon("icons/Upload-96.png"));
    ui->readDefaultButton->setIcon(Utility::getIcon("icons/Data Backup-96.png"));
}

ParamEditEnum::~ParamEditEnum()
{
    delete ui;
}

// An option that is longer than the box is shortened with an ellipsis instead of cut, and is the tool tip then
bool ParamEditEnum::eventFilter(QObject *object, QEvent *event)
{
    if (object != ui->valueBox || event->type() != QEvent::Paint) {
        return QWidget::eventFilter(object, event);
    }

    QStyleOptionComboBox opt;
    opt.initFrom(ui->valueBox);
    QStylePainter painter(ui->valueBox);
    painter.drawComplexControl(QStyle::CC_ComboBox, opt);
    QString text = ui->valueBox->currentText();
    opt.currentText = opt.fontMetrics.elidedText(text, Qt::ElideMiddle, painter.style()->subControlRect(
                          QStyle::CC_ComboBox, &opt, QStyle::SC_ComboBoxEditField, ui->valueBox).width());
    ui->valueBox->setToolTip(opt.currentText == text ? QString() : text);
    painter.drawControl(QStyle::CE_ComboBoxLabel, opt);
    return true;
}

void ParamEditEnum::setConfig(ConfigParams *config)
{
    mConfig = config;

    ConfigParam *param = mConfig->getParam(mName);

    if (param) {
        ui->readButton->setVisible(param->transmittable);
        ui->readDefaultButton->setVisible(param->transmittable);

        QSignalBlocker blocker(ui->valueBox);
        ui->valueBox->clear();
        if (param->type == CFG_T_INT) {
            ui->valueBox->addItems(param->intNames);
            connect(mConfig, &ConfigParams::paramChangedInt, this, &ParamEditEnum::paramChangedIndex);
        } else {
            ui->valueBox->addItems(param->enumNames);
            connect(mConfig, &ConfigParams::paramChangedEnum, this, &ParamEditEnum::paramChangedIndex);

            // Not in the list, and skipped by the wheel and the arrow keys
            auto view = qobject_cast<QListView*>(ui->valueBox->view());
            auto model = qobject_cast<QStandardItemModel*>(ui->valueBox->model());
            for (int i = 0;i < param->enumNames.size();i++) {
                if (!mConfig->isParamEnumOffered(mName, i)) {
                    if (view) {
                        view->setRowHidden(i, true);
                    }
                    if (model) {
                        model->item(i)->setEnabled(false);
                    }
                }
            }
        }
        ui->valueBox->setCurrentIndex(param->valInt);
    }
}

QString ParamEditEnum::name() const
{
    return mName;
}

void ParamEditEnum::setName(const QString &name)
{
    mName = name;
}

void ParamEditEnum::paramChangedIndex(QObject *src, QString name, int newParam)
{
    if (src != this && name == mName) {
        QSignalBlocker blocker(ui->valueBox);
        ui->valueBox->setCurrentIndex(newParam);
    }
}

void ParamEditEnum::on_readButton_clicked()
{
    if (mConfig) {
        mConfig->setUpdateOnly(mName);
        mConfig->requestUpdate();
    }
}

void ParamEditEnum::on_readDefaultButton_clicked()
{
    if (mConfig) {
        mConfig->setUpdateOnly(mName);
        mConfig->requestUpdateDefault();
    }
}

void ParamEditEnum::on_helpButton_clicked()
{
    if (mConfig) {
        HelpDialog::showHelp(this, mConfig, mName);
    }
}

void ParamEditEnum::on_valueBox_currentIndexChanged(int index)
{
    if (mConfig) {
        if (mConfig->getUpdateOnly() != mName) {
            mConfig->setUpdateOnly("");
        }
        ConfigParam *param = mConfig->getParam(mName);
        if (param && param->type == CFG_T_INT) {
            mConfig->updateParamInt(mName, index, this);
        } else if (param) {
            mConfig->updateParamEnum(mName, index, this);
        }
    }
}
