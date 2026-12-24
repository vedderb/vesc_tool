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
#include "utility.h"
#include <QButtonGroup>
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QRadioButton>
#include <QSettings>
#include <QStyle>
#include <QVBoxLayout>

// The width of the mark of a radio button with its gap, for text that is in line with the name after it
static const int kIndent = 26;

static QLabel *newLabel(const char *kind)
{
    auto label = new QLabel;
    label->setWordWrap(true);
    if (kind) {
        label->setProperty(kind, true);
    }
    return label;
}

LispAiModels::LispAiModels(QWidget *parent) : QDialog(parent)
{
    setWindowTitle(tr("Local Language Model"));
    auto local = LispAiLocal::instance();

    auto title = new QLabel(tr("Local Language Model"));
    title->setProperty("dialogTitle", true);
    auto about = newLabel("muted");
    about->setText(tr("Writes LispBM code in the Lisp Assistant and answers questions in the help panel. After the "
                      "download it works without internet, and nothing that you write leaves the computer."));

    auto layout = new QVBoxLayout(this);
    layout->setContentsMargins(20, 18, 20, 16);
    layout->setSpacing(10);
    layout->addWidget(title);
    layout->addWidget(about);
    layout->addSpacing(6);

    auto group = new QButtonGroup(this);
    for (const auto &m: LispAiLocal::models()) {
        const QString id = m.id;
        Row r;
        r.use = new QRadioButton(m.name);
        r.use->setToolTip(tr("Use this model"));
        r.badge = new QLabel;
        r.button = new QPushButton;
        r.button->setAutoDefault(false);
        auto info = newLabel("muted");
        info->setText(m.info);
        group->addButton(r.use);
        auto card = addCard(layout, r.use, r.badge, r.button, info);

        r.download = new QWidget;
        r.bar = new QProgressBar;
        r.bar->setRange(0, 1000);
        r.bar->setTextVisible(false);
        r.progress = newLabel("muted");
        auto download = new QVBoxLayout(r.download);
        download->setContentsMargins(kIndent, 4, 0, 0);
        download->setSpacing(4);
        download->addWidget(r.bar);
        download->addWidget(r.progress);
        card->addWidget(r.download);

        mRows.insert(id, r);
        connect(r.use, &QRadioButton::clicked, this, [local, id]() { local->setUsed(id); });
        connect(r.button, &QPushButton::clicked, this, [this, id]() { clicked(id); });
    }

    mServer = new QRadioButton(tr("Another server"));
    mServer->setToolTip(tr("Use the server in the settings of the Lisp Assistant instead of a model on this computer"));
    mServerUrl = newLabel("muted");
    mServerUrl->setTextInteractionFlags(Qt::TextSelectableByMouse);
    group->addButton(mServer);
    addCard(layout, mServer, nullptr, nullptr, mServerUrl);
    connect(mServer, &QRadioButton::clicked, this, [local]() { local->setUsed(QString()); });

    mGpu = new QCheckBox(tr("Use the graphics card when there is one"));
    mGpu->setToolTip(tr("Turn this off if the graphics card has too little memory or makes trouble"));
    connect(mGpu, &QCheckBox::clicked, this, [local](bool checked) { local->setUseGpu(checked); });
    layout->addSpacing(6);
    layout->addWidget(mGpu);

    mStatus = newLabel("muted");
    mStatus->setTextInteractionFlags(Qt::TextSelectableByMouse);
    auto buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    // The accent is for the download
    buttons->button(QDialogButtonBox::Close)->setProperty("plainDefault", true);
    layout->addStretch();
    layout->addWidget(mStatus);
    layout->addSpacing(4);
    layout->addWidget(buttons);

    connect(local, &LispAiLocal::changed, this, &LispAiModels::update);
    connect(local, &LispAiLocal::progress, this, [this, local](const QString &text, double part) {
        const Row r = mRows.value(local->busyId());
        if (!r.use) {
            return;
        }
        // Another window can have started it
        if (r.download->isHidden()) {
            update();
        }
        r.progress->setText(text);
        r.bar->setValue(int(part * 1000.0));
    });
    connect(local, &LispAiLocal::finished, this, [this](const QString &id, const QString &error) {
        update();
        if (!error.isEmpty()) {
            showError(error);
        } else if (LispAiLocal::isInstalled(id)) {
            mStatus->setText(tr("%1 is ready and is used now. It starts with the first request, which takes a bit "
                                "longer.").arg(LispAiLocal::model(id).name));
        }
    });

    resize(560, 100);
    update();
}

// A choice with its button on a card, and its text below in line with the name. More can be added to the card.
QVBoxLayout *LispAiModels::addCard(QVBoxLayout *layout, QRadioButton *use, QLabel *badge, QPushButton *button, QLabel *info)
{
    QFont f = use->font();
    f.setWeight(QFont::DemiBold);
    use->setFont(f);
    use->setProperty("cardTitle", true);

    auto top = new QHBoxLayout;
    top->setSpacing(10);
    top->addWidget(use);
    if (badge) {
        badge->setProperty("badge", true);
        top->addWidget(badge, 0, Qt::AlignVCenter);
    }
    top->addStretch();
    if (button) {
        top->addWidget(button);
    }

    info->setContentsMargins(kIndent, 0, 0, 0);
    auto card = new QFrame;
    card->setProperty("card", true);
    auto inside = new QVBoxLayout(card);
    inside->setContentsMargins(14, 10, 12, 12);
    inside->setSpacing(4);
    inside->addLayout(top);
    inside->addWidget(info);
    layout->addWidget(card);
    return inside;
}

void LispAiModels::showError(const QString &error)
{
    mStatus->setText(QString("<span style=\"color:%1\">%2</span>")
                     .arg(Utility::getAppHexColor("dangerText"), error.toHtmlEscaped().replace('\n', "<br>")));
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
        r.badge->setText(used == m.id ? tr("IN USE") : installed ? tr("DOWNLOADED") : QString());
        r.badge->setVisible(!r.badge->text().isEmpty());
        r.button->setText(busy ? tr("Stop") : installed ? tr("Remove") :
                          started ? tr("Continue, %1 left").arg(LispAiLocal::sizeText(missing)) :
                                    tr("Download %1").arg(LispAiLocal::sizeText(m.file.size)));
        r.button->setEnabled(busy || !local->isBusy());
        // The first model is the one to get when there is none
        r.button->setProperty("primary", !installed && !busy && used.isEmpty() && m.id == LispAiLocal::models().first().id);
        r.button->style()->unpolish(r.button);
        r.button->style()->polish(r.button);
        r.download->setVisible(busy);
    }

    mServerUrl->setText(tr("%1, from the settings of the Lisp Assistant")
                        .arg(QSettings().value("lispAi/url", "http://127.0.0.1:8080").toString()));
    mServer->setChecked(used.isEmpty());
    mGpu->setChecked(LispAiLocal::useGpu());
    mStatus->setText(tr("Folder: %1").arg(QDir::toNativeSeparators(LispAiLocal::dir())));
    // The part of the download makes it higher, and it is lower again after that
    layout()->activate();
    setMinimumHeight(layout()->totalHeightForWidth(width()));
    resize(width(), minimumHeight());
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
                showError(tr("Could not remove all files. Close other windows of VESC Tool and try again."));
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
