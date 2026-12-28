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

#include "llmmodels.h"
#include "llmclient.h"
#include "llmlocal.h"
#include "llmsettings.h"
#include "utility.h"
#include <QButtonGroup>
#include <QCheckBox>
#include <QDir>
#include <QFileDialog>
#include <QFrame>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QProgressBar>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollArea>
#include <QSettings>
#include <QSpinBox>
#include <QStyle>
#include <QVBoxLayout>

// The width of the mark of a radio button with its gap, for text that is in line with the name after it
static const int kIndent = 26;

static const char *kDefaultUrl = "http://127.0.0.1:8080";

static QLabel *newLabel()
{
    auto label = new QLabel;
    label->setWordWrap(true);
    label->setProperty("muted", true);
    return label;
}

// What was opened can be below the part of the page that shows
static void scrollTo(QWidget *widget)
{
    QTimer::singleShot(0, widget, [widget]() {
        for (auto w = widget->parentWidget();w && widget->isVisible();w = w->parentWidget()) {
            if (auto area = qobject_cast<QScrollArea*>(w)) {
                area->ensureWidgetVisible(widget, 0, 10);
                break;
            }
        }
    });
}

LlmModels::LlmModels(QWidget *parent) : QWidget(parent)
{
    auto local = LlmLocal::instance();

    auto about = newLabel();
    QString text = tr("Writes LispBM code, answers questions and checks spelling.");
    if (LlmLocal::isSupported()) {
        text += " " + tr("A model on this computer works without internet, and nothing that you write leaves the "
                         "computer.");
    }
    about->setText(text);

    auto layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(8);
    layout->addWidget(about);

    auto group = new QButtonGroup(this);
    mNone = new QRadioButton(tr("None"));
    mNone->setToolTip(tr("Use no language model"));
    auto noneInfo = newLabel();
    noneInfo->setText(tr("The help is only searched, and spelling is checked with the dictionary."));
    group->addButton(mNone);
    addCard(layout, mNone, nullptr, nullptr, noneInfo);
    connect(mNone, &QRadioButton::clicked, this, [local]() { local->setUsed(QString()); });

    QList<LlmLocal::Model> models;
    if (LlmLocal::isSupported()) {
        models = LlmLocal::models();
        models.append({LlmLocal::ownId(), tr("Own model file"), QString(), 0, {}});
    }
    for (const auto &m: models) {
        const QString id = m.id;
        Row r;
        r.use = new QRadioButton(m.name);
        r.use->setToolTip(tr("Use this model"));
        r.badge = new QLabel;
        r.button = new QPushButton;
        r.info = newLabel();
        r.info->setText(m.info);
        group->addButton(r.use);
        auto card = addCard(layout, r.use, r.badge, r.button, r.info);

        r.download = new QWidget;
        r.bar = new QProgressBar;
        r.bar->setRange(0, 1000);
        r.bar->setTextVisible(false);
        r.progress = newLabel();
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

    mServer = new QRadioButton(mRows.isEmpty() ? tr("Server") : tr("Another server"));
    mServer->setToolTip(tr("Use a model on a server"));
    auto serverInfo = newLabel();
    serverInfo->setText(tr("OpenAI-compatible, such as llama-server, Ollama or LM Studio."));
    group->addButton(mServer);
    addCard(layout, mServer, nullptr, nullptr, serverInfo)->addWidget(newServerSettings());
    connect(mServer, &QRadioButton::clicked, this, [this, local]() {
        local->setUsed(LlmLocal::serverId());
        scrollTo(mServerSettings);
    });

    mStatus = newLabel();
    mStatus->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(mStatus);
    layout->addWidget(newRunSettings());
    layout->addStretch();

    connect(local, &LlmLocal::changed, this, &LlmModels::refresh);
    connect(local, &LlmLocal::progress, this, [this, local](const QString &text, double part) {
        const Row r = mRows.value(local->busyId());
        if (!r.use) {
            return;
        }
        if (r.download->isHidden()) {
            refresh();
        }
        r.progress->setText(text);
        r.bar->setValue(int(part * 1000.0));
    });
    connect(local, &LlmLocal::finished, this, [this](const QString &id, const QString &error) {
        refresh();
        if (!error.isEmpty()) {
            showStatus(error, true);
        } else if (LlmLocal::isInstalled(id)) {
            showStatus(tr("%1 is ready and is used now. It starts with the first request, which takes a bit longer.").
                       arg(LlmLocal::model(id).name), false);
        }
    });

    refresh();
}

// A text is stored when the cursor leaves its field, which it does not have to when the window is closed
void LlmModels::hideEvent(QHideEvent *event)
{
    storeServer();
    mShowKey->setChecked(false);
    QWidget::hideEvent(event);
}

// A choice with its button on a card, and its text below in line with the name. More can be added to the card.
QVBoxLayout *LlmModels::addCard(QVBoxLayout *layout, QRadioButton *use, QLabel *badge, QPushButton *button, QLabel *info)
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
    inside->setContentsMargins(14, 6, 10, 8);
    inside->setSpacing(1);
    inside->addLayout(top);
    inside->addWidget(info);
    layout->addWidget(card);
    return inside;
}

