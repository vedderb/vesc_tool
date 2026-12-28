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

#include "helpaskpanel.h"
#include "helpask.h"
#include "llmclient.h"
#include "llmlocal.h"
#include "utility.h"
#include <QAbstractTextDocumentLayout>
#include <QJsonArray>
#include <QRegularExpression>
#include <QScrollBar>
#include <QTextBlock>

struct HelpPanel::Conversation {
    // A question to the language model, and its answer from the sources
    struct Answer {
        QString question;
        QString text;
        QString status;
        QString error;
        bool isDone = false;
        QVector<HelpSearch::Item> sources;
        // In the log, where the user can say that it did not help
        QString logId;
        bool notAnswered = false;
    };
    QVector<Answer> answers;
    // The page that was open when it was asked, or none
    QVector<Page> about;
};

HelpAskPanel::HelpAskPanel(QWidget *parent) : HelpPanel(parent)
{
    mAsk = new HelpAsk(this);
    mModel = new LlmClient(this);
    mAnswerTimer = new QTimer(this);
    mModelLabel = new QLabel;
    mNewButton = new QPushButton;
    mAskButton = new QPushButton;
    mModelLabel->setProperty("muted", true);
    mModelLabel->setWordWrap(true);
    mModelLabel->setToolTip(tr("This language model answers questions from the help"));

    // As in the Lisp Assistant
    auto bar = new QHBoxLayout;
    bar->addWidget(mModelLabel, 1);
    bar->addWidget(mNewButton);
    bar->addWidget(mAskButton);
    mLayout->addLayout(bar);

    connect(mSearch, &QPlainTextEdit::textChanged, this, &HelpAskPanel::updateBar);
    connect(mBrowser->verticalScrollBar(), &QScrollBar::actionTriggered, this, [this]() { mFollowAnswer = false; });
    connect(mNewButton, &QPushButton::clicked, this, [this]() {
        // What was typed with a page open is searched in all of the help
        const QString query = canAskPage() ? mSearch->toPlainText() : QString();
        setSearch(query);
        showKnowledgeBase(query);
        mSearch->setFocus();
    });
    connect(mAskButton, &QPushButton::clicked, this, [this]() {
        if (mAsk->isBusy()) {
            stop();
            updateBar();
            render(true);
        } else {
            ask(mSearch->toPlainText());
        }
    });

    connect(mModel, &LlmClient::available, this, [this](const QString &name, bool onThisComputer) {
        // The name of a file has how it is compressed at the end, such as Q4_K_M
        static const QRegularExpression rxFile("([-_.](UD|GGUF|I?Q\\d\\w*|F16|BF16))+$",
                                               QRegularExpression::CaseInsensitiveOption);
        const QString model = QString(name).remove(rxFile).toHtmlEscaped();
        const QString host = onThisComputer ? tr("this computer") :
                                              QUrl(LlmClient::settingUrl()).host().toHtmlEscaped();
        mModelLabel->setText(name.isEmpty() ? QString() : QString("<span style=\"color:%1\">\u25cf</span> %2").
                             arg(Utility::getAppHexColor("positive"), tr("%1 on %2").arg(model, host)));
        updateBar();
    });
    connect(LlmLocal::instance(), &LlmLocal::changed, mModel, &LlmClient::checkAvailable);

    mAnswerTimer->setSingleShot(true);
    mAnswerTimer->setInterval(100);
    connect(mAnswerTimer, &QTimer::timeout, this, [this]() {
        if (conversation() && conversation() == mAsked) {
            render(true);
        }
    });
    connect(mAsk, &HelpAsk::status, this, [this](const QString &status) {
        mAsked->answers.last().status = status;
        updateAnswer();
    });
    connect(mAsk, &HelpAsk::sources, this, [this](const QVector<HelpSearch::Item> &items) {
        mAsked->answers.last().sources = items;
        updateAnswer();
    });
    connect(mAsk, &HelpAsk::text, this, [this](const QString &text) {
        mAsked->answers.last().text = text;
        updateAnswer();
    });
    connect(mAsk, &HelpAsk::finished, this, [this](const QString &text, const QString &error) {
        auto &answer = mAsked->answers.last();
        if (!text.isEmpty()) {
            answer.text = text;
        }
        answer.error = error;
        answer.isDone = true;
        answer.logId = mAsk->logId();
        updateAnswer();
        updateBar();
    });
    updateBar();
}

