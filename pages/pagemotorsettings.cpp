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

#include "pagemotorsettings.h"
#include "ui_pagemotorsettings.h"
#include "setupwizardmotor.h"
#include "utility.h"

PageMotorSettings::PageMotorSettings(QWidget *parent) :
    QWidget(parent),
    ui(new Ui::PageMotorSettings)
{

    ui->setupUi(this);
    layout()->setContentsMargins(0, 0, 0, 0);
    mVesc = nullptr;

    ui->motorSetupWizardButton->setIcon(Utility::getIcon("icons/Wizard-96.png"));
    Utility::setToolDescription(ui->textEdit, "motor_setting_description");
}

PageMotorSettings::~PageMotorSettings()
{
    delete ui;
}

VescInterface *PageMotorSettings::vesc() const
{
    return mVesc;
}

void PageMotorSettings::setVesc(VescInterface *vesc)
{
    mVesc = vesc;
}

void PageMotorSettings::on_motorSetupWizardButton_clicked()
{
    emit startFocWizard();
}

// A compact window has a narrower margin around the text
void PageMotorSettings::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);

    if (event->type() == QEvent::StyleChange) {
        ui->textEdit->document()->setDocumentMargin(window()->property("compact").toBool() ? 8 : 24);
    }
}
