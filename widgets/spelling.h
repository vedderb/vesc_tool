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

#ifndef SPELLING_H
#define SPELLING_H

#include <QObject>
#include <QSet>
#include <QVector>

// Checks the spelling of the comments in code, or of a text in Markdown, with a dictionary. LlmSpelling adds the language
// model, which finds mistakes in the grammar too.
class Spelling : public QObject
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

    explicit Spelling(QObject *parent = nullptr) : QObject(parent) {}

    // The choice in the preferences. The model is only used in a build that has it, and the dictionary otherwise.
    enum Mode { NoCheck, WithDictionary, WithModel };
    static Mode mode();
    static void setMode(Mode mode);

    // What there is to check in a document. Names are the words that are used in the code, which are not spelled wrong.
    static QVector<Text> texts(const QString &doc, Type type, QSet<QString> *names);
    // Words that are not in the dictionary, when it has one that is nearly the same, and words that are there twice
    static QVector<Suggestion> mistakes(const QVector<Text> &texts, const QSet<QString> &names);

    // Every text is answered once, and done comes at the end. A check that nobody asked for has byUser false.
    virtual void start(const QVector<Text> &texts, const QSet<QString> &names, bool byUser);
    // Without done
    virtual void stop() { mRunning = false; }
    bool isRunning() const { return mRunning; }

signals:
    void progress(int percent);
    // What was found in num texts from first on
    void answered(int first, int num, const QVector<Spelling::Suggestion> &found);
    void done();

protected:
    bool mRunning = false;
};

#endif // SPELLING_H