QWidget *LlmModels::newServerSettings()
{
    QSettings s;
    auto edit = [this, &s](const QString &key, const QString &def = QString()) {
        auto res = new QLineEdit(s.value(key, def).toString());
        connect(res, &QLineEdit::editingFinished, this, &LlmModels::storeServer);
        return res;
    };
    auto browse = [this](QLineEdit *edit, const QString &filter) {
        auto button = new QPushButton;
        button->setIcon(Utility::getIcon("icons/Open Folder-96.png"));
        button->setToolTip(tr("Choose file"));
        connect(button, &QPushButton::clicked, this, [this, edit, filter]() {
            const QString path = QFileDialog::getOpenFileName(this, tr("Choose File"),
                                                              QFileInfo(edit->text()).absolutePath(), filter);
            if (!path.isEmpty()) {
                edit->setText(path);
                storeServer();
            }
        });
        auto row = new QHBoxLayout;
        row->addWidget(edit);
        row->addWidget(button);
        return row;
    };

    mUrl = edit("lispAi/url", kDefaultUrl);
    mUrl->setPlaceholderText(kDefaultUrl);
    mUrl->setToolTip(tr("Address of the server, such as llama-server (port 8080), Ollama (http://127.0.0.1:11434) or "
                        "LM Studio (http://127.0.0.1:1234)"));
    mName = edit("lispAi/model");
    mName->setPlaceholderText(tr("Not for llama-server"));
    mName->setToolTip(tr("Which model of the server to use. llama-server only has one and does not need it."));
    mKey = edit("lispAi/apiKey");
    mKey->setEchoMode(QLineEdit::Password);
    mKey->setPlaceholderText(tr("If it needs one"));
    mKey->setToolTip(tr("Stored in the settings of VESC Tool as plain text"));
    mShowKey = new QPushButton(tr("Show"));
    mShowKey->setCheckable(true);
    connect(mShowKey, &QPushButton::toggled, this, [this](bool checked) {
        mKey->setEchoMode(checked ? QLineEdit::Normal : QLineEdit::Password);
        mShowKey->setText(checked ? tr("Hide") : tr("Show"));
    });

    mStart = new QCheckBox(tr("Start llama-server when the address is on this computer"));
    mStart->setChecked(s.value("lispAi/startServer", false).toBool());
    connect(mStart, &QCheckBox::clicked, this, [this]() {
        storeServer();
        refresh();
        scrollTo(mServerSettings);
    });
    mProgram = edit("lispAi/serverPath", "llama-server");
    mFile = edit("lispAi/modelPath");
    mFile->setPlaceholderText(tr("GGUF file"));
    mArguments = edit("lispAi/serverArgs", "-c 8192");
    mArguments->setToolTip(tr("More arguments for llama-server, such as -ngl 99 to run the model on the GPU"));

    auto testButton = new QPushButton(tr("Test Connection"));
    auto testLabel = newLabel();
    auto net = new QNetworkAccessManager(this);
    connect(testButton, &QPushButton::clicked, this, [this, net, testLabel]() {
        storeServer();
        QNetworkRequest req(QUrl(LlmClient::settingUrl() + "/v1/models"));
        const QString key = mKey->text().trimmed();
        if (!key.isEmpty()) {
            req.setRawHeader("Authorization", "Bearer " + key.toUtf8());
        }
        testLabel->setText(tr("Connecting..."));
        auto reply = net->get(req);
        connect(reply, &QNetworkReply::finished, testLabel, [this, reply, testLabel]() {
            reply->deleteLater();
            QStringList names;
            for (const auto &m: QJsonDocument::fromJson(reply->readAll()).object()["data"].toArray()) {
                names.append(m.toObject()["id"].toString());
            }
            testLabel->setText(reply->error() != QNetworkReply::NoError ? tr("Failed: %1").arg(reply->errorString()) :
                               tr("Connected. Models: %1").arg(names.isEmpty() ? tr("none listed") : names.join(", ")));
            scrollTo(testLabel);
        });
    });

    mStartSettings = new QWidget;
    auto start = new QGridLayout(mStartSettings);
    start->setContentsMargins(0, 0, 0, 0);
    auto fileLabel = new QLabel(tr("Model file"));
    start->addWidget(fileLabel, 0, 0);
    start->addLayout(browse(mFile, tr("GGUF files (*.gguf);;All files (*)")), 0, 1, 1, 3);
    start->addWidget(new QLabel(tr("Program")), 1, 0);
    start->addLayout(browse(mProgram, tr("All files (*)")), 1, 1);
    start->addWidget(new QLabel(tr("Arguments")), 1, 2);
    start->addWidget(mArguments, 1, 3);
    start->setColumnStretch(1, 1);
    start->setColumnStretch(3, 1);

    mTest = new QWidget;
    auto test = new QHBoxLayout(mTest);
    test->setContentsMargins(0, 0, 0, 0);
    test->addWidget(testButton);
    test->addWidget(testLabel, 1);

    mServerSettings = new QWidget;
    auto grid = new QGridLayout(mServerSettings);
    grid->setContentsMargins(kIndent, 6, 0, 0);
    auto nameLabel = new QLabel(tr("Model name"));
    grid->addWidget(new QLabel(tr("Address")), 0, 0);
    grid->addWidget(mUrl, 0, 1, 1, 3);
    grid->addWidget(nameLabel, 1, 0);
    grid->addWidget(mName, 1, 1);
    grid->addWidget(new QLabel(tr("API key")), 1, 2);
    auto keyRow = new QHBoxLayout;
    keyRow->addWidget(mKey);
    keyRow->addWidget(mShowKey);
    grid->addLayout(keyRow, 1, 3);
    grid->addWidget(mStart, 2, 0, 1, 4);
    grid->addWidget(mStartSettings, 3, 0, 1, 4);
    grid->addWidget(mTest, 4, 0, 1, 4);
    grid->setColumnStretch(1, 1);
    grid->setColumnStretch(3, 1);
    // The fields of both are in line
    fileLabel->setMinimumWidth(nameLabel->sizeHint().width());
    return mServerSettings;
}

