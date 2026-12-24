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

#include "lispaimodels.h"
#include "lispailocal.h"
#include <QButtonGroup>
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QGridLayout>
#include <QLabel>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QRadioButton>
#include <QSettings>
#include <QVBoxLayout>

LispAiModels::LispAiModels(QWidget *parent) : QDialog(parent)
{
    setWindowTitle(tr("Local Language Model"));
    auto local = LispAiLocal::instance();

    auto about = new QLabel(tr("The Lisp Assistant can use a language model that runs on this computer. After the "
                               "download it works without internet, and nothing that you write leaves the computer."));
    about->setWordWrap(true);

    auto group = new QButtonGroup(this);
    auto grid = new QGridLayout;
    grid->setColumnStretch(0, 1);
    int row = 0;
    for (const auto &m: LispAiLocal::models()) {
        const QString id = m.id;
        Row r;
        r.use = new QRadioButton(m.name);
        r.use->setToolTip(tr("Use this model for the assistant"));
        r.state = new QLabel;
        r.button = new QPushButton;
        r.button->setAutoDefault(false);
        auto info = new QLabel(m.info);
        info->setWordWrap(true);
        info->setIndent(24);
        group->addButton(r.use);
        grid->addWidget(r.use, row, 0);
        grid->addWidget(r.state, row, 1);
        grid->addWidget(r.button, row, 2);
        grid->addWidget(info, row + 1, 0, 1, 3);
        row += 2;
        mRows.insert(id, r);
        connect(r.use, &QRadioButton::clicked, this, [local, id]() { local->setUsed(id); });
        connect(r.button, &QPushButton::clicked, this, [this, id]() { clicked(id); });
    }

    mServer = new QRadioButton;
    mServer->setToolTip(tr("Use the server in the settings of the assistant instead of a model on this computer"));
    group->addButton(mServer);
    grid->addWidget(mServer, row, 0, 1, 3);
    connect(mServer, &QRadioButton::clicked, this, [local]() { local->setUsed(QString()); });

    mGpu = new QCheckBox(tr("Use the graphics card when there is one"));
    mGpu->setToolTip(tr("Turn this off if the graphics card has too little memory or makes trouble"));
    connect(mGpu, &QCheckBox::clicked, this, [local](bool checked) { local->setUseGpu(checked); });

    mBar = new QProgressBar;
    mBar->setRange(0, 1000);
    mStatus = new QLabel;
    mStatus->setWordWrap(true);
    mStatus->setTextInteractionFlags(Qt::TextSelectableByMouse);

    auto buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto layout = new QVBoxLayout(this);
    layout->addWidget(about);
    layout->addSpacing(8);
    layout->addLayout(grid);
    layout->addSpacing(8);
    layout->addWidget(mGpu);
    layout->addWidget(mBar);
    layout->addWidget(mStatus);
    layout->addStretch();
    layout->addWidget(buttons);
    resize(560, sizeHint().height());

    connect(local, &LispAiLocal::changed, this, &LispAiModels::update);
    connect(local, &LispAiLocal::progress, this, [this](const QString &text, double part) {
        // Another window can have started it
        if (mBar->isHidden()) {
            update();
        }
        mStatus->setText(text);
        mBar->setValue(int(part * 1000.0));
    });
    connect(local, &LispAiLocal::finished, this, [this](const QString &id, const QString &error) {
        update();
        if (!error.isEmpty()) {
            mStatus->setText(error);
        } else if (LispAiLocal::isInstalled(id)) {
            mStatus->setText(tr("%1 is ready, and the assistant uses it now. It starts with the next request, which "
                                "takes a bit longer.").arg(LispAiLocal::model(id).name));
        }
    });

    update();
}

void LispAiModels::update()
{
    auto local = LispAiLocal::instance();
    const QString used = LispAiLocal::used().id;

    for (const auto &m: LispAiLocal::models()) {
        const Row r = mRows.value(m.id);
        const bool installed = LispAiLocal::isInstalled(m.id);
        const bool busy = local->busyId() == m.id;
        const qint64 missing = LispAiLocal::missingBytes(m.id);
        const bool started = !installed && missing < m.file.size;
        r.use->setEnabled(installed);
        r.use->setChecked(used == m.id);
        r.state->setText(busy ? tr("Downloading") : installed ? tr("Downloaded") : started ?
                                    tr("%1 left to download").arg(LispAiLocal::sizeText(missing)) :
                                    LispAiLocal::sizeText(m.file.size));
        r.button->setText(busy ? tr("Stop") : installed ? tr("Remove") : started ? tr("Continue") : tr("Download"));
        r.button->setEnabled(busy || !local->isBusy());
    }

    mServer->setText(tr("The server in the settings of the assistant: %1")
                     .arg(QSettings().value("lispAi/url", "http://127.0.0.1:8080").toString()));
    mServer->setChecked(used.isEmpty());
    mGpu->setChecked(LispAiLocal::useGpu());
    mBar->setVisible(local->isBusy());
    if (!local->isBusy()) {
        mStatus->setText(tr("Folder: %1").arg(QDir::toNativeSeparators(LispAiLocal::dir())));
    }
}

void LispAiModels::clicked(const QString &id)
{
    auto local = LispAiLocal::instance();
    if (local->busyId() == id) {
        local->cancel();
        return;
    }

    if (LispAiLocal::isInstalled(id)) {
        const auto m = LispAiLocal::model(id);
        if (QMessageBox::question(this, tr("Remove Model"),
                                  tr("Remove %1 from this computer? That frees %2, and it has to be downloaded again to "
                                     "be used.").arg(m.name, LispAiLocal::sizeText(m.file.size))) == QMessageBox::Yes) {
            const bool ok = local->remove(id);
            update();
            if (!ok) {
                mStatus->setText(tr("Could not remove all files. Close other windows of VESC Tool and try again."));
            }
        }
        return;
    }

    local->download(id);
    // It can fail at once
    if (local->isBusy()) {
        update();
    }
}
