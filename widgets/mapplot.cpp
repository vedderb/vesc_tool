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

#include "mapplot.h"
#include "utility.h"
#include <QPainter>
#include <QRegularExpression>

MapPlot::MapPlot(QWidget *parent) : QWidget(parent)
{
    mDecimals = 2;
    mFrom = 0.0;
    mTo = 1.0;
    mNow = 0.0;
    mOutput = 0.0;
    mStart = 0.0;
    mEnd = 0.0;
    mCenter = -1.0;
    mCentered = false;
}

void MapPlot::setChannel(const QString &caption, const QString &unit, int decimals, double from, double to)
{
    mCaption = caption;
    mUnit = unit;
    mDecimals = decimals;
    mFrom = from;
    mTo = to;
    update();
}

void MapPlot::setValues(double now, double output)
{
    mNow = now;
    mOutput = output;
    update();
}

void MapPlot::setRange(double start, double end, double center)
{
    mStart = start;
    mEnd = end;
    mCenter = center;
    update();
}

void MapPlot::setCentered(bool centered)
{
    mCentered = centered;
    update();
}

void MapPlot::setNote(const QString &note)
{
    mNote = note;
    update();
}

QFont MapPlot::captionFont() const
{
    QFont f = font();
    f.setPointSizeF(9);
    return f;
}

QFont MapPlot::outputFont() const
{
    QFont f = font();
    f.setPointSizeF(18);
    f.setWeight(QFont::Medium);
    return f;
}

QSize MapPlot::sizeHint() const
{
    return QSize(sideWidth(true) + sideWidth(false) + 240, minimumSizeHint().height());
}

// When squeezed, the live value goes first and then the track
QSize MapPlot::minimumSizeHint() const
{
    return QSize(48, QFontMetrics(captionFont()).height() + QFontMetrics(outputFont()).height());
}

// Caption and output at the left, note and live value at the right, the track between them
int MapPlot::sideWidth(bool left) const
{
    QFontMetrics fc(captionFont());
    if (left) {
        return qMax(fc.horizontalAdvance(mCaption.toUpper()) + mCaption.size() / 2,
                    QFontMetrics(outputFont()).horizontalAdvance("-100 %")) + 12;
    }

    if (mUnit.isEmpty()) {
        return 0;
    }

    // A number in the note is measured as -100.0, so that the track keeps one length while the value changes
    QString note = QString(mNote).replace(QRegularExpression("-?\\d+(\\.\\d+)?"), "-100.0");
    if (note.size() < mNote.size()) {
        note = mNote;
    }

    QString live = QString("%1 %2").arg(qMax(qAbs(mFrom), qAbs(mTo)), 0, 'f', mDecimals + 1).arg(mUnit);
    return qMax(fc.horizontalAdvance(note.toUpper()) + note.size() / 2, fontMetrics().horizontalAdvance(live)) + 12;
}

void MapPlot::paintEvent(QPaintEvent *event)
{
    (void)event;
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);

    QFont caption = captionFont();
    QFontMetrics fc(caption);
    QFontMetrics fo(outputFont());
    QFont upper = caption;
    upper.setCapitalization(QFont::AllUppercase);
    upper.setLetterSpacing(QFont::AbsoluteSpacing, 0.5);
    p.setFont(upper);
    p.setPen(Utility::getAppQColor("normalText"));
    p.drawText(QRect(0, 0, width(), fc.height()), Qt::AlignLeft | Qt::AlignVCenter, mCaption);

    QRect row(0, fc.height(), width(), fo.height());
    int out = qRound(mOutput);
    p.setFont(outputFont());
    p.setPen(Utility::getAppQColor("titleText"));
    p.drawText(row, Qt::AlignLeft | Qt::AlignVCenter, QString("%1%2 %").arg(mCentered && out > 0 ? "+" : "").arg(out));

    int sideLeft = sideWidth(true);
    int sideRight = width() - sideLeft - sideWidth(false) >= 48 ? sideWidth(false) : 0;

    if (sideRight > 0) {
        p.setFont(upper);
        p.setPen(Utility::getAppQColor("normalText"));
        p.drawText(QRect(0, 0, width(), fc.height()), Qt::AlignRight | Qt::AlignVCenter, mNote);
        p.setFont(font());
        p.setPen(Utility::getAppQColor("normalText"));
        p.drawText(row.adjusted(0, 0, 0, -2), Qt::AlignRight | Qt::AlignBottom,
                   QString("%1 %2").arg(mNow, 0, 'f', mDecimals + 1).arg(mUnit));
    }

    // Inset by the knob radius, so the knob stays inside at the ends. The span grows when the input goes above it.
    double left = sideLeft + 9.0;
    double span = qMax(width() - sideLeft - sideRight - 18.0, 0.0);
    double to = qMax(mTo, mEnd);
    auto posOf = [&](double v) {
        return left + (qBound(mFrom, v, to) - mFrom) / (to - mFrom) * span;
    };
    double cy = 10.0;
    bool captured = mEnd > mStart;

    p.setPen(Qt::NoPen);
    p.setBrush(Utility::getAppQColor("raisedBackground"));
    p.drawRoundedRect(QRectF(left, cy - 3.0, span, 6.0), 3.0, 3.0);

    if (captured) {
        p.setBrush(Utility::getAppQColor("lightAccent"));
        p.drawRoundedRect(QRectF(posOf(mStart), cy - 3.0, posOf(mEnd) - posOf(mStart), 6.0), 3.0, 3.0);

        if (mCenter >= 0.0) {
            p.setBrush(Utility::getAppQColor("titleText"));
            p.drawRoundedRect(QRectF(posOf(mCenter) - 1.0, cy - 7.0, 2.0, 14.0), 1.0, 1.0);
        }
    }

    p.setPen(QPen(Utility::getAppQColor("lightAccent"), 4.0));
    p.setBrush(Utility::getAppQColor("titleText"));
    p.drawEllipse(QPointF(posOf(mNow), cy), 7.0, 7.0);

    // The captured values under their places, not while the range only starts to open up
    if (!captured || posOf(mEnd) - posOf(mStart) <= 100.0) {
        return;
    }

    QList<double> values = {mStart, mEnd};
    if (mCenter >= 0.0) {
        values.insert(1, mCenter);
    }

    p.setFont(caption);
    p.setPen(Utility::getAppQColor("normalText"));
    for (double v: values) {
        QString text = QString("%1 %2").arg(v, 0, 'f', mDecimals).arg(mUnit);
        double w = fc.horizontalAdvance(text);
        double x = qBound(left, posOf(v) - w / 2.0, left + span - w);
        p.drawText(QPointF(x, cy + 10.0 + fc.ascent()), text);
    }
}