void HelpAskPanel::showEvent(QShowEvent *event)
{
    HelpPanel::showEvent(event);
    checkModel();
}

void HelpAskPanel::checkModel()
{
    mModelChecked.start();
    mModel->checkAvailable();
}

bool HelpAskPanel::hasModel() const
{
    return !mModelLabel->text().isEmpty();
}

// The one on screen, or none
std::shared_ptr<HelpPanel::Conversation> HelpAskPanel::conversation() const
{
    return mPos >= 0 ? mHistory.at(mPos).conversation : nullptr;
}

// If there is an answer on screen, and a model to ask more about it
bool HelpAskPanel::canFollowUp() const
{
    return conversation() && hasModel();
}

// If there is a page on screen, and a model to ask about it
bool HelpAskPanel::canAskPage() const
{
    return mPos >= 0 && !mHistory.at(mPos).generated && !conversation() && hasModel();
}

void HelpAskPanel::searchTyped()
{
    // A server can be started while the panel is open
    if (!hasModel() && mModelChecked.elapsed() > 10000) {
        checkModel();
    }
    // The answer or the page stays on screen while a question about it is written
    if (!canFollowUp() && !canAskPage()) {
        HelpPanel::searchTyped();
    }
}

void HelpAskPanel::searchEntered()
{
    if (hasModel()) {
        ask(mSearch->toPlainText());
    } else {
        HelpPanel::searchEntered();
    }
}

void HelpAskPanel::ask(const QString &question)
{
    if (question.trimmed().isEmpty()) {
        return;
    }
    // One question at a time, as a computer without a large graphics card is busy with one
    stop();

    Conversation::Answer answer;
    answer.question = question.simplified();
    QVector<HelpSearch::Turn> earlier;
    HelpSearch::Item about;
    if (canFollowUp()) {
        // It goes on below the answers that are on screen
        mAsked = conversation();
        for (const auto &a: std::as_const(mAsked->answers)) {
            if (!a.text.isEmpty()) {
                earlier.append({a.question, a.text});
            }
        }
        if (!mAsked->about.isEmpty()) {
            about = pageItem(mAsked->about.first());
        }
        mAsked->answers.append(answer);
        mFollowAnswer = true;
        render();
    } else {
        Page p;
        p.markdown = true;
        p.conversation = std::make_shared<Conversation>();
        // A long question would take the place of the answer, so the rest of it is in the tool tip
        p.name = answer.question;
        p.title = (p.name.size() > 140 ? p.name.left(140).trimmed() + "..." : p.name).toHtmlEscaped();
        if (canAskPage()) {
            p.conversation->about.append(mHistory.at(mPos));
            about = pageItem(mHistory.at(mPos));
            p.title.prepend(QString("<span style=\"font-size:9pt; font-weight:400; color:%1\">%2</span><br>").
                            arg(Utility::getAppHexColor("mutedText"), tr("About %1").arg(about.title).toHtmlEscaped()));
        }
        p.conversation->answers.append(answer);
        mAsked = p.conversation;
        push(p);
    }
    mAsk->ask(question, &index(), earlier, about);

    setSearch(QString());
    updateBar();
}

// The question that is being answered
void HelpAskPanel::stop()
{
    if (mAsk->isBusy()) {
        mAsk->stop();
        mAsked->answers.last().isDone = true;
        mAsked->answers.last().error = tr("Stopped");
    }
}

void HelpAskPanel::updateAnswer()
{
    if (!mAnswerTimer->isActive()) {
        mAnswerTimer->start();
    }
}

