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

#ifndef HELPASK_H
#define HELPASK_H

#include <QObject>
#include "helpsearch.h"

class LlmClient;

// Answers a question from the help with a language model. The model first says which words to search for, which also
// finds what is called something else in the help or was asked in another language, and then answers from what they and
// the question find.
class HelpAsk : public QObject
{
    Q_OBJECT

public:
    explicit HelpAsk(QObject *parent = nullptr);
    // The search is only used before this returns and when the words arrive, so it has to stay
    // earlier are the questions before it in the same conversation, and page is the one that it is asked about. Without a
    // link and a title there is none.
    void ask(const QString &question, const HelpSearch *search,
             const QVector<HelpSearch::Turn> &earlier = QVector<HelpSearch::Turn>(),
             const HelpSearch::Item &page = HelpSearch::Item());
    void stop();
    bool isBusy() const { return mStep != Idle; }
    // What the model searched for
    QString words() const { return mWords; }
    // The question in the log, or nothing when it is not kept
    QString logId() const { return mLogId; }

signals:
    void status(QString text);
    // What the question finds, and then what the model gets, in the order of the numbers in the answer
    void sources(QVector<HelpSearch::Item> items);
    // The answer until now
    void text(QString text);
    void finished(QString text, QString error);

private:
    enum Step { Idle, Words, Answer };

    LlmClient *mClient;
    const HelpSearch *mSearch = nullptr;
    QString mQuestion;
    QVector<HelpSearch::Turn> mEarlier;
    QVector<HelpSearch::Item> mPage;
    HelpSearch::Item mAbout;
    QVector<HelpSearch::Item> mItems;
    QString mText;
    QString mWords;
    QString mLogId;
    Step mStep = Idle;

    void answer(const QString &words);
    void log(const QString &error);
};

#endif // HELPASK_H
