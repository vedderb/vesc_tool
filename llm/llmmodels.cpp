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
#include "llmhelplog.h"
#include "llmlocal.h"
#include "utility.h"
#include <QButtonGroup>
#include <QCheckBox>
#include <QDate>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QFrame>
#include <QGridLayout>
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
#include <QStackedWidget>
#include <QStandardPaths>
#include <QStyle>
#include <QTabBar>
#include <QTimer>
#include <QVBoxLayout>

// The width of the mark of a radio button with its gap, for text that is in line with the name after it
static const int kIndent = 26;

// The lowest page, and the highest window before its pages scroll
static const int kMinPageHeight = 160;
static const int kMaxHeight = 620;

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

// The file to write, or nothing when that was canceled
static QString askForFile(QWidget *parent, const QString &title, const QString &name, const QString &ending,
                          const QString &filter)
{
    const QString file = name + "_" + QDate::currentDate().toString("yyyy-MM-dd") + ending;
    QString path = QFileDialog::getSaveFileName(parent, title,
            QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)).filePath(file), filter);
    if (!path.isEmpty() && !path.endsWith(ending, Qt::CaseInsensitive)) {
        path += ending;
    }
    return path;
}

bool LlmModels::exportHelp(QWidget *parent, QString *message)
{
    int questions = 0, reports = 0;
    LlmHelpLog::count(&questions, &reports);
    if (questions + reports == 0) {
        *message = tr("There are no questions to the help in the log, and no feedback");
        return false;
    }

    const QString path = askForFile(parent, tr("Export Help Questions and Feedback"), "vesc_tool_help", ".txt",
                                    tr("Text files (*.txt)"));
    if (path.isEmpty()) {
        return true;
    }
    const bool ok = LlmHelpLog::exportText(path);
    *message = (ok ? tr("The questions and the feedback are in %1") : tr("Could not write %1")).
            arg(QDir::toNativeSeparators(path));
    return ok;
}

void LlmModels::open(QWidget *parent)
{
    static QPointer<LlmModels> window;
    if (!window) {
        window = new LlmModels(parent->window());
        window->setAttribute(Qt::WA_DeleteOnClose);
    }
    window->show();
    window->raise();
    window->activateWindow();
}

