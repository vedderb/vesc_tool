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

#include "spellcheck.h"
#include "llm/llmmodels.h"
#include "lisptools/lispindex.h"
#include "utility.h"
#include <QHelpEvent>
#include <QLabel>
#include <QMenu>
#include <QPlainTextEdit>
#include <QTextBlock>
#include <QToolTip>

// Underlines are applied again on every cursor move
static const int kMaxFound = 100;
// The pause in typing after which it is checked, in ms
static const int kTypedTime = 1500;

SpellCheck::SpellCheck(QPlainTextEdit *edit, LlmSpelling::Type type) :
    QObject(edit), mEdit(edit), mType(type), mSpelling(nullptr)
{
    edit->installEventFilter(this);
    edit->viewport()->installEventFilter(this);
    connect(edit, &QPlainTextEdit::textChanged, this, &SpellCheck::changed);
    connect(edit, &QPlainTextEdit::selectionChanged, this, &SpellCheck::updateMessage);
    mTypedTimer.setSingleShot(true);
    connect(&mTypedTimer, &QTimer::timeout, this, &SpellCheck::checkTyped);
    connect(&mSpelling, &LlmSpelling::answered, this, &SpellCheck::answered);
    connect(&mSpelling, &LlmSpelling::done, this, &SpellCheck::done);
    connect(&mSpelling, &LlmSpelling::progress, this, [this](int percent) {
        if (!mIsTyped) {
            showLabel(tr("Checking the spelling, %1 %").arg(percent) + QString(" <a href=\"stop\">%1</a>").arg(tr("Stop")));
        }
    });
}

void SpellCheck::changed()
{
    // A suggestion is gone when its words were changed
    const int before = mFound.size();
    mFound.removeIf([](const Found &f) { return f.cursor.selectedText() != f.wrong; });
    if (mFound.size() != before) {
        updateFound();
    }

    // A file that is opened is not typed
    if (mEdit->hasFocus()) {
        const auto block = mEdit->textCursor().block();
        addTyped(block.position(), block.position() + block.length() - 1);
    }
}

void SpellCheck::addTyped(int from, int to)
{
    if (!mTyped.isNull()) {
        from = qMin(from, mTyped.selectionStart());
        to = qMax(to, mTyped.selectionEnd());
    }
    mTyped = QTextCursor(mEdit->document());
    mTyped.setPosition(from);
    mTyped.setPosition(to, QTextCursor::KeepAnchor);
    mTypedTimer.start(kTypedTime);
}

// Nobody asked for this, so it says nothing when there is no model
void SpellCheck::checkTyped()
{
    if (LlmSpelling::isEnabled() && LlmSpelling::isBusy()) {
        mTypedTimer.start(kTypedTime);
        return;
    }
    const auto typed = mTyped;
    mTyped = QTextCursor();
    if (LlmSpelling::isEnabled() && !typed.isNull()) {
        check(typed.selectionStart(), typed.selectionEnd(), true);
    }
}

void SpellCheck::start()
{
    const auto c = mEdit->textCursor();
    if (c.hasSelection()) {
        check(c.selectionStart(), c.selectionEnd(), false);
    } else {
        check(0, mEdit->document()->characterCount(), false);
    }
}

