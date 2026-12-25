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

HelpAsk::HelpAsk(QObject *parent) : QObject(parent)
{
    mClient = new LispAiClient(this);
    connect(mClient, &LispAiClient::status, this, &HelpAsk::status);
    connect(mClient, &LispAiClient::token, this, [this](const QString &token) {
        if (mStep == Answer) {
            mText += token;
            emit text(mText);
        }
    });
    connect(mClient, &LispAiClient::finished, this, [this](const QString &text, const QString &error) {
        if (mStep == Words && error.isEmpty()) {
            answer(text);
        } else if (mStep != Idle) {
            mStep = Idle;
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
    mPage = page.link.isEmpty() && page.title.isEmpty() ? QVector<HelpSearch::Item>() : mSearch->parts(page);
    mText.clear();
    emit sources(mSearch->find(mQuestion, QString(), HelpSearch::maxTexts, mEarlier, mPage));

    if (qEnvironmentVariableIsSet("HELPASK_NO_WORDS")) {
        answer(QString());
    } else {
        mStep = Words;
        mClient->chat(HelpSearch::wordMessages(mQuestion, mEarlier, mPage), 0.0);
    }
}

void HelpAsk::stop()
{
    mStep = Idle;
    mClient->abort();
}

void HelpAsk::answer(const QString &words)
{
    mWords = words.left(300);
    const auto items = mSearch->find(mQuestion, mWords, HelpSearch::maxTexts, mEarlier, mPage);
    emit sources(items);
    mStep = Answer;
    mClient->chat(HelpSearch::messages(mQuestion, items, HelpSearch::maxChars, mEarlier), 0.1);
}
