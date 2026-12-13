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

#include "displaybar.h"
#include "utility.h"
#include <QPainter>
#include <cmath>

DisplayBar::DisplayBar(QWidget *parent) : QWidget(parent)
{
    mName = "Current";
    mRange = 60.0;
    mRangeNeg = 0.0;
    mVal = 0.0;
    mPeak = 0.0;
    mBraking = false;
    mUnit = " A";
    mDecimals = 2;
}

// The name, a tape of segments that fills from the zero in the middle and the value in a readout
void DisplayBar::paintEvent(QPaintEvent *event)
{
    (void)event;
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    // On the gauge housing of the bottom bar, which is black in the dark theme
    const bool dark = Utility::isDarkMode();
    const QColor cText = Utility::getAppQColor("titleText"), cMuted = Utility::getAppQColor("mutedText");
    const QColor cLit(47, 183, 242), cBrake(63, 212, 135), cHot = Utility::getAppQColor("warningText");
    const QColor ink = dark ? QColor(Qt::white) : cText;
    auto inkA = [&ink](int alpha) { QColor c = ink; c.setAlpha(alpha); return c; };
    const int w = width(), h = height();

    // Leave room for the segments on narrow bars. The unit stays visible.
    const bool compact = h <= 20;
    const int labelWidth = compact ? 56 : 64;
    const int nameW = w >= 275 ? labelWidth : 0;
    const int readW = compact ? 80 : 92;

    QFont font = this->font();
    font.setPointSize(compact ? 8 : 9);
    font.setWeight(QFont::Medium);
    font.setLetterSpacing(QFont::AbsoluteSpacing, compact ? 0.5 : 1.3);
    painter.setFont(font);
    painter.setPen(cMuted);
    painter.drawText(QRect(0, 0, nameW, h), Qt::AlignLeft | Qt::AlignVCenter, mName.toUpper());

    QRectF read(w - readW + 0.5, 1.5, readW - 1, h - 3);
    painter.setPen(inkA(23));
    painter.setBrush(Utility::getAppQColor(dark ? "black" : "normalBackground"));
    painter.drawRoundedRect(read, 5, 5);
    font.setLetterSpacing(QFont::AbsoluteSpacing, 0);
    painter.setFont(font);
    painter.setPen(cMuted);
    painter.drawText(read.adjusted(0, 1, -7, 0), Qt::AlignRight | Qt::AlignVCenter, mUnit.trimmed());
    font.setPointSize(compact ? 11 : 14);
    painter.setFont(font);
    painter.setPen(cText);
    painter.drawText(read.adjusted(0, 0, -20, 0), Qt::AlignRight | Qt::AlignVCenter, QString::number(mVal, 'f', mDecimals));

    // Segments: lit up to the value, amber in the last tenth before the limit of their side, dark past it
    const double pitch = 4.5, segW = 3.0, top = 2.0;
    const double segH = h - (compact ? 7.0 : 9.0);
    const double cx = std::round((nameW + w - readW) / 2.0);
    const int n = ((w - readW - nameW) / 2.0 - 12.0) / pitch;
    if (n < 1 || mRange <= 0.0) {
        return;
    }
    const double v = qBound(-1.0, mVal / mRange, 1.0);
    QColor cHotDim = Utility::getAppQColor("warning");
    cHotDim.setAlpha(66);
    painter.setPen(Qt::NoPen);
    for (int side = -1;side <= 1;side += 2) {
        double limit = (side < 0 && mRangeNeg > 0.0) ? mRangeNeg / mRange : 1.0;
        for (int i = 0;i < n;i++) {
            double f = (i + 0.5) / n;
            bool lit = side * v > 0.0 && f <= fabs(v) + 0.5 / n;
            bool hot = f > limit * 0.9;
            QColor c = f > limit + 0.5 / n ? inkA(7) : hot ? cHotDim : inkA(19);
            if (lit) {
                c = hot ? cHot : mBraking ? cBrake : cLit;
            }
            painter.setBrush(c);
            painter.drawRoundedRect(QRectF(side > 0 ? cx + 2.5 + i * pitch : cx - 2.5 - i * pitch - segW, top, segW, segH), 1, 1);
        }
    }

    painter.fillRect(QRectF(cx - 0.5, top - 1, 1, segH + 4), inkA(216));
    for (double f: {0.25, 0.5, 0.75, 1.0}) {
        for (int side = -1;side <= 1;side += 2) {
            painter.fillRect(QRectF(std::round(cx + side * (2.5 + f * n * pitch)), top + segH + 2, 1, 2), inkA(71));
        }
    }

    if (peakVisible()) {
        const double peak = qBound(-1.0, mPeak / mRange, 1.0);
        painter.fillRect(QRectF(cx + (peak > 0.0 ? 1 : -1) * (2.5 + fabs(peak) * n * pitch) - 1, top, 2, segH), ink);
    }
}

bool DisplayBar::peakVisible() const
{
    return mRange > 0.0 && qMin(fabs(mPeak), mRange) > fabs(mVal) + 0.02 * mRange;
}

int DisplayBar::decimals() const
{
    return mDecimals;
}

void DisplayBar::setDecimals(int decimals)
{
    if (mDecimals != decimals) {
        mDecimals = decimals;
        update();
    }
}

QString DisplayBar::unit() const
{
    return mUnit;
}

void DisplayBar::setUnit(const QString &unit)
{
    if (mUnit != unit) {
        mUnit = unit;
        update();
    }
}

double DisplayBar::val() const
{
    return mVal;
}

void DisplayBar::setVal(double val)
{
    // Check before decay so the last frame also clears the peak marker.
    const bool redraw = mVal != val || peakVisible();
    mVal = val;
    mPeak = fabs(val) > fabs(mPeak) ? val : mPeak * 0.97;
    if (redraw) {
        update();
    }
}

// The limit of the negative side, when it is lower than the range
void DisplayBar::setRangeNeg(double range)
{
    if (mRangeNeg != range) {
        mRangeNeg = range;
        update();
    }
}

// Braking is shown in green
void DisplayBar::setBraking(bool braking)
{
    if (mBraking != braking) {
        mBraking = braking;
        update();
    }
}

double DisplayBar::range() const
{
    return mRange;
}

void DisplayBar::setRange(double range)
{
    if (mRange != range) {
        mRange = range;
        update();
    }
}

QString DisplayBar::name() const
{
    return mName;
}

void DisplayBar::setName(const QString &name)
{
    if (mName != name) {
        mName = name;
        update();
    }
}
