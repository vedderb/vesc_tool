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

#include "widgets/spelling.h"

class LlmClient;

// The spelling check with the language model, together with the dictionary. One check asks the model at a time, and it ends
// with the dictionary when there is no model or when that is asked something else, which has more priority.
class LlmSpelling : public Spelling
{
    Q_OBJECT

public:
    using Spelling::Spelling;
    ~LlmSpelling() override;

    // What the model is asked about the texts, and what it suggests
    static QString systemMessage();
    static QString userMessage(const QVector<Text> &texts);
    static QVector<Suggestion> suggestions(const QString &answer, const QVector<Text> &texts, const QSet<QString> &names);

    // Only a check of the user starts a model on this computer
    void start(const QVector<Text> &texts, const QSet<QString> &names, bool byUser) override;
    void stop() override;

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
    void finish();
};

#endif // LLMSPELLING_H
