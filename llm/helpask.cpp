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

#include "helpask.h"
#include "llmclient.h"
#include "widgets/helplog.h"
#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <QUuid>

// How much of the last answers the model gets, so that the prompt does not grow with every question
static const int maxTurnChars = 600;

HelpAsk::HelpAsk(QObject *parent) : QObject(parent)
{
    mClient = new LlmClient(this);
    mClient->setLogType(LlmLog::Help);
    connect(mClient, &LlmClient::status, this, &HelpAsk::status);
    connect(mClient, &LlmClient::token, this, [this](const QString &token) {
        if (mStep == Answer) {
            mText += token;
            emit text(mText);
        }
    });
    connect(mClient, &LlmClient::finished, this, [this](const QString &text, const QString &error) {
        if (mStep == Words && error.isEmpty()) {
            answer(text);
        } else if (mStep != Idle) {
            mStep = Idle;
            if (!text.isEmpty()) {
                mText = text;
            }
            log(error);
            emit finished(text, error);
        }
    });
}

void HelpAsk::ask(const QString &question, const HelpSearch *search, const QVector<HelpSearch::Turn> &earlier,
                  const HelpSearch::Item &page)
{
    stop();
    mQuestion = question.trimmed();
    mEarlier = earlier;
    mSearch = search;
    mAbout = page;
    mPage = page.link.isEmpty() && page.title.isEmpty() ? QVector<HelpSearch::Item>() : mSearch->parts(page);
    mText.clear();
    mWords.clear();
    mLogId.clear();
    mItems = mSearch->find(mQuestion, QString(), maxTexts, mEarlier, mPage);
    emit sources(mItems);

    if (qEnvironmentVariableIsSet("HELPASK_NO_WORDS")) {
        answer(QString());
    } else {
        mStep = Words;
        mClient->chat(wordMessages(mQuestion, mEarlier, mPage), 0.0);
    }
}

void HelpAsk::stop()
{
    const bool stopped = isBusy();
    mStep = Idle;
    mClient->abort();
    if (stopped) {
        log("Stopped");
    }
}

void HelpAsk::answer(const QString &words)
{
    mWords = words.left(300);
    mItems = mSearch->find(mQuestion, mWords, maxTexts, mEarlier, mPage);
    emit sources(mItems);
    mStep = Answer;
    mClient->chat(messages(mQuestion, mItems, maxChars, mEarlier), 0.1);
}

void HelpAsk::log(const QString &error)
{
    QJsonArray earlier, found;
    for (const auto &turn: mEarlier) {
        earlier.append(turn.question);
    }
    for (const auto &item: mItems) {
        found.append(QJsonObject({{"title", item.title}, {"link", item.link}}));
    }
    if (!LlmLog::enabled()) {
        return;
    }
    mLogId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    LlmLog::add("question", {{"id", mLogId}, {"version", HelpLog::version()}, {"question", mQuestion}, {"earlier", earlier},
                              {"page", QJsonObject({{"title", mAbout.title}, {"place", mAbout.place},
                                                    {"link", mSearch->linkOf(mAbout)}})},
                              {"words", mWords}, {"found", found}, {"answer", mText}, {"error", error}}, LlmLog::Help);
}

// ---------------------------------------------------------------------------------------------------------------
// The prompts
// ---------------------------------------------------------------------------------------------------------------

// The lines of a long text that have something to do with the query, with the headings and the heads of tables, and
// then as many of the others as there is room for
static QString excerpt(const QString &text, const QStringList &query, int maxChars)
{
    if (text.size() <= maxChars) {
        return text;
    }

    const QStringList lines = text.split('\n');
    QVector<int> order[3];
    for (int i = 0;i < lines.size();i++) {
        bool has = false;
        for (const auto &t: HelpSearch::terms(lines.at(i))) {
            has = has || query.contains(t);
        }
        const bool head = lines.at(i).startsWith('#') || lines.value(i + 1).startsWith("|--") || lines.at(i).startsWith("|--");
        order[head || i == 0 ? 0 : has ? 1 : 2].append(i);
    }

    QSet<int> use;
    int size = 0;
    for (const auto &o: order) {
        for (int i: o) {
            if (size + lines.at(i).size() + 1 <= maxChars) {
                size += lines.at(i).size() + 1;
                use.insert(i);
            }
        }
    }

    QStringList res;
    for (int i = 0;i < lines.size();i++) {
        if (use.contains(i)) {
            res.append(lines.at(i));
        } else if (!res.isEmpty() && res.last() != "...") {
            res.append("...");
        }
    }
    return res.join('\n');
}