// Checks the comments that are partly between from and to
void SpellCheck::check(int from, int to, bool typed)
{
    mSpelling.stop();
    mIsTyped = typed;
    QSet<QString> names;
    auto texts = LlmSpelling::texts(mEdit->toPlainText(), mType, &names);
    mPlaces.clear();
    texts.removeIf([&](const LlmSpelling::Text &t) {
        const auto notCode = [](int p) { return p >= 0; };
        const auto first = std::find_if(t.pos.begin(), t.pos.end(), notCode);
        if (first == t.pos.end()) {
            return true;
        }
        const int start = *first, end = *std::find_if(t.pos.rbegin(), t.pos.rend(), notCode) + 1;
        if (end < from || start > to) {
            return true;
        }
        // It moves when something before it is changed
        Place p;
        p.cursor = QTextCursor(mEdit->document());
        p.cursor.setPosition(start);
        p.cursor.setPosition(end, QTextCursor::KeepAnchor);
        p.start = start;
        p.before = p.cursor.selectedText();
        mPlaces.append(p);
        return false;
    });

    if (typed) {
        // Code was typed, or something that did not change the comment
        QStringList now;
        for (const auto &t: std::as_const(texts)) {
            now.append(t.text);
        }
        if (now.isEmpty() || now == mLastTyped) {
            return;
        }
        mLastTyped = now;
    } else if (texts.isEmpty()) {
        showLabel(mType == LlmSpelling::Markdown ? tr("There is no text to check") : tr("There are no comments to check"), 8000);
        emit finished();
        return;
    }

    if (mType == LlmSpelling::LispBM) {
        LispIndex::instance().update();
        for (const auto &n: LispIndex::instance().names()) {
            names.insert(n);
        }
    }
    mSpelling.start(texts, names, typed);
}

void SpellCheck::stop()
{
    if (mSpelling.isRunning()) {
        mSpelling.stop();
        showLabel(QString());
        emit finished();
    }
}

void SpellCheck::answered(int first, int num, const QVector<LlmSpelling::Suggestion> &found)
{
    // What was found there before is found again
    for (const auto &p: mPlaces.mid(first, num)) {
        mFound.removeIf([&](const Found &f) {
            return f.cursor.selectionStart() < p.cursor.selectionEnd() && f.cursor.selectionEnd() > p.cursor.selectionStart();
        });
    }
    for (const auto &s: found) {
        const auto &p = mPlaces[s.text];
        if (p.cursor.selectedText() != p.before) {
            continue; // It was changed since the start
        }
        const int moved = p.cursor.selectionStart() - p.start;
        Found f;
        f.cursor = QTextCursor(mEdit->document());
        f.cursor.setPosition(s.start + moved);
        f.cursor.setPosition(s.end + moved, QTextCursor::KeepAnchor);
        f.wrong = f.cursor.selectedText();
        f.right = s.right;
        if (!mIgnored.contains({f.wrong, f.right})) {
            mFound.append(f);
        }
    }
    updateFound();
    if (mFound.size() >= kMaxFound) {
        mSpelling.stop();
        done(LlmSpelling::Finished, QString());
    }
}

void SpellCheck::done(LlmSpelling::Result result, const QString &error)
{
    const auto places = mPlaces;
    mPlaces.clear();
    if (mIsTyped) {
        if (result != LlmSpelling::Finished) {
            mLastTyped.clear();
        }
        if (result != LlmSpelling::Finished && result != LlmSpelling::Failed && !places.isEmpty()) {
            // Again when the model has time
            addTyped(places.first().cursor.selectionStart(), places.last().cursor.selectionEnd());
        }
    } else if (result == LlmSpelling::Finished && !mFound.isEmpty()) {
        mShowsFound = true;
        updateFound();
    } else if (result == LlmSpelling::Finished) {
        showLabel(tr("No mistakes found"), 8000);
    } else if (result == LlmSpelling::Failed) {
        showLabel(error.toHtmlEscaped().replace('\n', "<br>") + QString(" <a href=\"settings\">%1</a>").arg(tr("Settings")));
    } else if (result == LlmSpelling::Busy) {
        showLabel(tr("The language model is busy. Try again when it is done."), 8000);
    } else if (result == LlmSpelling::GaveWay) {
        showLabel(tr("The spelling check was stopped, as the language model was asked something else"), 8000);
    } else {
        showLabel(QString());
    }
    emit finished();
}

// ---------------------------------------------------------------------------------------------------------------
// The suggestions
// ---------------------------------------------------------------------------------------------------------------

