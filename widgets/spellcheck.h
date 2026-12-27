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

#ifndef SPELLCHECK_H
#define SPELLCHECK_H

#include <QObject>
#include <QSet>
#include <QTextEdit>
#include <QVector>

class LlmClient;
class QLabel;
class QMenu;
class QPlainTextEdit;

// Checks the spelling and grammar of the comments in code, or of a text in Markdown, with the language model. It is only
// done when it is asked for, and it changes nothing by itself: what it finds is underlined, with the suggestion in the
// tooltip and in the menu.
class SpellCheck : public QObject
{
    Q_OBJECT

public:
    enum Type { LispBM, Qml, Markdown };

    // A comment or a paragraph in one line, and where each character of it is in the document, or -1 for what stays as it
    // is, such as code
    struct Text {
        QString text;
        QVector<int> pos;
        // Its place while it is checked, and where it started and what was there before
        QTextCursor place;
        int start = 0;
        QString before;
    };

    struct Suggestion {
        int start = 0;
        int end = 0;
        QString right;
    };

    SpellCheck(QPlainTextEdit *edit, Type type);
    ~SpellCheck();

    // The setting in the window of the language model
    static bool isEnabled();

    // For the menu of the editor: what can be done with the suggestion at pos, and starting or stopping the check
    void addToMenu(QMenu *menu, const QPoint &pos);
    // The underlines, for the extra selections of the editor
    QList<QTextEdit::ExtraSelection> markers() const;

    // What there is to check in a document, what the model is asked about it, and what it suggests. Names are the words
    // that are used in the code, which are not spelled wrong.
    static QVector<Text> texts(const QString &doc, Type type, QSet<QString> *names);
    static QString systemMessage();
    static QString userMessage(const QVector<Text> &texts);
    static QVector<Suggestion> suggestions(const QString &answer, const QVector<Text> &texts, const QSet<QString> &names);

public slots:
    void start();
    void stop();

signals:
    void markersChanged();
    void finished();

protected:
    bool eventFilter(QObject *obj, QEvent *event) override;

private:
    struct Found {
        QTextCursor cursor;
        QString wrong;
        QString right;
    };

    QPlainTextEdit *mEdit;
    Type mType;
    QLabel *mLabel = nullptr;
    QVector<Found> mFound;
    // What is left to check of the document as it was at the start, and what the model has now
    QVector<Text> mTexts;
    QVector<Text> mAsked;
    QSet<QString> mNames;
    QString mAnswer;
    int mTotal = 0;

    static LlmClient *client();
    void next();
    bool isEnough() const;
    void answered(const QString &text);
    void done(const QString &text);
    void showLabel(const QString &text);
    void placeLabel();
    int foundAt(const QPoint &pos) const;
};

#endif // SPELLCHECK_H
