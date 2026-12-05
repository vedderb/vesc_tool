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

#ifndef MAPPLOT_H
#define MAPPLOT_H

#include <QWidget>

// One input on its full span with the captured range, and its output, like MapChannel in PpmMap.qml
class MapPlot : public QWidget
{
public:
    explicit MapPlot(QWidget *parent = nullptr);
    void setChannel(const QString &caption, const QString &unit, int decimals, double from, double to);
    void setValues(double now, double output);
    // No captured range while end is not above start. Below 0 there is no center mark.
    void setRange(double start, double end, double center = -1.0);
    // Output from -100 to 100 % instead of 0 to 100 %
    void setCentered(bool centered);
    void setNote(const QString &note);
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QString mCaption;
    QString mUnit;
    QString mNote;
    int mDecimals;
    double mFrom;
    double mTo;
    double mNow;
    double mOutput;
    double mStart;
    double mEnd;
    double mCenter;
    bool mCentered;

    QFont captionFont() const;
    QFont outputFont() const;
    int sideWidth(bool left) const;
};

#endif // MAPPLOT_H