LlmModels::LlmModels(QWidget *parent) : QDialog(parent)
{
    setWindowTitle(tr("Language Model"));
    auto local = LlmLocal::instance();

    auto title = new QLabel(tr("Language Model"));
    title->setProperty("dialogTitle", true);
    auto about = newLabel("muted");
    QString text = tr("Writes LispBM code, answers questions and checks spelling.");
    if (LlmLocal::isSupported()) {
        text += " " + tr("A model on this computer works without internet, and nothing that you write leaves the "
                         "computer.");
    }
    about->setText(text);

    auto window = new QVBoxLayout(this);
    window->setContentsMargins(20, 18, 20, 16);
    window->setSpacing(10);
    window->addWidget(title);
    window->addWidget(about);

    mTabs = new QTabBar;
    mTabs->setDrawBase(false);
    mTabs->setExpanding(false);
    window->addWidget(mTabs);
    mPages = new QStackedWidget;
    mPages->setMinimumHeight(kMinPageHeight);
    window->addWidget(mPages, 1);
    connect(mTabs, &QTabBar::currentChanged, mPages, &QStackedWidget::setCurrentIndex);
    auto layout = addPage(tr("Model"));

    auto group = new QButtonGroup(this);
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
    serverInfo->setText(tr("OpenAI-compatible, such as llama-server, Ollama or LM Studio."));
    group->addButton(mServer);
    addCard(layout, mServer, nullptr, nullptr, serverInfo)->addWidget(serverSettings());
    connect(mServer, &QRadioButton::clicked, this, [this, local]() {
        local->setUsed(QString());
        scrollTo(mServerSettings);
    });

    layout->addStretch();

    layout = addPage(tr("Settings"));
    layout->addWidget(moreSettings());
    if (!mRows.isEmpty()) {
        auto folder = newLabel("muted");
        folder->setTextInteractionFlags(Qt::TextSelectableByMouse);
        folder->setText(tr("Folder of the models: %1").arg(QDir::toNativeSeparators(LlmLocal::dir())));
        layout->addWidget(folder);
    }
    layout->addStretch();

    layout = addPage(tr("Log"));
    layout->addWidget(logSettings());
    auto logFolder = newLabel("muted");
    logFolder->setTextInteractionFlags(Qt::TextSelectableByMouse);
    logFolder->setText(tr("The files stay on this computer, in %1. The oldest are removed when there is more than 200 MB.")
                       .arg(QDir::toNativeSeparators(LlmLog::dir())));
    layout->addWidget(logFolder);
    layout->addStretch();
    // Requests are made while the window is open
    connect(mTabs, &QTabBar::currentChanged, this, &LlmModels::showLog);
    auto logTimer = new QTimer(this);
    connect(logTimer, &QTimer::timeout, this, [this]() {
        if (mLogText->isVisible()) {
            showLog();
        }
    });
    logTimer->start(2000);

    mStatus = newLabel("muted");
    mStatus->setTextInteractionFlags(Qt::TextSelectableByMouse);
    auto buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    // The accent is for the download
    buttons->button(QDialogButtonBox::Close)->setProperty("plainDefault", true);
    auto bottom = new QHBoxLayout;
    bottom->setSpacing(12);
    bottom->addWidget(mStatus, 1);
    bottom->addWidget(buttons, 0, Qt::AlignBottom);
    window->addLayout(bottom);

    // A text is used when the cursor leaves its field, which it does not have to when the window is closed
    connect(this, &QDialog::finished, this, &LlmModels::save);

    connect(local, &LlmLocal::changed, this, &LlmModels::update);
    connect(local, &LlmLocal::progress, this, [this, local](const QString &text, double part) {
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
    connect(local, &LlmLocal::finished, this, [this](const QString &id, const QString &error) {
        update();
        if (!error.isEmpty()) {
            showError(error);
        } else if (LlmLocal::isInstalled(id)) {
            mStatus->setText(tr("%1 is ready and is used now. It starts with the first request, which takes a bit "
                                "longer.").arg(LlmLocal::model(id).name));
        }
    });

    // The page that is not shown yet has its fonts too then, which its height depends on
    for (auto w: findChildren<QWidget*>()) {
        w->ensurePolished();
    }
    resize(620, 100);
    update();
}

// A tab with a page that scrolls when it is higher than the window
QVBoxLayout *LlmModels::addPage(const QString &name)
{
    auto scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setWidget(new QWidget);
    mPages->addWidget(scroll);
    mTabs->addTab(name);
    auto layout = new QVBoxLayout(scroll->widget());
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(8);
    return layout;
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

QWidget *LlmModels::serverSettings()
{
    QSettings s;
    auto edit = [this, &s](const QString &key, const QString &def = QString()) {
        auto res = new QLineEdit(s.value(key, def).toString());
        connect(res, &QLineEdit::editingFinished, this, &LlmModels::save);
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
    mName->setPlaceholderText(tr("Not for llama-server"));
    mName->setToolTip(tr("Which model of the server to use. llama-server only has one and does not need it."));
    mKey = edit("lispAi/apiKey");
    mKey->setEchoMode(QLineEdit::Password);
    mKey->setPlaceholderText(tr("If it needs one"));
    mKey->setToolTip(tr("Stored in the settings of VESC Tool as plain text"));

    mStart = new QCheckBox(tr("Start llama-server when the address is on this computer"));
    mStart->setChecked(s.value("lispAi/startServer", false).toBool());
    connect(mStart, &QCheckBox::clicked, this, [this]() {
        save();
        update();
        scrollTo(mServerSettings);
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
            fit();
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
    grid->addWidget(mKey, 1, 3);
    grid->addWidget(mStart, 2, 0, 1, 4);
    grid->addWidget(mStartSettings, 3, 0, 1, 4);
    grid->addWidget(mTest, 4, 0, 1, 4);
    grid->setColumnStretch(1, 1);
    grid->setColumnStretch(3, 1);
    // The fields of both are in line
    fileLabel->setMinimumWidth(nameLabel->sizeHint().width());
    return mServerSettings;
}

QWidget *LlmModels::moreSettings()
{
    QSettings s;
    auto number = [this](QSpinBox *box, int min, int max, int value) {
        box->setRange(min, max);
        box->setValue(value);
        connect(box, QOverload<int>::of(&QSpinBox::valueChanged), this, &LlmModels::save);
    };

    mGpu = new QCheckBox(tr("Use the graphics card"));
    mGpu->setToolTip(tr("For a model on this computer, when there is a graphics card. Turn this off if the card has too "
                        "little memory or makes trouble."));
    mGpu->setChecked(LlmLocal::useGpu());
    connect(mGpu, &QCheckBox::clicked, this, [](bool checked) { LlmLocal::instance()->setUseGpu(checked); });

    // Which one is faster depends on both. The graphics of a laptop can be slower than its processor.
    mSpeed = new LlmSpeed(this);
    mSpeedButton = new QPushButton;
    mSpeedButton->setAutoDefault(false);
    mSpeedText = newLabel("muted");
    mSpeedText->setTextInteractionFlags(Qt::TextBrowserInteraction);
    auto speed = new QWidget;
    if (mRows.isEmpty()) {
        speed->hide();
    }
    auto speedLayout = new QVBoxLayout(speed);
    speedLayout->setContentsMargins(0, 0, 0, 0);
    auto gpuRow = new QHBoxLayout;
    gpuRow->addWidget(mGpu);
    gpuRow->addStretch();
    gpuRow->addWidget(mSpeedButton);
    speedLayout->addLayout(gpuRow);
    speedLayout->addWidget(mSpeedText);
    connect(mSpeedButton, &QPushButton::clicked, this, [this]() {
        mSpeedText->clear();
        if (mSpeed->isRunning()) {
            mSpeed->stop();
        } else {
            const auto used = LlmLocal::used();
            mSpeedModel = LlmLocal::path(used);
            mSpeed->start();
        }
        update();
    });
    connect(mSpeed, &LlmSpeed::status, this, [this](const QString &text) {
        mSpeedText->setText(text);
        fit();
    });
    connect(mSpeed, &LlmSpeed::finished, this, [this]() {
        showSpeed();
        update();
    });
    connect(mSpeedText, &QLabel::linkActivated, this, [this](const QString &link) {
        LlmLocal::instance()->setUseGpu(link == "gpu");
        showSpeed();
        update();
    });

    mNoThinking = new QCheckBox(tr("Ask models that think before answering not to"));
    mNoThinking->setToolTip(tr("Small models can think for thousands of words even about simple requests, which takes "
                               "minutes and often does not get to an answer."));
    mNoThinking->setChecked(s.value("lispAi/noThinking", true).toBool());
    connect(mNoThinking, &QCheckBox::clicked, this, &LlmModels::save);

    mCFunctions = new QCheckBox(tr("Ask for functions that only calculate in C too"));
    mCFunctions->setToolTip(tr("Small models make fewer mistakes in C. VESC Tool translates the function to LispBM and "
                               "uses it instead of the first answer. That takes one more request."));
    mCFunctions->setChecked(s.value("lispAi/cFunctions", true).toBool());
    connect(mCFunctions, &QCheckBox::clicked, this, &LlmModels::save);

    mSpelling = new QCheckBox(tr("Check the spelling of comments and package descriptions"));
    mSpelling->setToolTip(tr("What you type is checked after a short pause when the model is running. Check Spelling in the "
                             "right-click menu checks everything, and Check Program checks all files of a program. The Lisp "
                             "Assistant and the help go first."));
    mSpelling->setChecked(s.value("lispAi/spelling", true).toBool());
    connect(mSpelling, &QCheckBox::clicked, this, &LlmModels::save);

    mMaxTokens = new QSpinBox;
    mMaxTokens->setSuffix(tr(" tokens"));
    number(mMaxTokens, 128, 32768, s.value("lispAi/maxTokens", 1500).toInt());

    mTemperature = new QDoubleSpinBox;
    mTemperature->setRange(0.0, 2.0);
    mTemperature->setSingleStep(0.1);
    mTemperature->setValue(s.value("lispAi/temperature", 0.2).toDouble());
    mTemperature->setToolTip(tr("How much the code of the Lisp Assistant varies between answers to the same request. Low "
                                "values are better for code."));
    connect(mTemperature, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, &LlmModels::save);

    mContext = new QSpinBox;
    mContext->setSingleStep(1000);
    mContext->setSuffix(tr(" characters"));
    mContext->setToolTip(tr("How much documentation and example code the Lisp Assistant puts in a prompt. More helps the "
                            "model, but makes the answer start later and needs a larger context (-c) in the server."));
    number(mContext, 0, 100000, s.value("lispAi/contextChars", 6000).toInt());

    mFixes = new QSpinBox;
    mFixes->setToolTip(tr("How many times the Lisp Assistant asks the model to fix code in which the check finds errors"));
    number(mFixes, 0, 5, s.value("lispAi/fixAttempts", 2).toInt());

    auto card = new QFrame;
    card->setProperty("card", true);
    auto form = new QFormLayout(card);
    form->setContentsMargins(14, 8, 10, 10);
    form->addRow(speed);
    form->addRow(mNoThinking);
    form->addRow(mCFunctions);
    form->addRow(mSpelling);
    form->addRow(tr("Longest answer"), mMaxTokens);
    form->addRow(tr("Temperature for code"), mTemperature);
    form->addRow(tr("Reference for code"), mContext);
    form->addRow(tr("Attempts to fix code"), mFixes);
    return card;
}

// If a log is kept of what the model is asked and what it answers. Below that is how much there is of it and of the
// reports, which need no model, and what removes them or writes them to a file that can be sent to someone.
QWidget *LlmModels::logSettings()
{
    mLog = new QCheckBox(tr("Keep a log of what the language model is asked and what it answers"));
    mLog->setChecked(LlmLog::enabled());
    // LISPAI_LOG decides for the run that has it
    mLog->setEnabled(!qEnvironmentVariableIsSet("LISPAI_LOG"));
    connect(mLog, &QCheckBox::clicked, this, [](bool checked) { LlmLog::setEnabled(checked); });

    auto info = newLabel("muted");
    info->setContentsMargins(kIndent, 0, 0, 0);
    info->setText(tr("For finding out why an answer was not good. The log has your requests and questions, the code "
                     "and documentation that went with them, and the answers. The key of a server is never in it."));

    auto filesTitle = new QLabel(tr("Saved files"));
    filesTitle->setProperty("cardTitle", true);
    auto filesInfo = newLabel("muted");
    filesInfo->setText(tr("What you write with \"Feedback\" in the help is always saved, also without a "
                          "language model and when the log is off. It is in Help, with the questions to the help. Code "
                          "has what the Lisp Assistant was asked."));
    auto files = new QGridLayout;
    files->setContentsMargins(0, 8, 0, 0);
    files->setHorizontalSpacing(12);
    files->setVerticalSpacing(8);
    files->setColumnStretch(1, 1);
    auto addFiles = [files](const QString &name, const QString &button, QLabel **text, QPushButton **save,
                            QPushButton **clear) {
        *text = new QLabel;
        *save = new QPushButton(button);
        (*save)->setAutoDefault(false);
        *clear = new QPushButton(tr("Clear"));
        (*clear)->setAutoDefault(false);
        const int row = files->rowCount();
        files->addWidget(new QLabel(name), row, 0);
        files->addWidget(*text, row, 1);
        files->addWidget(*save, row, 2);
        files->addWidget(*clear, row, 3);
    };
    addFiles(tr("Code"), tr("Export as Zip..."), &mLogCodeText, &mLogCodeExport, &mLogCodeClear);
    addFiles(tr("Help"), tr("Export as Text..."), &mLogHelpText, &mLogHelpExport, &mLogHelpClear);
    addFiles(tr("All"), tr("Export as Zip..."), &mLogText, &mLogExport, &mLogClear);

    auto exportZip = [this](const QString &title, const QString &name, const QStringList &names) {
        const QString path = askForFile(this, title, name, ".zip", tr("Zip files (*.zip)"));
        if (path.isEmpty()) {
            return;
        }
        if (LlmLog::exportZip(path, names)) {
            mStatus->setText(tr("The log is in %1").arg(QDir::toNativeSeparators(path)));
            fit();
        } else {
            showError(tr("Could not write %1").arg(QDir::toNativeSeparators(path)));
        }
    };
    connect(mLogExport, &QPushButton::clicked, this, [exportZip]() {
        exportZip(tr("Export Log"), "vesc_tool_log", LlmLog::files());
    });
    connect(mLogCodeExport, &QPushButton::clicked, this, [exportZip]() {
        exportZip(tr("Export Code Questions"), "vesc_tool_code_questions", LlmLog::files(LlmLog::Code));
    });
    connect(mLogHelpExport, &QPushButton::clicked, this, [this]() {
        QString message;
        if (!exportHelp(this, &message)) {
            showError(message);
        } else if (!message.isEmpty()) {
            mStatus->setText(message);
            fit();
        }
    });

    // The files are listed after the question, as a request can add one while it is open
    auto addClear = [this](QPushButton *button, const QString &title, const QString &question, bool hasReports,
                           QStringList (*names)()) {
        connect(button, &QPushButton::clicked, this, [=]() {
            int questions = 0, reports = 0;
            LlmHelpLog::count(&questions, &reports);
            QString text = question;
            if (hasReports && reports > 0) {
                text += "\n\n" + tr("Your feedback on the help is removed too.");
            }
            if (QMessageBox::question(this, title, text) == QMessageBox::Yes) {
                LlmLog::clear(names());
                mStatus->clear();
                showLog();
            }
        });
    };
    addClear(mLogCodeClear, tr("Clear Code Questions"), tr("Remove the code questions from the log?"), false,
             []() { return LlmLog::files(LlmLog::Code); });
    addClear(mLogHelpClear, tr("Clear Help Questions"), tr("Remove the help questions from the log?"), true,
             []() { return LlmLog::files(LlmLog::Help); });
    addClear(mLogClear, tr("Clear Log"), tr("Remove all files of the log from this computer?"), true,
             []() { return LlmLog::files(); });

    auto page = new QWidget;
    auto cards = new QVBoxLayout(page);
    cards->setContentsMargins(0, 0, 0, 0);
    cards->setSpacing(8);
    auto newCard = [cards]() {
        auto card = new QFrame;
        card->setProperty("card", true);
        auto layout = new QVBoxLayout(card);
        layout->setContentsMargins(14, 8, 10, 10);
        layout->setSpacing(1);
        cards->addWidget(card);
        return layout;
    };
    auto layout = newCard();
    layout->addWidget(mLog);
    layout->addWidget(info);
    layout = newCard();
    layout->addWidget(filesTitle);
    layout->addWidget(filesInfo);
    layout->addLayout(files);
    showLog();
    return page;
}

void LlmModels::showLog()
{
    auto show = [](const QStringList &names, QLabel *text, QPushButton *save, QPushButton *clear) {
        qint64 bytes = 0;
        const int num = LlmLog::count(&bytes, names);
        // A log is small next to a model
        const QString size = bytes < 1000000 ? QString::number((bytes + 999) / 1000) + " kB" :
                                               QLocale().toString(bytes / 1.0e6, 'f', 1) + " MB";
        text->setText(num == 0 ? tr("No files") : num == 1 ? tr("1 file with %1").arg(size) :
                                                             tr("%1 files with %2").arg(num).arg(size));
        save->setEnabled(num > 0);
        clear->setEnabled(num > 0);
    };
    show(LlmLog::files(LlmLog::Code), mLogCodeText, mLogCodeExport, mLogCodeClear);
    show(LlmLog::files(LlmLog::Help), mLogHelpText, mLogHelpExport, mLogHelpClear);
    show(LlmLog::files(), mLogText, mLogExport, mLogClear);
}

// Only what is different, so that the defaults can change and an empty choice stays one
void LlmModels::save()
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
    set("lispAi/spelling", mSpelling->isChecked(), true);
    set("lispAi/maxTokens", mMaxTokens->value(), 1500);
    set("lispAi/temperature", mTemperature->value(), 0.2);
    set("lispAi/contextChars", mContext->value(), 6000);
    set("lispAi/fixAttempts", mFixes->value(), 2);

    if (server) {
        emit LlmLocal::instance()->changed();
    }
}

void LlmModels::showError(const QString &error)
{
    mStatus->setText(QString("<span style=\"color:%1\">%2</span>")
                     .arg(Utility::getAppHexColor("dangerText"), error.toHtmlEscaped().replace('\n', "<br>")));
    fit();
}

void LlmModels::update()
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

    mGpu->setChecked(LlmLocal::useGpu());
    mSpeedButton->setText(mSpeed->isRunning() ? tr("Stop") : tr("Compare GPU and CPU Speed"));
    mSpeedButton->setEnabled(!used.isEmpty());
    mSpeedButton->setToolTip(used.isEmpty() ? tr("For a model on this computer") :
                                              tr("Runs the model once on each. That takes about a minute, and stops an "
                                                 "answer that is being written."));
    if (mSpeedModel != LlmLocal::path(LlmLocal::used())) {
        mSpeedText->clear();
    }
    mSpeedText->setVisible(!mSpeedText->text().isEmpty());

    mServer->setChecked(used.isEmpty());
    mServerSettings->setVisible(used.isEmpty());
    // A server that VESC Tool starts only runs after the first request
    mStartSettings->setVisible(mStart->isChecked());
    mTest->setVisible(!mStart->isChecked());
    mStatus->clear();
    fit();
}

// As high as the higher one of the pages, so that it stays the same when the tab changes. Pages that need more than
// kMaxHeight scroll, and the window can be made higher or lower by hand.
void LlmModels::fit()
{
    // A change further inside is otherwise only known after the events
    const auto widgets = findChildren<QWidget*>();
    for (auto it = widgets.crbegin();it != widgets.crend();++it) {
        if ((*it)->layout()) {
            (*it)->layout()->activate();
        }
    }

    int page = 0;
    for (int i = 0;i < mPages->count();i++) {
        auto content = qobject_cast<QScrollArea*>(mPages->widget(i))->widget()->layout();
        content->activate();
        page = qMax(page, content->totalHeightForWidth(width() - layout()->contentsMargins().left() -
                                                       layout()->contentsMargins().right()));
    }
    layout()->activate();
    const int min = layout()->totalMinimumHeightForWidth(width());
    const int max = qMin(kMaxHeight, screen()->availableGeometry().height() * 9 / 10);
    const int height = qMax(min, qMin(min - kMinPageHeight + page, max));
    setMinimumHeight(min);
    // What was set by hand stays until something else is shown
    if (height != mFitHeight) {
        mFitHeight = height;
        resize(width(), height);
    }
}

// What was opened can be below the part of the page that shows
void LlmModels::scrollTo(QWidget *widget)
{
    QTimer::singleShot(0, widget, [this, widget]() {
        if (widget->isVisible()) {
            qobject_cast<QScrollArea*>(mPages->currentWidget())->ensureWidgetVisible(widget, 0, 10);
        }
    });
}

// Enter is for the field that is written in, and not for Close
void LlmModels::keyPressEvent(QKeyEvent *event)
{
    if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) &&
            (qobject_cast<QLineEdit*>(focusWidget()) || qobject_cast<QAbstractSpinBox*>(focusWidget()))) {
        event->accept();
        return;
    }
    QDialog::keyPressEvent(event);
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
    update();
    if (!error.isEmpty()) {
        showError(error);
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
