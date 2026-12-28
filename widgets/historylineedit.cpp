/*
    Copyright 2018 Benjamin Vedder	benjamin@vedder.se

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

#include "historylineedit.h"
#include <QDebug>
#include <QApplication>
#include <QAbstractItemView>

HistoryLineEdit::HistoryLineEdit(QWidget *parent) :
    QLineEdit(parent)
{
    mIndexNow = 0;
    installEventFilter(this);
}

void HistoryLineEdit::addToHistory(const QString &command)
{
    if (!command.trimmed().isEmpty() && (mHistory.isEmpty() || mHistory.last() != command)) {
        mHistory.append(command);
    }
    mIndexNow = 0;
    mCurrentText.clear();
}

bool HistoryLineEdit::eventFilter(QObject *object, QEvent *e)
{
    Q_UNUSED(object);

    if (e->type() == QEvent::KeyPress) {
        QKeyEvent *keyEvent = static_cast<QKeyEvent *>(e);

        switch(keyEvent->key()) {
        case Qt::Key_Up:
        case Qt::Key_Down:
        case Qt::Key_Return:
        case Qt::Key_Enter:
            break;

        default:
            return false;
        }

        bool retval = true;

        switch(keyEvent->key()) {
        case Qt::Key_Up: {
            if (mIndexNow == 0) {
                mCurrentText = text();
            }

            mIndexNow--;

            int ind = mHistory.size() + mIndexNow;
            if (ind >= 0 && ind < mHistory.size()) {
                setText(mHistory.at(ind));
            } else {
                mIndexNow++;
            }
        } break;

        case Qt::Key_Down:
            mIndexNow++;

            if (mIndexNow >= 0) {
                if (mIndexNow == 0) {
                    setText(mCurrentText);
                }
                mIndexNow = 0;
            } else {
                int ind = mHistory.size() + mIndexNow;
                if (ind >= 0 && ind < mHistory.size()) {
                    setText(mHistory.at(ind));
                }
            }
            break;

        case Qt::Key_Return:
        case Qt::Key_Enter:
            addToHistory(text());
            retval = false;
            break;

        default:
            break;
        }

        return retval;
    }

    return false;
}

bool HistoryLineEdit::event(QEvent *e)
{
    // While a list of suggestions is shown it gets the keys and sends them here first
    auto list = qobject_cast<QAbstractItemView*>(QApplication::activePopupWidget());
    if (e->type() == QEvent::KeyPress && list && list->focusProxy() == this) {
        switch (static_cast<QKeyEvent*>(e)->key()) {
        case Qt::Key_Return:
        case Qt::Key_Enter:
            // The name is complete, so there is nothing to choose
            if (text().left(cursorPosition()).endsWith(list->currentIndex().data().toString())) {
                list->hide();
                QApplication::sendEvent(this, e);
                e->accept();
                return true;
            }
            Q_FALLTHROUGH();
        case Qt::Key_Escape:
        case Qt::Key_Tab:
        case Qt::Key_Backtab:
            e->ignore();
            return true;
        default:
            break;
        }
    }

    return QLineEdit::event(e);
}
