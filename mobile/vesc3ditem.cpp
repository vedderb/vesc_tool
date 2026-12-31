/*
    Copyright 2021 Benjamin Vedder	benjamin@vedder.se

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

#include "vesc3ditem.h"
#include <QtDebug>
#include <QApplication>



Vesc3dItem::Vesc3dItem(QQuickItem *parent) : QQuickPaintedItem(parent)
{
    mVesc3d.setBgColor(0, 0, 0, 0);
    setRenderTarget(QQuickPaintedItem::FramebufferObject);
    setAntialiasing(true);
}

void Vesc3dItem::setRotation(double roll, double pitch, double yaw)
{
    if (mLastCornerImg.isNull() || mVesc3d.size() != viewSize() ||
            abs(roll - mRoll) > 0.005 || abs(pitch - mPitch) > 0.005 || abs(yaw - mYaw) > 0.005) {
        mVesc3d.setRollPitchYaw(roll * 180.0 / M_PI, pitch * 180.0 / M_PI, yaw * 180.0 / M_PI);
        // Only remember the angles once they are drawn, so that the next call tries again
        if (updateImage()) {
            mRoll = roll; mPitch = pitch; mYaw = yaw;
            update();
        }
    }
}

void Vesc3dItem::setRotationQuat(double q0, double q1, double q2, double q3)
{
    mVesc3d.setQuanternions(q0, q1, q2, q3);
    updateImage();
    update();
}

void Vesc3dItem::paint(QPainter *painter)
{
    painter->fillRect(boundingRect(), Qt::transparent);
    if (!mLastCornerImg.isNull()) {
        painter->drawImage(boundingRect(), mLastCornerImg, mLastCornerImg.rect());
    }
}

// The item is sized in pixels, the widget applies the device pixel ratio itself
QSize Vesc3dItem::viewSize() const
{
    return (size() / qApp->devicePixelRatio()).toSize();
}

// Returns false when nothing was drawn
bool Vesc3dItem::updateImage()
{
    QSize s = viewSize();

    if (qApp->applicationState() != Qt::ApplicationState::ApplicationActive || s.isEmpty()) {
        return false;
    }

    if (mVesc3d.size() != s) {
        mVesc3d.resize(s);
        // The widget is never shown, only rendering it applies the new size. This needs a valid
        // target.
        QImage unused(1, 1, QImage::Format_ARGB32_Premultiplied);
        mVesc3d.render(&unused, QPoint(), QRegion(), QWidget::RenderFlags());
    }

    mLastCornerImg = mVesc3d.grabFramebuffer();
    return !mLastCornerImg.isNull();
}