void SpellCheck::replace(int i)
{
    const auto f = mFound[i];
    QTextCursor(f.cursor).insertText(f.right);
}

void SpellCheck::ignore(int i)
{
    mIgnored.insert({mFound[i].wrong, mFound[i].right});
    mFound.removeIf([this](const Found &f) { return mIgnored.contains({f.wrong, f.right}); });
    updateFound();
}

// Selects the first suggestion after the cursor, or the first one of all
void SpellCheck::goToNext()
{
    const int from = mEdit->textCursor().selectionEnd();
    int next = -1, first = -1;
    for (int i = 0; i < mFound.size(); i++) {
        const int pos = mFound[i].cursor.selectionStart();
        if (first < 0 || pos < mFound[first].cursor.selectionStart()) {
            first = i;
        }
        if (pos >= from && (next < 0 || pos < mFound[next].cursor.selectionStart())) {
            next = i;
        }
    }
    next = next < 0 ? first : next;
    if (next >= 0) {
        mEdit->setTextCursor(mFound[next].cursor);
        mEdit->centerCursor();
        mEdit->setFocus();
    }
}

// The suggestion that is selected in the editor, or -1
int SpellCheck::selected() const
{
    const auto c = mEdit->textCursor();
    for (int i = 0; i < mFound.size(); i++) {
        if (c.hasSelection() && c.selectionStart() == mFound[i].cursor.selectionStart() &&
                c.selectionEnd() == mFound[i].cursor.selectionEnd()) {
            return i;
        }
    }
    return -1;
}

// Shows what is left in the editor and in the message
void SpellCheck::updateFound()
{
    emit markersChanged();
    updateMessage();
}

// The message with the number of suggestions, or with the one that is selected
void SpellCheck::updateMessage()
{
    if (!mShowsFound) {
        return;
    }
    if (mFound.isEmpty()) {
        showLabel(QString());
        return;
    }

    auto link = [](const QString &name, const QString &text) {
        return QString("<a href=\"%1\">%2</a>").arg(name, text.toHtmlEscaped());
    };
    const QString space("&nbsp;&nbsp; ");
    const int i = selected(), num = mFound.size();
    QString text;
    if (i < 0) {
        text = link("next", num == 1 ? tr("1 suggestion") : tr("%1 suggestions").arg(num));
    } else {
        const auto place = 1 + std::count_if(mFound.begin(), mFound.end(), [&](const Found &f) {
            return f.cursor.selectionStart() < mFound[i].cursor.selectionStart();
        });
        text = tr("%1 of %2:").arg(place).arg(num) + QString(" %1 &rarr; <b>%2</b>").
                arg(mFound[i].wrong.toHtmlEscaped(), mFound[i].right.toHtmlEscaped()) + space +
                link("replace", tr("Replace")) + space + link("ignore", tr("Ignore")) +
                (num > 1 ? space + link("next", tr("Next")) : QString());
    }
    showLabel(text + space + link("close", tr("Close")));
    mShowsFound = true;
}

void SpellCheck::addToMenu(QMenu *menu, const QPoint &pos)
{
    menu->addSeparator();
    const int i = foundAt(pos);
    if (i >= 0) {
        // It can move or go away while the menu is open
        const auto cursor = mFound[i].cursor;
        auto now = [this, cursor]() {
            for (int i = 0; i < mFound.size(); i++) {
                if (mFound[i].cursor == cursor) {
                    return i;
                }
            }
            return -1;
        };
        menu->addAction(tr("Replace with \"%1\"").arg(mFound[i].right), this, [this, now]() {
            if (now() >= 0) {
                replace(now());
            }
        });
        menu->addAction(tr("Ignore Suggestion"), this, [this, now]() {
            if (now() >= 0) {
                ignore(now());
            }
        });
    }
    if (mSpelling.isRunning() && !mIsTyped) {
        menu->addAction(tr("Stop Checking Spelling"), this, &SpellCheck::stop);
    } else {
        menu->addAction(mEdit->textCursor().hasSelection() ? tr("Check Spelling of Selection") : tr("Check Spelling"),
                        this, &SpellCheck::start);
    }
}