// The last questions with the start of their answers, or an empty string if there are none
static QString conversation(const QVector<HelpSearch::Turn> &earlier)
{
    // The numbers are those of other texts
    static const QRegularExpression numbers("\\s*\\[\\d+(?:\\s*,\\s*\\d+)*\\]");

    QString res;
    for (int i = qMax(0, int(earlier.size()) - HelpSearch::maxTurns);i < earlier.size();i++) {
        QString answer = QString(earlier.at(i).answer).remove(numbers).trimmed();
        if (answer.size() > maxTurnChars) {
            answer = answer.left(maxTurnChars).section(' ', 0, -2) + " ...";
        }
        res += QString("Question: %1\nAnswer: %2\n\n").arg(earlier.at(i).question.trimmed(), answer);
    }
    return res;
}

QJsonArray HelpAsk::wordMessages(const QString &question, const QVector<HelpSearch::Turn> &earlier, const QVector<HelpSearch::Item> &page)
{
    const QString system =
            "You find search words for the help of VESC Tool, the program to configure VESC-based motor controllers. The "
            "help is in English and is about motor and app settings, faults, encoders, the CAN-bus, BMS and the data "
            "plots.\n\n"
            "Reply with one line of 3 to 8 English search words for the question: the technical names that the help "
            "would use for its subject, such as the names of settings. No sentence and no explanation.";
    QString user = question.trimmed();
    if (!earlier.isEmpty()) {
        user = "The conversation until now:\n\n" + conversation(earlier) + "The question to find words for: " + user;
    }
    if (!page.isEmpty()) {
        // What "this" is in the question. The start of the text says it when the title does not.
        user = QString("The user reads this page, which the question can be about: %1\n%2\n\n%3%4").
                arg(HelpSearch::pageTitle(page.first()), page.first().text.left(300).simplified(),
                    earlier.isEmpty() ? "The question to find words for: " : "", user);
    }
    return QJsonArray({QJsonObject({{"role", "system"}, {"content", system}}),
                       QJsonObject({{"role", "user"}, {"content", user}})});
}

QJsonArray HelpAsk::messages(const QString &question, const QVector<HelpSearch::Item> &items, int budget,
                                const QVector<HelpSearch::Turn> &earlier)
{
    static const QRegularExpression link("\\[([^\\]]+)\\]\\([^)]*\\)");

    const QString system =
            "You answer questions of people who use VESC-based motor controllers and VESC Tool, the program to configure "
            "them. You get numbered texts from the help of VESC Tool with each question.\n\n"
            "- Say what the texts have that helps with the question, the most useful first, in at most 100 words. "
            "Something that answers only a part of it helps too. Use a numbered list only for steps to do.\n"
            "- Some of the texts are about something else. Leave them out, also when they have similar words.\n"
            "- Only use what the texts say. Do not add anything from memory, such as menus, settings, values or "
            "commands that are not in them.\n"
            "- Do not write about the texts or about what is missing in them. If the question is about something that "
            "has nothing to do with any of them, reply only that the help has nothing about it.\n"
            "- Write menus, buttons and settings exactly as in the texts, in bold.\n"
            "- Put the number of the text in brackets after what you take from it, such as [2].\n"
            "- Answer in the language of the question.";

    const QStringList query = HelpSearch::terms(earlier.isEmpty() ? question : earlier.last().question + " " + question, true);
    QString user = "Texts from the help:\n\n";
    int left = budget;
    for (int i = 0;i < items.size();i++) {
        const auto &item = items.at(i);
        // The first ones fit best, so they get more of the room
        const QString text = excerpt(QString(item.text).replace(link, "\\1"), query, qMin(left, qMax(600, left / 2)));
        left -= text.size();
        // As the documentation writes where a setting is
        QStringList place = item.place.split(" / ", Qt::SkipEmptyParts);
        if (!place.isEmpty()) {
            place[0] += " Settings";
        }
        user += QString("### [%1] %2%3\n%4\n\n").arg(i + 1).arg(item.title,
                place.isEmpty() ? QString() : " (" + place.join(" > ") + ")", text);
        if (left < 200) {
            break;
        }
    }
    if (!earlier.isEmpty()) {
        user += "The conversation until now:\n\n" + conversation(earlier) + "The new question, which can be about the "
                "last answer. Do not repeat what was answered already.\n";
    }
    if (!items.isEmpty() && items.first().isOpen) {
        user += QString("The user has the page \"%1\" open while asking, so words such as \"this\" are about it.\n").
                arg(HelpSearch::pageTitle(items.first()));
    }
    user += "Question: " + question.trimmed();

    return QJsonArray({QJsonObject({{"role", "system"}, {"content", system}}),
                       QJsonObject({{"role", "user"}, {"content", user}})});
}