QWidget *LlmModels::newRunSettings()
{
    QGroupBox *group;
    auto rows = LlmSettings::newGroup(tr("Answers"), &group);
    if (!mRows.isEmpty()) {
        addSpeed(rows);
    }
    LlmSettings::addRow(rows, LlmSettings::newCheckBox("lispAi/noThinking", true, tr("Answer without Thinking First")), nullptr,
                        tr("Small models can think for thousands of words even about simple requests, which takes minutes and "
                           "often does not get to an answer."));
    LlmSettings::addRow(rows, new QLabel(tr("Longest Answer")),
                        LlmSettings::newSpinBox("lispAi/maxTokens", 1500, 128, 32768, tr(" tokens")),
                        tr("The model is stopped there. A token is a part of a word, three or four letters on average."));
    if (!mRows.isEmpty()) {
        auto folder = newLabel();
        folder->setProperty("hint", true);
        folder->setTextInteractionFlags(Qt::TextSelectableByMouse);
        folder->setText(tr("Folder of the models: %1").arg(QDir::toNativeSeparators(LlmLocal::dir())));
        rows->addWidget(folder, rows->rowCount(), 0, 1, 2);
    }
    return group;
}

// Which one of the graphics card and the processor is used, and a test, as the graphics of a laptop can be slower than its
// processor
void LlmModels::addSpeed(QGridLayout *rows)
{
    mGpu = new QCheckBox(tr("Use the Graphics Card"));
    mSpeed = new LlmSpeed(this);
    mSpeedButton = new QPushButton;
    mSpeedText = newLabel();
    mSpeedText->setTextInteractionFlags(Qt::TextBrowserInteraction);
    LlmSettings::addRow(rows, mGpu, mSpeedButton,
                        tr("For a model on this computer. Turn this off if the graphics card has too little memory or makes "
                           "trouble."));
    rows->addWidget(mSpeedText, rows->rowCount(), 0, 1, 2);

    connect(mGpu, &QCheckBox::clicked, this, [](bool checked) { LlmLocal::instance()->setUseGpu(checked); });
    connect(mSpeedButton, &QPushButton::clicked, this, [this]() {
        mSpeedText->clear();
        if (mSpeed->isRunning()) {
            mSpeed->stop();
        } else {
            mSpeedModel = LlmLocal::path(LlmLocal::used());
            mSpeed->start();
        }
        refresh();
    });
    connect(mSpeed, &LlmSpeed::status, this, [this](const QString &text) {
        mSpeedText->setText(text);
        mSpeedText->show();
    });
    connect(mSpeed, &LlmSpeed::finished, this, [this]() {
        showSpeed();
        refresh();
    });
    connect(mSpeedText, &QLabel::linkActivated, this, [this](const QString &link) {
        LlmLocal::instance()->setUseGpu(link == "gpu");
        showSpeed();
        refresh();
    });
}