QList<QTextEdit::ExtraSelection> SpellCheck::markers() const
{
    QList<QTextEdit::ExtraSelection> res;
    for (const auto &f: mFound) {
        QTextEdit::ExtraSelection m;
        m.cursor = f.cursor;
        m.format.setUnderlineStyle(QTextCharFormat::WaveUnderline);
        m.format.setUnderlineColor(Utility::getAppQColor("infoText"));
        res.append(m);
    }
    return res;
}

int SpellCheck::foundAt(const QPoint &pos) const
{
    const int p = mEdit->cursorForPosition(pos).position();
    for (int i = 0; i < mFound.size(); i++) {
        if (p >= mFound[i].cursor.selectionStart() && p <= mFound[i].cursor.selectionEnd()) {
            return i;
        }
    }
    return -1;
}

// ---------------------------------------------------------------------------------------------------------------
// The message in the corner
// ---------------------------------------------------------------------------------------------------------------

// It is there until it is closed, or for some ms
void SpellCheck::showLabel(const QString &text, int time)
{
    mShowsFound = false;
    if (!mLabel) {
        if (text.isEmpty()) {
            return;
        }
        mLabel = new QLabel(mEdit);
        connect(mLabel, &QLabel::linkActivated, this, [this](const QString &link) {
            const int i = selected();
            if (link == "next") {
                goToNext();
            } else if (link == "replace" && i >= 0) {
                replace(i);
                goToNext();
            } else if (link == "ignore" && i >= 0) {
                ignore(i);
                goToNext();
            } else if (link == "settings") {
                LlmModels::open(mEdit);
                showLabel(QString());
            } else {
                stop();
                showLabel(QString());
            }
        }, Qt::QueuedConnection); // A label must not get another text while it handles the click
    }
    // As the box of the C code, set here so that it follows theme changes
    mLabel->setStyleSheet(QString("QLabel { background: %1; color: %2; border: 1px solid %3; border-radius: 6px; "
                                  "padding: 4px 7px; }").arg(Utility::getAppHexColor("raisedBackground"),
                                                             Utility::getAppHexColor("titleText"),
                                                             Utility::getAppHexColor("lineStrongSolid")));
    mLabel->setText(text);
    mLabel->setVisible(!text.isEmpty());
    placeLabel();
    if (time > 0) {
        QTimer::singleShot(time, mLabel, [this, text]() {
            if (mLabel->text() == text) {
                mLabel->hide();
            }
        });
    }
}

void SpellCheck::placeLabel()
{
    const QRect view = mEdit->viewport()->geometry();
    const int most = view.width() - 20;
    mLabel->setWordWrap(false);
    QSize size = mLabel->sizeHint();
    if (size.width() > most) {
        mLabel->setWordWrap(true);
        size = QSize(most, mLabel->heightForWidth(most));
    }
    mLabel->resize(size);
    mLabel->move(view.right() - mLabel->width() - 10, view.bottom() - mLabel->height() - 10);
    mLabel->raise();
}

bool SpellCheck::eventFilter(QObject *obj, QEvent *event)
{
    if (obj == mEdit && event->type() == QEvent::Resize && mLabel && mLabel->isVisible()) {
        QTimer::singleShot(0, this, &SpellCheck::placeLabel);
    } else if (obj == mEdit->viewport() && event->type() == QEvent::ToolTip && !mFound.isEmpty()) {
        const auto help = static_cast<QHelpEvent*>(event);
        const int i = foundAt(help->pos());
        if (i >= 0) {
            QToolTip::showText(help->globalPos(), QString("%1 \u2192 %2").arg(mFound[i].wrong, mFound[i].right), mEdit->viewport());
            return true;
        }
    }
    return QObject::eventFilter(obj, event);
}
