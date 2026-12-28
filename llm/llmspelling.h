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

#ifndef LLMSPELLING_H
#define LLMSPELLING_H

#include <QObject>
#include <QSet>
#include <QVector>

class LlmClient;

// Checks the spelling and grammar of the comments in code, or of a text in Markdown, with the language model. One check
// runs at a time, and it stops when the model is asked something else.
class LlmSpelling : public QObject
{
    Q_OBJECT

public:
    enum Type { LispBM, Qml, Markdown };

    // A comment or a paragraph in one line, and where each character of it is in the document, or -1 for what stays as it
    // is, such as code
    struct Text {
        QString text;
        QVector<int> pos;
    };

    // Which of the texts it is in, and where in the document
    struct Suggestion {
        int text = 0;
        int start = 0;
        int end = 0;
        QString right;
    };

    enum Result { Finished, Stopped, Busy, GaveWay, Failed };

    explicit LlmSpelling(QObject *parent);
    ~LlmSpelling();

    // The setting in the window of the language model
    static bool isEnabled();
    // If the model is asked something, by a check or by something else
    static bool isBusy();

    // What there is to check in a document, what the model is asked about it, and what it suggests. Names are the words
    // that are used in the code, which are not spelled wrong.
    static QVector<Text> texts(const QString &doc, Type type, QSet<QString> *names);
    static QString systemMessage();
    static QString userMessage(const QVector<Text> &texts);
    static QVector<Suggestion> suggestions(const QString &answer, const QVector<Text> &texts, const QSet<QString> &names);

    // With onlyIfThere a model on this computer is not started for it, and it ends with Failed and no error when there
    // was no model a short time ago. This is for checks that nobody asked for.
    void start(const QVector<Text> &texts, const QSet<QString> &names, bool onlyIfThere);
    // Without done
    void stop();
    bool isRunning() const;
    int percent() const;

signals:
    void progress(int percent);
    // What was found in num texts from first on
    void answered(int first, int num, const QVector<LlmSpelling::Suggestion> &found);
    void done(LlmSpelling::Result result, const QString &error);

private:
    QVector<Text> mTexts;
    QSet<QString> mNames;
    // What the model has now
    int mFirst = 0;
    int mNum = 0;
    QString mAnswer;

    static LlmClient *client();
    void next();
    bool isEnough() const;
    void answer(const QString &text);
    void end(Result result, const QString &error = QString());
};

#endif // LLMSPELLING_H