void HelpAskPanel::updateBar()
{
    const bool busy = mAsk->isBusy();
    mModelLabel->setVisible(hasModel());
    mAskButton->setVisible(hasModel() || busy);
    mNewButton->setVisible(canFollowUp() || canAskPage());
    mNewButton->setText(canAskPage() ? tr("Search") : tr("New"));
    mNewButton->setToolTip(canAskPage() ? tr("Search all of the help instead of asking about this page") :
                                          tr("Search or ask about something else, without this conversation"));
    mAskButton->setText(busy ? tr("Stop") : tr("Ask"));
    mAskButton->setToolTip(busy ? tr("Stop the answer") :
                                  tr("Answer the question from the help with the language model"));
    mAskButton->setEnabled(busy || !mSearch->toPlainText().trimmed().isEmpty());
    // A question can be long, and a search is only some words
    mSearch->setFixedHeight(mSearch->fontMetrics().lineSpacing() * (hasModel() ? 5 : 2));
    mSearch->setPlaceholderText(canFollowUp() ? tr("Ask more about this") :
                                canAskPage() ? tr("Ask about this page, or click Search to look in all of the help") :
                                hasModel() ? tr("Search or ask a question") : tr("Search the help"));
}

void HelpAskPanel::render(bool keepScroll)
{
    if (const auto c = conversation()) {
        mHistory[mPos].text = answerText(*c);
    }
    if (!keepScroll && canAskPage()) {
        // The search that found it is not a question about it
        setSearch(QString());
    }
    HelpPanel::render(keepScroll);
    if (conversation() && conversation()->answers.size() > 1 && (mFollowAnswer || !keepScroll)) {
        mBrowser->verticalScrollBar()->setValue(lastQuestionTop());
    }
    updateBar();
}

// For an answer the texts of the help that it is from, with their numbers
void HelpAskPanel::updateRelated(const Page &page)
{
    if (!page.conversation) {
        mShownSources.clear();
        HelpPanel::updateRelated(page);
        return;
    }

    const auto &items = page.conversation->answers.last().sources;
    QString sources;
    for (const auto &item: items) {
        sources += item.link + "\n";
    }
    if (!sources.isEmpty() && sources == mShownSources) {
        return;
    }
    mShownSources = sources;
    mRelated->clear();
    if (!items.isEmpty()) {
        addHeader(mRelated, tr("From the Help"));
    }
    for (int i = 0;i < items.size();i++) {
        const auto &item = items.at(i);
        addEntry(mRelated, QString("%1. %2").arg(i + 1).arg(item.title), item.link,
                 item.place.isEmpty() ? item.section : item.place);
    }
    mRelated->setVisible(!items.isEmpty());
    fitRelated();
}

// The links in an answer, which has its number in the conversation in them
void HelpAskPanel::openUrl(const QUrl &url)
{
    const auto c = conversation();
    const int num = url.path().section('/', 0, 0).toInt();
    if (c && num < c->answers.size() && url.scheme() == "source") {
        openUrl(QUrl(c->answers.at(num).sources.value(url.path().section('/', 1).toInt() - 1).link));
    } else if (c && num < c->answers.size() && url.scheme() == "feedback") {
        reportAnswer(num);
    } else if (c && num < c->answers.size() && url.scheme() == "unanswered") {
        auto &answer = c->answers[num];
        answer.notAnswered = !answer.notAnswered;
        LlmLog::add("feedback", {{"id", answer.logId}, {"answered", !answer.notAnswered}}, LlmLog::Help);
        mFollowAnswer = false;
        render(true);
    } else if (c && !c->about.isEmpty() && url.scheme() == "page") {
        // The page that it was asked about, when that has no link
        push(Page(c->about.first()));
    } else {
        HelpPanel::openUrl(url);
    }
}

void HelpAskPanel::reportAnswer(int num)
{
    const auto c = conversation();
    const auto &answer = c->answers.at(num);
    QJsonArray found;
    for (const auto &item: answer.sources) {
        found.append(itemInfo(item));
    }
    QJsonObject res({{"question", answer.question}, {"answer", answer.text}, {"id", answer.logId}, {"found", found}});
    if (!c->about.isEmpty()) {
        res.insert("page", pageInfo(c->about.first()));
    }
    report(res);
}

