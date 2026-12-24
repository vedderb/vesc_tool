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
#include "lispai.h"
#include "lispailocal.h"
#include "utility.h"
#include <QButtonGroup>
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPointer>
#include <QProgressBar>
#include <QPushButton>
#include <QRadioButton>
#include <QScreen>
#include <QScrollArea>
#include <QSettings>
#include <QSpinBox>
#include <QStyle>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

// The width of the mark of a radio button with its gap, for text that is in line with the name after it
static const int kIndent = 26;

static const char *kDefaultUrl = "http://127.0.0.1:8080";

static QLabel *newLabel(const char *kind)
{
    auto label = new QLabel;
    label->setWordWrap(true);
    if (kind) {
        label->setProperty(kind, true);
    }
    return label;
}

void LispAiModels::open(QWidget *parent)
{
    static QPointer<LispAiModels> window;
    if (!window) {
        window = new LispAiModels(parent->window());
        window->setAttribute(Qt::WA_DeleteOnClose);
    }
    window->show();
    window->raise();
    window->activateWindow();
}

LispAiModels::LispAiModels(QWidget *parent) : QDialog(parent)
{
    setWindowTitle(tr("Language Model"));
    auto local = LispAiLocal::instance();

    auto title = new QLabel(tr("Language Model"));
    title->setProperty("dialogTitle", true);
    auto about = newLabel("muted");
    QString text = tr("Writes LispBM code in the Lisp Assistant and answers questions in the help panel.");
    if (LispAiLocal::isSupported()) {
        text += " " + tr("A model on this computer works without internet after the download, and nothing that you "
                         "write leaves the computer.");
    }
    about->setText(text);

    auto window = new QVBoxLayout(this);
    window->setContentsMargins(20, 18, 20, 16);
    window->setSpacing(10);
    window->addWidget(title);
    window->addWidget(about);
    window->addSpacing(6);

    // For small screens
    mScroll = new QScrollArea;
    mScroll->setWidgetResizable(true);
    mScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    mScroll->setWidget(new QWidget);
    mScroll->setFixedHeight(100);
    window->addWidget(mScroll);
    auto layout = new QVBoxLayout(mScroll->widget());
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(10);

    auto group = new QButtonGroup(this);
    QList<LispAiLocal::Model> models;
    if (LispAiLocal::isSupported()) {
        models = LispAiLocal::models();
        models.append({LispAiLocal::ownId(), tr("Own model file"), QString(), 0, {}});
    }
    for (const auto &m: models) {
        const QString id = m.id;
        Row r;
        r.use = new QRadioButton(m.name);
        r.use->setToolTip(tr("Use this model"));
        r.badge = new QLabel;
        r.button = new QPushButton;
        r.button->setAutoDefault(false);
        r.info = newLabel("muted");
        r.info->setText(m.info);
        group->addButton(r.use);
        auto card = addCard(layout, r.use, r.badge, r.button, r.info);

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

    mServer = new QRadioButton(mRows.isEmpty() ? tr("Server") : tr("Another server"));
    mServer->setToolTip(tr("Use a model on a server"));
    auto serverInfo = newLabel("muted");
    serverInfo->setText(tr("Any OpenAI-compatible server, such as llama-server of llama.cpp, Ollama or LM Studio."));
    group->addButton(mServer);
    addCard(layout, mServer, nullptr, nullptr, serverInfo)->addWidget(serverSettings());
    connect(mServer, &QRadioButton::clicked, this, [local]() { local->setUsed(QString()); });

    mMore = new QToolButton;
    mMore->setText(tr("More settings"));
    mMore->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    mMore->setArrowType(Qt::RightArrow);
    mMore->setCheckable(true);
    layout->addWidget(mMore);
    layout->addWidget(moreSettings());
    layout->addStretch();
    connect(mMore, &QToolButton::toggled, this, [this](bool checked) {
        mMore->setArrowType(checked ? Qt::DownArrow : Qt::RightArrow);
        mMoreSettings->setVisible(checked);
        fit();
        if (checked) {
            QTimer::singleShot(0, this, [this]() { mScroll->ensureWidgetVisible(mMoreSettings); });
        }
    });

    mStatus = newLabel("muted");
    mStatus->setTextInteractionFlags(Qt::TextSelectableByMouse);
    auto buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    // The accent is for the download
    buttons->button(QDialogButtonBox::Close)->setProperty("plainDefault", true);
    window->addStretch();
    window->addWidget(mStatus);
    window->addSpacing(4);
    window->addWidget(buttons);

    // A text is used when the cursor leaves its field, which it does not have to when the window is closed
    connect(this, &QDialog::finished, this, &LispAiModels::save);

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

QWidget *LispAiModels::serverSettings()
{
    QSettings s;
    auto edit = [this, &s](const QString &key, const QString &def = QString()) {
        auto res = new QLineEdit(s.value(key, def).toString());
        connect(res, &QLineEdit::editingFinished, this, &LispAiModels::save);
        return res;
    };
    auto browse = [this](QLineEdit *edit, const QString &filter) {
        auto button = new QPushButton("...");
        button->setAutoDefault(false);
        button->setMaximumWidth(40);
        connect(button, &QPushButton::clicked, this, [this, edit, filter]() {
            const QString path = QFileDialog::getOpenFileName(this, tr("Choose File"),
                                                              QFileInfo(edit->text()).absolutePath(), filter);
            if (!path.isEmpty()) {
                edit->setText(path);
                save();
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
    mName->setPlaceholderText(tr("Not needed for llama-server"));
    mKey = edit("lispAi/apiKey");
    mKey->setEchoMode(QLineEdit::Password);
    mKey->setPlaceholderText(tr("Only for servers that need one"));
    mKey->setToolTip(tr("Stored in the settings of VESC Tool as plain text"));

    mStart = new QCheckBox(tr("Start llama-server when the address is on this computer"));
    mStart->setChecked(s.value("lispAi/startServer", false).toBool());
    connect(mStart, &QCheckBox::clicked, this, [this]() {
        save();
        update();
    });
    mProgram = edit("lispAi/serverPath", "llama-server");
    mFile = edit("lispAi/modelPath");
    mFile->setPlaceholderText(tr("GGUF file"));
    mArguments = edit("lispAi/serverArgs", "-c 8192");
    mArguments->setToolTip(tr("More arguments for llama-server, such as -ngl 99 to run the model on the GPU"));

    auto testButton = new QPushButton(tr("Test Connection"));
    testButton->setAutoDefault(false);
    auto testLabel = newLabel("muted");
    auto net = new QNetworkAccessManager(this);
    connect(testButton, &QPushButton::clicked, this, [this, net, testLabel]() {
        save();
        QNetworkRequest req(QUrl(LispAiClient::settingUrl() + "/v1/models"));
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
            fit();
        });
    });

    mStartSettings = new QWidget;
    auto start = new QFormLayout(mStartSettings);
    start->setContentsMargins(0, 0, 0, 0);
    start->addRow(tr("Program"), browse(mProgram, tr("All files (*)")));
    start->addRow(tr("Model file"), browse(mFile, tr("GGUF files (*.gguf);;All files (*)")));
    start->addRow(tr("Arguments"), mArguments);

    mTest = new QWidget;
    auto test = new QHBoxLayout(mTest);
    test->setContentsMargins(0, 0, 0, 0);
    test->addWidget(testButton);
    test->addWidget(testLabel, 1);

    mServerSettings = new QWidget;
    auto form = new QFormLayout(mServerSettings);
    form->setContentsMargins(kIndent, 6, 0, 0);
    form->addRow(tr("Address"), mUrl);
    form->addRow(tr("Model name"), mName);
    form->addRow(tr("API key"), mKey);
    form->addRow(mStart);
    form->addRow(mStartSettings);
    form->addRow(mTest);
    // The fields of both forms are in line
    start->labelForField(mArguments)->setMinimumWidth(form->labelForField(mName)->sizeHint().width());
    return mServerSettings;
}

QWidget *LispAiModels::moreSettings()
{
    QSettings s;
    auto number = [this](QSpinBox *box, int min, int max, int value) {
        box->setRange(min, max);
        box->setValue(value);
        connect(box, QOverload<int>::of(&QSpinBox::valueChanged), this, &LispAiModels::save);
    };

    mGpu = new QCheckBox(tr("Use the graphics card when there is one"));
    mGpu->setToolTip(tr("For a model on this computer. Turn this off if the graphics card has too little memory or makes "
                        "trouble."));
    mGpu->setChecked(LispAiLocal::useGpu());
    mGpu->setVisible(!mRows.isEmpty());
    connect(mGpu, &QCheckBox::clicked, this, [](bool checked) { LispAiLocal::instance()->setUseGpu(checked); });

    // Which one is faster depends on both. The graphics of a laptop can be slower than its processor.
    mSpeed = new LispAiSpeed(this);
    mSpeedButton = new QPushButton;
    mSpeedButton->setAutoDefault(false);
    mSpeedText = newLabel("muted");
    mSpeedText->setTextInteractionFlags(Qt::TextBrowserInteraction);
    auto speed = new QWidget;
    speed->setVisible(!mRows.isEmpty());
    auto speedLayout = new QVBoxLayout(speed);
    speedLayout->setContentsMargins(0, 0, 0, 4);
    speedLayout->addWidget(mSpeedButton, 0, Qt::AlignLeft);
    speedLayout->addWidget(mSpeedText);
    connect(mSpeedButton, &QPushButton::clicked, this, [this]() {
        mSpeedText->clear();
        if (mSpeed->isRunning()) {
            mSpeed->stop();
        } else {
            const auto used = LispAiLocal::used();
            mSpeedModel = LispAiLocal::path(used);
            mSpeed->start();
        }
        update();
    });
    connect(mSpeed, &LispAiSpeed::status, this, [this](const QString &text) {
        mSpeedText->setText(text);
        fit();
    });
    connect(mSpeed, &LispAiSpeed::finished, this, [this]() {
        showSpeed();
        update();
    });
    connect(mSpeedText, &QLabel::linkActivated, this, [this](const QString &link) {
        LispAiLocal::instance()->setUseGpu(link == "gpu");
        showSpeed();
        update();
    });

    mNoThinking = new QCheckBox(tr("Ask models that think before answering not to"));
    mNoThinking->setToolTip(tr("Small models can think for thousands of words even about simple requests, which takes "
                               "minutes and often does not get to an answer."));
    mNoThinking->setChecked(s.value("lispAi/noThinking", true).toBool());
    connect(mNoThinking, &QCheckBox::clicked, this, &LispAiModels::save);

    mCFunctions = new QCheckBox(tr("Ask for functions that only calculate in C too"));
    mCFunctions->setToolTip(tr("Small models make fewer mistakes in C. VESC Tool translates the function to LispBM and "
                               "uses it instead of the first answer. That takes one more request."));
    mCFunctions->setChecked(s.value("lispAi/cFunctions", true).toBool());
    connect(mCFunctions, &QCheckBox::clicked, this, &LispAiModels::save);

    mMaxTokens = new QSpinBox;
    mMaxTokens->setSuffix(tr(" tokens"));
    number(mMaxTokens, 128, 32768, s.value("lispAi/maxTokens", 1500).toInt());

    mTemperature = new QDoubleSpinBox;
    mTemperature->setRange(0.0, 2.0);
    mTemperature->setSingleStep(0.1);
    mTemperature->setValue(s.value("lispAi/temperature", 0.2).toDouble());
    mTemperature->setToolTip(tr("How much the code of the Lisp Assistant varies between answers to the same request. Low "
                                "values are better for code."));
    connect(mTemperature, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, &LispAiModels::save);

    mContext = new QSpinBox;
    mContext->setSingleStep(1000);
    mContext->setSuffix(tr(" characters"));
    mContext->setToolTip(tr("How much documentation and example code the Lisp Assistant puts in a prompt. More helps the "
                            "model, but makes the answer start later and needs a larger context (-c) in the server."));
    number(mContext, 0, 100000, s.value("lispAi/contextChars", 6000).toInt());

    mFixes = new QSpinBox;
    mFixes->setToolTip(tr("How many times the Lisp Assistant asks the model to fix code in which the check finds errors"));
    number(mFixes, 0, 5, s.value("lispAi/fixAttempts", 2).toInt());

    mMoreSettings = new QFrame;
    mMoreSettings->setProperty("card", true);
    mMoreSettings->hide();
    auto form = new QFormLayout(mMoreSettings);
    form->setContentsMargins(14, 12, 12, 12);
    form->addRow(mGpu);
    form->addRow(speed);
    form->addRow(mNoThinking);
    form->addRow(mCFunctions);
    form->addRow(tr("Longest answer"), mMaxTokens);
    form->addRow(tr("Temperature for code"), mTemperature);
    form->addRow(tr("Reference for code"), mContext);
    form->addRow(tr("Attempts to fix code"), mFixes);
    return mMoreSettings;
}

// Only what is different, so that the defaults can change and an empty choice stays one
void LispAiModels::save()
{
    QSettings s;
    auto set = [&s](const QString &key, const QVariant &value, const QVariant &def = QString()) {
        const bool differs = s.value(key, def).toString() != value.toString();
        if (differs) {
            s.setValue(key, value);
        }
        return differs;
    };

    const QString url = mUrl->text().trimmed();
    bool server = set("lispAi/url", url.isEmpty() ? kDefaultUrl : url, kDefaultUrl);
    server |= set("lispAi/model", mName->text().trimmed());
    server |= set("lispAi/apiKey", mKey->text().trimmed());
    server |= set("lispAi/startServer", mStart->isChecked(), false);
    server |= set("lispAi/serverPath", mProgram->text().trimmed(), "llama-server");
    server |= set("lispAi/modelPath", mFile->text().trimmed());
    server |= set("lispAi/serverArgs", mArguments->text().trimmed(), "-c 8192");

    set("lispAi/noThinking", mNoThinking->isChecked(), true);
    set("lispAi/cFunctions", mCFunctions->isChecked(), true);
    set("lispAi/maxTokens", mMaxTokens->value(), 1500);
    set("lispAi/temperature", mTemperature->value(), 0.2);
    set("lispAi/contextChars", mContext->value(), 6000);
    set("lispAi/fixAttempts", mFixes->value(), 2);

    if (server) {
        emit LispAiLocal::instance()->changed();
    }
}

void LispAiModels::showError(const QString &error)
{
    mStatus->setText(QString("<span style=\"color:%1\">%2</span>")
                     .arg(Utility::getAppHexColor("dangerText"), error.toHtmlEscaped().replace('\n', "<br>")));
    fit();
}

void LispAiModels::update()
{
    auto local = LispAiLocal::instance();
    const QString used = LispAiLocal::used().id;

    if (mRows.contains(LispAiLocal::ownId())) {
        const QString id = LispAiLocal::ownId();
        const Row r = mRows.value(id);
        const bool installed = LispAiLocal::isInstalled(id);
        const bool busy = local->busyId() == id;
        QString text = tr("Another model in the GGUF format that is on this computer, for example from Hugging Face.");
        if (LispAiLocal::program().isEmpty()) {
            text += " " + tr("The program that runs it is downloaded first, %1.").
                    arg(LispAiLocal::sizeText(LispAiLocal::server().size));
        }
        if (installed) {
            text = QString("%1, %2").arg(QDir::toNativeSeparators(LispAiLocal::ownFile()),
                                         LispAiLocal::sizeText(LispAiLocal::model(id).file.size));
        }
        if (!LispAiLocal::ownFile().isEmpty() && !QFile::exists(LispAiLocal::ownFile())) {
            text = tr("%1 is gone.").arg(QDir::toNativeSeparators(LispAiLocal::ownFile())) + " " + text;
        }
        r.info->setText(text.toHtmlEscaped());
        r.use->setEnabled(installed);
        r.use->setChecked(used == id);
        r.badge->setText(used == id ? tr("IN USE") : QString());
        r.badge->setVisible(used == id);
        r.button->setText(busy ? tr("Stop") : tr("Choose File..."));
        r.button->setEnabled(busy || !local->isBusy());
        r.download->setVisible(busy);
    }

    for (const auto &m: LispAiLocal::models()) {
        const Row r = mRows.value(m.id);
        if (!r.use) {
            continue;
        }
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

    mGpu->setChecked(LispAiLocal::useGpu());
    mSpeedButton->setText(mSpeed->isRunning() ? tr("Stop") : tr("Compare GPU and CPU Speed"));
    mSpeedButton->setEnabled(!used.isEmpty());
    mSpeedButton->setToolTip(used.isEmpty() ? tr("For a model on this computer") :
                                              tr("Runs the model once on each. That takes about a minute, and stops an "
                                                 "answer that is being written."));
    if (mSpeedModel != LispAiLocal::path(LispAiLocal::used())) {
        mSpeedText->clear();
    }
    mSpeedText->setVisible(!mSpeedText->text().isEmpty());

    mServer->setChecked(used.isEmpty());
    mServerSettings->setVisible(used.isEmpty());
    // A server that VESC Tool starts only runs after the first request
    mStartSettings->setVisible(mStart->isChecked());
    mTest->setVisible(!mStart->isChecked());
    mStatus->setText(mRows.isEmpty() ? QString() :
                                       tr("Folder: %1").arg(QDir::toNativeSeparators(LispAiLocal::dir())));
    fit();
}

// As high as what it shows, such as the part of a download, as long as the screen has room for that
void LispAiModels::fit()
{
    auto content = mScroll->widget()->layout();
    content->activate();
    layout()->activate();
    const int height = content->totalHeightForWidth(mScroll->width());
    const int rest = layout()->totalHeightForWidth(width()) - mScroll->height();
    // At once, as another height in between would take it back to the top
    mScroll->setFixedHeight(qMin(height, qMax(screen()->availableGeometry().height() * 9 / 10 - rest, 100)));
    layout()->activate();
    setMinimumHeight(layout()->totalHeightForWidth(width()));
    resize(width(), minimumHeight());
}

// Enter is for the field that is written in, and not for Close
void LispAiModels::keyPressEvent(QKeyEvent *event)
{
    if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) &&
            (qobject_cast<QLineEdit*>(focusWidget()) || qobject_cast<QAbstractSpinBox*>(focusWidget()))) {
        event->accept();
        return;
    }
    QDialog::keyPressEvent(event);
}

void LispAiModels::clicked(const QString &id)
{
    auto local = LispAiLocal::instance();
    if (local->busyId() == id) {
        local->cancel();
        return;
    }

    if (id == LispAiLocal::ownId()) {
        chooseFile();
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

void LispAiModels::chooseFile()
{
    auto local = LispAiLocal::instance();
    const QString path = QFileDialog::getOpenFileName(this, tr("Model File"), LispAiLocal::ownFile(),
                                                      tr("Models (*.gguf)"));
    if (path.isEmpty()) {
        return;
    }

    const QString error = local->setOwnFile(path);
    if (error.isEmpty() && LispAiLocal::program().isEmpty()) {
        // It is used when llama-server is there
        local->download(LispAiLocal::ownId());
    } else if (error.isEmpty()) {
        local->setUsed(LispAiLocal::ownId());
    }
    update();
    if (!error.isEmpty()) {
        showError(error);
    }
}

void LispAiModels::showSpeed()
{
    const auto gpu = mSpeed->gpu();
    const auto cpu = mSpeed->cpu();
    auto line = [](const QString &name, const LispAiSpeed::Result &r) {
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
        if (qMin(g, c) < 0.9 * qMax(g, c) && LispAiLocal::useGpu() != (g < c)) {
            text.append(g < c ? QString("<a href=\"gpu\">%1</a>").arg(tr("Use the graphics card")) :
                                QString("<a href=\"cpu\">%1</a>").arg(tr("Use the processor")));
        }
    } else if (cpu.isValid() && !gpu.name.isEmpty() && LispAiLocal::useGpu()) {
        text.append(QString("<a href=\"cpu\">%1</a>").arg(tr("Use the processor")));
    }
    mSpeedText->setText(text.join("<br>"));
}