void LlmModels::storeServer()
{
    const QString url = mUrl->text().trimmed();
    bool changed = LlmSettings::store("lispAi/url", url.isEmpty() ? kDefaultUrl : url, kDefaultUrl);
    changed |= LlmSettings::store("lispAi/model", mName->text().trimmed());
    changed |= LlmSettings::store("lispAi/apiKey", mKey->text().trimmed());
    changed |= LlmSettings::store("lispAi/startServer", mStart->isChecked(), false);
    changed |= LlmSettings::store("lispAi/serverPath", mProgram->text().trimmed(), "llama-server");
    changed |= LlmSettings::store("lispAi/modelPath", mFile->text().trimmed());
    changed |= LlmSettings::store("lispAi/serverArgs", mArguments->text().trimmed(), "-c 8192");
    if (changed) {
        emit LlmLocal::instance()->changed();
    }
}

void LlmModels::showStatus(const QString &text, bool isError)
{
    const QString html = text.toHtmlEscaped().replace('\n', "<br>");
    mStatus->setText(isError ? QString("<span style=\"color:%1\">%2</span>").arg(Utility::getAppHexColor("dangerText"), html) :
                               html);
    mStatus->setVisible(!text.isEmpty());
    if (!text.isEmpty()) {
        scrollTo(mStatus);
    }
}

void LlmModels::refresh()
{
    auto local = LlmLocal::instance();
    const QString used = LlmLocal::used().id;

    if (mRows.contains(LlmLocal::ownId())) {
        const QString id = LlmLocal::ownId();
        const Row r = mRows.value(id);
        const bool installed = LlmLocal::isInstalled(id);
        const bool busy = local->busyId() == id;
        QString text = tr("Another model in the GGUF format, for example from Hugging Face.");
        if (LlmLocal::program().isEmpty()) {
            text = tr("A GGUF file. The program that runs it is downloaded first, %1.").
                    arg(LlmLocal::sizeText(LlmLocal::server().size));
        }
        if (installed) {
            text = QString("%1, %2").arg(QFileInfo(LlmLocal::ownFile()).fileName(),
                                         LlmLocal::sizeText(LlmLocal::model(id).file.size));
        }
        if (!LlmLocal::ownFile().isEmpty() && !QFile::exists(LlmLocal::ownFile())) {
            text = tr("%1 is gone.").arg(QDir::toNativeSeparators(LlmLocal::ownFile())) + " " + text;
        }
        r.info->setText(text.toHtmlEscaped());
        r.info->setToolTip(QDir::toNativeSeparators(LlmLocal::ownFile()));
        r.use->setEnabled(installed);
        r.use->setChecked(used == id);
        r.badge->setText(used == id ? tr("IN USE") : QString());
        r.badge->setVisible(used == id);
        r.button->setText(busy ? tr("Stop") : tr("Choose File..."));
        r.button->setEnabled(busy || !local->isBusy());
        r.download->setVisible(busy);
    }

    for (const auto &m: LlmLocal::models()) {
        const Row r = mRows.value(m.id);
        if (!r.use) {
            continue;
        }
        const bool installed = LlmLocal::isInstalled(m.id);
        const bool busy = local->busyId() == m.id;
        const qint64 missing = LlmLocal::missingBytes(m.id);
        const bool started = !installed && missing < m.file.size;
        r.use->setEnabled(installed);
        r.use->setChecked(used == m.id);
        r.badge->setText(used == m.id ? tr("IN USE") : installed ? tr("DOWNLOADED") : QString());
        r.badge->setVisible(!r.badge->text().isEmpty());
        r.button->setText(busy ? tr("Stop") : installed ? tr("Remove") :
                          started ? tr("Continue, %1 left").arg(LlmLocal::sizeText(missing)) :
                                    tr("Download %1").arg(LlmLocal::sizeText(m.file.size)));
        r.button->setEnabled(busy || !local->isBusy());
        // The first model is the one to get when there is none
        r.button->setProperty("primary", !installed && !busy && used.isEmpty() && m.id == LlmLocal::models().first().id);
        r.button->style()->unpolish(r.button);
        r.button->style()->polish(r.button);
        r.download->setVisible(busy);
    }

    if (mSpeed) {
        mGpu->setChecked(LlmLocal::useGpu());
        mGpu->setEnabled(!mSpeed->isRunning()); // Changing it stops the servers
        mSpeedButton->setText(mSpeed->isRunning() ? tr("Stop") : tr("Compare GPU and CPU Speed"));
        mSpeedButton->setEnabled(!used.isEmpty());
        mSpeedButton->setToolTip(used.isEmpty() ? tr("For a model on this computer") :
                                                  tr("Runs the model once on each. That takes about a minute, and stops an "
                                                     "answer that is being written."));
        if (mSpeedModel != LlmLocal::path(LlmLocal::used())) {
            mSpeedText->clear();
        }
        mSpeedText->setVisible(!mSpeedText->text().isEmpty());
    }

    const bool isNone = LlmLocal::isNone();
    mNone->setChecked(isNone);
    mServer->setChecked(used.isEmpty() && !isNone);
    mServerSettings->setVisible(used.isEmpty() && !isNone);
    // A server that VESC Tool starts only runs after the first request
    mStartSettings->setVisible(mStart->isChecked());
    mTest->setVisible(!mStart->isChecked());
    showStatus(QString(), false);
}