// Where the last question of a conversation is in the text
int HelpAskPanel::lastQuestionTop() const
{
    mStack->currentWidget()->layout()->activate();
    for (auto b = mBrowser->document()->lastBlock();b.isValid();b = b.previous()) {
        if (b.blockFormat().headingLevel() > 0 && b.text() == conversation()->answers.last().question) {
            return int(mBrowser->document()->documentLayout()->blockBoundingRect(b).top());
        }
    }
    return 0;
}

// The whole conversation. The numbers in brackets become links to the sources of their answer.
QString HelpAskPanel::answerText(const Conversation &conversation)
{
    static const QRegularExpression rxMarkdown("([\\\\`*_{}\\[\\]<>()#+.!|~&-])");
    static const QRegularExpression rxLink("!?\\[([^\\]]*)\\]\\([^)]*\\)");
    static const QRegularExpression rxNumbers("\\[(\\d+(?:\\s*,\\s*\\d+)*)\\]");
    // A block, which can miss its end while it is written, or code in a line
    static const QRegularExpression rxCode("^([ \\t]*)```.*?(^[ \\t]*```|\\z)|`[^`\\n]+`",
                                           QRegularExpression::MultilineOption |
                                           QRegularExpression::DotMatchesEverythingOption);

    QString res;
    for (int num = 0;num < conversation.answers.size();num++) {
        const auto &answer = conversation.answers.at(num);
        // The first question is the title of the page
        if (num > 0) {
            res += "\n\n## " + QString(answer.question).replace(rxMarkdown, "\\\\1") + "\n\n";
        }

        auto addText = [&](QString text) {
            // Links of the model itself are made up, and a < of it is not HTML
            text.replace(rxLink, "\\1").replace('<', "&lt;");
            qsizetype last = 0;
            for (const auto &m: rxNumbers.globalMatch(text)) {
                res += text.mid(last, m.capturedStart() - last);
                for (const auto &n: m.captured(1).split(',')) {
                    const int i = n.trimmed().toInt();
                    if (i > 0 && i <= answer.sources.size()) {
                        res += QString("[\\[%1\\]](source:%2/%1)").arg(i).arg(num);
                    }
                }
                last = m.capturedEnd();
            }
            res += text.mid(last);
        };

        // Code stays as it is, where [1] is not a source
        qsizetype last = 0;
        for (const auto &m: rxCode.globalMatch(answer.text)) {
            addText(answer.text.mid(last, m.capturedStart() - last));
            res += m.captured();
            if (m.captured().contains("```") && m.captured(2).isEmpty()) {
                // What comes after an answer that was cut off is not code
                res += "\n```";
            }
            last = m.capturedEnd();
        }
        addText(answer.text.mid(last));

        if (!answer.error.isEmpty()) {
            res += "\n\n*" + QString(answer.error).replace('*', ' ').replace('<', "&lt;").trimmed() + "*";
        } else if (answer.isDone && num == conversation.answers.size() - 1) {
            res += "\n\n*" + tr("Written by a language model, which can be wrong. The numbers are the parts of the help "
                                "that it is from.") + "*";
        } else if (!answer.isDone && answer.text.isEmpty()) {
            res += "*" + (answer.status.isEmpty() ? tr("Waiting for the model...") : answer.status) + "*";
        }

        if (answer.isDone && answer.error.isEmpty()) {
            res += QString("\n\n[%1](feedback:%2)").arg(tr("Feedback")).arg(num);
            if (!answer.logId.isEmpty() && LlmLog::enabled()) {
                res += answer.notAnswered ?
                            QString("\n\n*%1* [%2](unanswered:%3)").arg(tr("Marked as not answered.")).
                            arg(tr("Undo")).arg(num) :
                            QString("\n\n[%1](unanswered:%2)").arg(tr("This did not answer my question")).arg(num);
            }
        }
    }
    return res;
}
