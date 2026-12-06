/*
    Copyright 2020 Benjamin Vedder	benjamin@vedder.se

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

#include "pagecustomconfig.h"
#include "ui_pagecustomconfig.h"
#include "widgets/paramtable.h"
#include "utility.h"
#include <QFileDialog>
#include <QSettings>

// Shared by all custom config pages
static const char *LAST_XML_PATH_KEY = "pagecustomconfig/lastXmlPath";

PageCustomConfig::PageCustomConfig(QWidget *parent) :
    QWidget(parent),
    ui(new Ui::PageCustomConfig)
{
    ui->setupUi(this);
    mVesc = nullptr;
    mConfNum = 0;

    ui->readButton->setIcon(Utility::getIcon("/icons/Upload-96.png"));
    ui->readDefaultButton->setIcon(Utility::getIcon("/icons/Upload-96.png"));
    ui->writeButton->setIcon(Utility::getIcon("/icons/Download-96.png"));
    ui->saveXmlButton->setIcon(Utility::getIcon("/icons/Save as-96.png"));
    ui->loadXmlButton->setIcon(Utility::getIcon("/icons/Open Folder-96.png"));
}

PageCustomConfig::~PageCustomConfig()
{
    delete ui;
}

VescInterface *PageCustomConfig::vesc() const
{
    return mVesc;
}

void PageCustomConfig::setVesc(VescInterface *vesc)
{
    mVesc = vesc;

    if (mVesc) {
        connect(mVesc, SIGNAL(customConfigLoadDone()),
                this, SLOT(customConfigLoadDone()));
    }
}

void PageCustomConfig::setConfNum(int num)
{
    mConfNum = num;
}

void PageCustomConfig::customConfigLoadDone()
{
    ConfigParams *p = mVesc->customConfig(mConfNum);
    if (p) {
        QStringList tabNames = p->getParamSubgroups("General");
        while (ui->tabWidget->count()) {
            delete ui->tabWidget->widget(0);
        }

        while (ui->tabWidget->count() < tabNames.size()) {
            ui->tabWidget->addTab(new ParamTable(ui->tabWidget), "");
        }

        for (int i = 0;i < tabNames.size();i++) {
            ui->tabWidget->setTabText(i, tabNames.at(i));
            ParamTable *t = dynamic_cast<ParamTable*>(ui->tabWidget->widget(i));
            t->clearParams();
            t->addParamSubgroup(p, "General", tabNames.at(i));
        }

        connect(p, &ConfigParams::changedParamsChanged, this, &PageCustomConfig::updateWriteButton, Qt::UniqueConnection);
        updateWriteButton();
    }
}

void PageCustomConfig::updateWriteButton()
{
    ConfigParams *p = mVesc ? mVesc->customConfig(mConfNum) : nullptr;
    int changes = p ? p->getChangedParams().size() : 0;
    Utility::setStyleProperty(ui->writeButton, "primary", changes > 0);
    ui->writeButton->setToolTip(changes > 0 ? tr("%n unwritten change(s)", "", changes) : QString());
}

void PageCustomConfig::on_readButton_clicked()
{
    if (mVesc) {
        mVesc->commands()->customConfigGet(mConfNum, false);
    }
}

void PageCustomConfig::on_readDefaultButton_clicked()
{
    if (mVesc) {
        mVesc->commands()->customConfigGet(mConfNum, true);
    }
}

void PageCustomConfig::on_writeButton_clicked()
{
    if (mVesc) {
        ConfigParams *params = mVesc->customConfig(mConfNum);
        if (params) {
            mVesc->commands()->customConfigSet(mConfNum, params);
        }
    }
}

void PageCustomConfig::on_saveXmlButton_clicked()
{
    QString path;
    path = QFileDialog::getSaveFileName(this,
                                        tr("Choose where to save the configuration XML file"),
                                        QSettings().value(LAST_XML_PATH_KEY, ".").toString(),
                                        tr("Xml files (*.xml)"));

    if (path.isNull()) {
        return;
    }

    if (!path.toLower().endsWith(".xml")) {
        path += ".xml";
    }

    ConfigParams *params = mVesc->customConfig(mConfNum);
    if (!params) {
        return;
    }

    bool res = params->saveXml(path, "CustomConfiguration");

    if (res) {
        mVesc->emitStatusMessage("Saved custom configuration", true);
        QSettings().setValue(LAST_XML_PATH_KEY, path);
    } else {
        mVesc->emitMessageDialog(tr("Save custom configuration"),
                                 tr("Could not save custom configuration:<BR>"
                                    "%1").arg(params->xmlStatus()),
                                 false, false);
    }
}

void PageCustomConfig::on_loadXmlButton_clicked()
{
    QString path;
    path = QFileDialog::getOpenFileName(this,
                                        tr("Choose custom configuration file to load"),
                                        QSettings().value(LAST_XML_PATH_KEY, ".").toString(),
                                        tr("Xml files (*.xml)"));

    if (path.isNull()) {
        return;
    }

    ConfigParams *params = mVesc->customConfig(mConfNum);
    if (!params) {
        return;
    }

    bool res = params->loadXml(path, "CustomConfiguration");

    if (res) {
        mVesc->emitStatusMessage("Loaded custom configuration", true);
        QSettings().setValue(LAST_XML_PATH_KEY, path);
    } else {
        mVesc->emitMessageDialog(tr("Load custom configuration"),
                                 tr("Could not load custom configuration:<BR>"
                                    "%1").arg(params->xmlStatus()),
                                 false, false);
    }
}
