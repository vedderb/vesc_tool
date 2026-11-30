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

#include "hallplot.h"
#include "utility.h"
#include <QPainter>
#include <QtMath>

HallPlot::HallPlot(QWidget *parent) : QWidget(parent)
{
}

void HallPlot::setTable(const QVector<int> &table)
{
    mTable = table;
    update();
}

QSize HallPlot::sizeHint() const
{
    return QSize(128, 96);
}

void HallPlot::paintEvent(QPaintEvent *event)
{
    (void)event;
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    double side = qMin(width(), height());
    QPointF c = QRectF(rect()).center();
    double r = side / 2.0 - 16.0;
    painter.setPen(QPen(Utility::getAppQColor("raisedBackground"), 2));
    painter.drawEllipse(c, r, r);

    if (mTable.size() != 8) {
        return;
    }

    QColor spoke = Utility::getAppQColor("lightAccent");
    spoke.setAlphaF(0.4);
    QFont f = font();
    f.setWeight(QFont::Medium);
    painter.setFont(f);

    // 0 - 200 is one revolution, 255 marks a state that cannot occur. The spokes go under the dots.
    QVector<QPointF> pos(mTable.size());
    for (int i = 0;i < mTable.size();i++) {
        double a = qDegreesToRadians(mTable.at(i) * 1.8 - 90.0);
        pos[i] = c + QPointF(r * qCos(a), r * qSin(a));
        if (mTable.at(i) != 255) {
            painter.setPen(QPen(spoke, 2));
            painter.drawLine(c, pos.at(i));
        }
    }

    painter.setBrush(Utility::getAppQColor("cardBackground"));
    for (int i = 0;i < mTable.size();i++) {
        if (mTable.at(i) != 255) {
            painter.setPen(QPen(Utility::getAppQColor("lightAccent"), 2));
            painter.drawEllipse(pos.at(i), 13.0, 13.0);
            painter.setPen(Utility::getAppQColor("lightText"));
            painter.drawText(QRectF(pos.at(i) - QPointF(14, 14), QSizeF(28, 28)), Qt::AlignCenter, QString::number(i));
        }
    }
}
