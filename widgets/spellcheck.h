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
#include <QTimer>
#include <QVector>
#include "llm/llmspelling.h"

class QLabel;
class QMenu;
class QPlainTextEdit;

// The spelling check in an editor. A comment that was typed is checked after a pause when there is a model that answers,
// and the whole text or a selection when it is asked for. It changes nothing by itself: what it finds is underlined, with
// the suggestion in the tooltip and in the menu, and the message in the corner goes from one to the next.
class SpellCheck : public QObject
{
    Q_OBJECT

public:
    SpellCheck(QPlainTextEdit *edit, LlmSpelling::Type type);

    void setType(LlmSpelling::Type type) { mType = type; }
    // For the menu of the editor: what can be done with the suggestion at pos, and starting or stopping the check
    void addToMenu(QMenu *menu, const QPoint &pos);
    // The underlines, for the extra selections of the editor
    QList<QTextEdit::ExtraSelection> markers() const;

public slots:
    // Checks the selection, or everything when nothing is selected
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

    // Where a text is while it is checked, and where it started and what was there before
    struct Place {
        QTextCursor cursor;
        int start = 0;
        QString before;
    };

    QPlainTextEdit *mEdit;
    LlmSpelling::Type mType;
    LlmSpelling mSpelling;
    QVector<Place> mPlaces;
    QVector<Found> mFound;
    // What is not suggested again: the words and what they should be
    QSet<QPair<QString, QString>> mIgnored;

    // The lines that were typed in since the last check, and if it runs because of them
    QTextCursor mTyped;
    QTimer mTypedTimer;
    QStringList mLastTyped;
    bool mIsTyped = false;

    QLabel *mLabel = nullptr;
    // If the message is the one with the suggestions
    bool mShowsFound = false;

    void changed();
    void addTyped(int from, int to);
    void checkTyped();
    void check(int from, int to, bool typed);
    void answered(int first, int num, const QVector<LlmSpelling::Suggestion> &found);
    void done(LlmSpelling::Result result, const QString &error);
    void replace(int i);
    void ignore(int i);
    void goToNext();
    int selected() const;
    void updateFound();
    void updateMessage();
    void showLabel(const QString &text, int time = 0);
    void placeLabel();
    int foundAt(const QPoint &pos) const;
};

#endif // SPELLCHECK_H
