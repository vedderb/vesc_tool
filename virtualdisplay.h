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

#ifndef VIRTUALDISPLAY_H
#define VIRTUALDISPLAY_H

#include <QImage>
#include <QQuickPaintedItem>
#include <QTemporaryDir>
#include <QVariantMap>
#include "virtualvesc.h"

class DashCheck;

/*
 * The picture of the simulated display, for the Sim page and the window that it opens. dash is what the display is, and
 * load how much of its time and memory is used.
 */
class VirtualDisplay : public QQuickPaintedItem
{
    Q_OBJECT
    Q_PROPERTY(QVariantMap dash MEMBER mDash NOTIFY dashChanged)
    Q_PROPERTY(QVariantMap load MEMBER mLoad NOTIFY dashChanged)
    Q_PROPERTY(QVariantList checks READ checks NOTIFY checksChanged) // The situations of check, with what went wrong
    // The window with the display. There is one, which stays open when the page that opened it is gone.
    Q_PROPERTY(bool windowOpen READ windowOpen WRITE setWindowOpen NOTIFY windowOpenChanged)
public:
    explicit VirtualDisplay(QQuickItem *parent = nullptr);
    void paint(QPainter *painter) override;
    static bool windowOpen();
    void setWindowOpen(bool open);
    static void openWindow(QWindow *owner); // Stays above the owner, and where it is when it is open already

    // Runs a sim terminal command here, whichever CAN device VESC Tool talks to. Returns false when the simulation does
    // not run in this program.
    Q_INVOKABLE bool sim(const QString &cmd);
    // Runs the code of the display in other situations, see DashCheck
    Q_INVOKABLE void check();
    Q_INVOKABLE QUrl checkDir() const { return QUrl::fromLocalFile(mCheckDir.path()); }
    QVariantList checks() const;

signals:
    void dashChanged();
    void windowOpenChanged();
    void checksChanged();

private:
    void refresh();

    bool mWindowOpen;
    uint32_t mFrame = 0;
    double mLight = 0.0;
    QImage mImage;
    QVariantMap mDash;
    QVariantMap mLoad;
    DashCheck *mCheck = nullptr;
    QTemporaryDir mCheckDir;
};

#endif // VIRTUALDISPLAY_H
