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
#include "llm/llmclient.h"
#include "llm/llmhelplog.h"
#include <QJsonArray>
#include <QJsonObject>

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
    mItems = mSearch->find(mQuestion, QString(), HelpSearch::maxTexts, mEarlier, mPage);
    emit sources(mItems);

    if (qEnvironmentVariableIsSet("HELPASK_NO_WORDS")) {
        answer(QString());
    } else {
        mStep = Words;
        mClient->chat(HelpSearch::wordMessages(mQuestion, mEarlier, mPage), 0.0);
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
    mItems = mSearch->find(mQuestion, mWords, HelpSearch::maxTexts, mEarlier, mPage);
    emit sources(mItems);
    mStep = Answer;
    mClient->chat(HelpSearch::messages(mQuestion, mItems, HelpSearch::maxChars, mEarlier), 0.1);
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
    mLogId = LlmHelpLog::add({{"question", mQuestion}, {"earlier", earlier},
                              {"page", QJsonObject({{"title", mAbout.title}, {"place", mAbout.place},
                                                    {"link", mSearch->linkOf(mAbout)}})},
                              {"words", mWords}, {"found", found}, {"answer", mText}, {"error", error}});
}