void LlmModels::clicked(const QString &id)
{
    auto local = LlmLocal::instance();
    if (local->busyId() == id) {
        local->cancel();
        return;
    }

    if (id == LlmLocal::ownId()) {
        chooseFile();
        return;
    }

    if (LlmLocal::isInstalled(id)) {
        const auto m = LlmLocal::model(id);
        if (QMessageBox::question(this, tr("Remove Model"),
                                  tr("Remove %1 from this computer? That frees %2, and it has to be downloaded again to "
                                     "be used.").arg(m.name, LlmLocal::sizeText(m.file.size))) == QMessageBox::Yes) {
            const bool ok = local->remove(id);
            refresh();
            if (!ok) {
                showStatus(tr("Could not remove all files. Close other windows of VESC Tool and try again."), true);
            }
        }
        return;
    }

    local->download(id);
    // It can fail at once
    if (local->isBusy()) {
        refresh();
    }
}

void LlmModels::chooseFile()
{
    auto local = LlmLocal::instance();
    const QString path = QFileDialog::getOpenFileName(this, tr("Model File"), LlmLocal::ownFile(),
                                                      tr("Models (*.gguf)"));
    if (path.isEmpty()) {
        return;
    }

    const QString error = local->setOwnFile(path);
    if (error.isEmpty() && LlmLocal::program().isEmpty()) {
        // It is used when llama-server is there
        local->download(LlmLocal::ownId());
    } else if (error.isEmpty()) {
        local->setUsed(LlmLocal::ownId());
    }
    refresh();
    if (!error.isEmpty()) {
        showStatus(error, true);
    }
}

void LlmModels::showSpeed()
{
    const auto gpu = mSpeed->gpu();
    const auto cpu = mSpeed->cpu();
    auto line = [](const QString &name, const LlmSpeed::Result &r) {
        const auto number = [](double v) { return QLocale().toString(v, 'f', v < 20.0 ? 1 : 0); };
        return tr("%1: ").arg(name) + (r.isValid() ? tr("reads %1 and writes %2 tokens per second").
                                                     arg(number(r.read), number(r.write)) : r.error);
    };

    QStringList text;
    text.append(gpu.name.isEmpty() ? tr("No graphics card was found that the model can use.") :
                                     line(tr("Graphics card, %1").arg(gpu.name.toHtmlEscaped()), gpu));
    text.append(line(tr("Processor"), cpu));

    if (gpu.isValid() && cpu.isValid()) {
        const double g = gpu.questionSeconds();
        const double c = cpu.questionSeconds();
        text.append(tr("A question to the help takes about %1 s on the graphics card and %2 s on the processor.").
                    arg(qRound(g)).arg(qRound(c)));
        // The one that is used stays when there is not much of a difference
        if (qMin(g, c) < 0.9 * qMax(g, c) && LlmLocal::useGpu() != (g < c)) {
            text.append(g < c ? QString("<a href=\"gpu\">%1</a>").arg(tr("Use the graphics card")) :
                                QString("<a href=\"cpu\">%1</a>").arg(tr("Use the processor")));
        }
    } else if (cpu.isValid() && !gpu.name.isEmpty() && LlmLocal::useGpu()) {
        text.append(QString("<a href=\"cpu\">%1</a>").arg(tr("Use the processor")));
    }
    mSpeedText->setText(text.join("<br>"));
}
