/*
    Copyright 2016 - 2017 Benjamin Vedder	benjamin@vedder.se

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

#include "displaypercentage.h"
#include "utility.h"
#include <QPainter>
#include <QPaintEvent>
#include <cmath>

DisplayPercentage::DisplayPercentage(QWidget *parent) : QWidget(parent)
{
    mText = "";
    mIsDual = false;
    mValue = 0.0;

    mTextLast = mText;
    mIsDualLast = mIsDual;
    mValueLast = mValue;

    mTimer = new QTimer(this);
    mTimer->start(34);
    connect(mTimer, SIGNAL(timeout()), this, SLOT(timerSlot()));
}

QString DisplayPercentage::text() const
{
    return mText;
}

void DisplayPercentage::setText(const QString &text)
{
    mText = text;
}

bool DisplayPercentage::isDual() const
{
    return mIsDual;
}

void DisplayPercentage::setDual(bool hasNegative)
{
    mIsDual = hasNegative;
}

double DisplayPercentage::value() const
{
    return mValue;
}

void DisplayPercentage::setValue(double value)
{
    mValue = value;
}

void DisplayPercentage::timerSlot()
{
    if (mText != mTextLast || mIsDual != mIsDualLast || mValue != mValueLast) {
        update();

        mTextLast = mText;
        mIsDualLast = mIsDual;
        mValueLast = mValue;
    }
}

// The text over a slim level line, or the line alone when a few pixels high
void DisplayPercentage::paintEvent(QPaintEvent *event)
{
    (void)event;
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    if (!isEnabled()) {
        painter.setOpacity(0.45);
    }

    const int w = width(), h = height();
    const double v = qBound(-1.0, mValue / 100.0, 1.0);
    const double lineH = h <= 6 ? h : 4.0;
    const double x0 = mIsDual ? w / 2.0 : (v < 0.0 ? w : 0.0);
    const double len = v * (mIsDual ? w / 2.0 : w);
    painter.setPen(Utility::getAppQColor("mutedText"));
    painter.drawText(QRectF(0, 0, w, h - lineH - 2), Qt::AlignLeft | Qt::AlignVCenter, mText);
    painter.fillRect(QRectF(0, h - lineH, w, lineH), Utility::getAppQColor("line"));
    painter.fillRect(QRectF(qMin(x0, x0 + len), h - lineH, fabs(len), lineH), Utility::getAppQColor("lightAccent"));
    if (mIsDual) {
        painter.fillRect(QRectF(x0 - 0.5, h - lineH, 1, lineH), Utility::getAppQColor("mutedText"));
    }
}
