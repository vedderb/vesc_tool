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

#ifndef VISIBLETIMER_H
#define VISIBLETIMER_H

#include <QEvent>
#include <QTimer>
#include <QWidget>

// Pause UI refreshes while the widget or one of its parents is hidden.
class VisibleTimer final : public QTimer
{
public:
    VisibleTimer(QWidget *widget, int ms) : QTimer(widget)
    {
        setInterval(ms);
        widget->installEventFilter(this);
        if (widget->isVisible()) {
            start();
        }
    }

protected:
    bool eventFilter(QObject *, QEvent *event) override
    {
        if (event->type() == QEvent::Show) {
            start();
        } else if (event->type() == QEvent::Hide) {
            stop();
        }
        return false;
    }
};

#endif // VISIBLETIMER_H
