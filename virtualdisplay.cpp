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

#include "virtualdisplay.h"
#include "utility.h"
#ifdef HAS_LISPBM
#include "dashsim/dashcheck.h"
#include "dashsim/dashsim.h"
#endif
#include <QGuiApplication>
#include <QPainter>
#include <QPointer>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickRenderControl>
#include <QQuickView>
#include <QScreen>
#include <QSettings>
#include <QTimer>

namespace {
QPointer<QQuickView> dashWindow;

#ifdef HAS_LISPBM
QStringList strings(const std::vector<std::string> &list)
{
    QStringList res;
    for (const auto &s: list) {
        res.append(QString::fromLatin1(s.c_str()));
    }
    return res;
}
#endif
}

VirtualDisplay::VirtualDisplay(QQuickItem *parent) :
    QQuickPaintedItem(parent), mWindowOpen(windowOpen())
{
    auto timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, &VirtualDisplay::refresh);
    timer->start(50);
}

void VirtualDisplay::refresh()
{
    if (mWindowOpen != windowOpen()) {
        mWindowOpen = windowOpen();
        emit windowOpenChanged();
    }

#ifdef HAS_LISPBM
    auto vesc = VirtualVesc::withDash();
    DashSim *sim = vesc ? vesc->dash() : nullptr;
    if (!sim) {
        return;
    }

    const auto &info = DashSim::info(sim->type());
    const bool on = vesc->isRunning();
    const QVariantMap dash = {
        {"name", info.name}, {"width", info.width}, {"height", info.height},
        {"buttons", info.buttons}, {"lever", info.lever}, {"gnss", info.gnss}, {"on", on}, {"terminal", vesc->dashRunning() < 0},
        {"dir", QUrl::fromLocalFile(vesc->dashDir())}};
    if (dash != mDash) {
        mFrame = 0;
    }

    std::vector<uint32_t> rgb;
    const double light = on ? sim->backlight() : 0.0; // Without power it is dark
    if (sim->picture(rgb, &mFrame) || light != mLight) {
        if (!rgb.empty()) {
            mImage = QImage(reinterpret_cast<const uchar*>(rgb.data()), info.width, info.height,
                            QImage::Format_RGB32).copy();
        }
        mLight = light;
        update();
    }

    const auto r = sim->report();
    const QVariantMap load = {
        {"pressed", sim->buttonsPressed()}, {"notes", strings(r.notes)}, {"problems", strings(r.warnings)},
        {"load", r.load}, {"loadMax", r.loadMax}, {"cells", r.cells}, {"cellsUsedMax", r.cellsUsedMax},
        {"memory", r.memory}, {"memoryUsed", r.memoryUsed}, {"memoryUsedMax", r.memoryUsedMax},
        {"hostLoad", r.hostLoad}, {"gnss", vesc->gnss()}, {"route", vesc->route()}, {"errors", r.errors}};
    if (dash != mDash || load != mLoad) {
        mDash = dash;
        mLoad = load;
        emit dashChanged();
    }
#endif
}

void VirtualDisplay::paint(QPainter *painter)
{
    if (mImage.isNull()) {
        return;
    }
    painter->setRenderHint(QPainter::SmoothPixmapTransform);
    painter->drawImage(boundingRect(), mImage);
    // Dimmed, but not as dark as it would be next to daylight
    painter->fillRect(boundingRect(), QColor(0, 0, 0, int(255 * (mLight > 0.0 ? 0.5 * (1.0 - mLight) : 1.0))));
}

bool VirtualDisplay::sim(const QString &cmd)
{
    auto vesc = VirtualVesc::withDash();
    return vesc && vesc->simCmd(cmd);
}

void VirtualDisplay::check()
{
#ifdef HAS_LISPBM
    auto vesc = VirtualVesc::withDash();
    if (!vesc || (mCheck && mCheck->isRunning())) {
        return;
    }
    delete mCheck;
    mCheck = nullptr;

    // With the package that is on the ESC now, if there is one
    QStringList files;
    for (int id: {VirtualVesc::DASH_CAN_ID, -1}) {
        const QByteArray code = vesc->storedLisp(id);
        QFile file(mCheckDir.filePath(id < 0 ? "esc.bin" : "display.bin"));
        files.append(!code.isEmpty() && file.open(QIODevice::WriteOnly) && file.write(code) > 0 ? file.fileName() : "");
    }
    if (!files.first().isEmpty()) {
        mCheck = new DashCheck(this);
        connect(mCheck, &DashCheck::caseDone, this, &VirtualDisplay::checksChanged);
        mCheck->start(DashSim::info(vesc->dash()->type()).id, files.first(), files.last(), "", mCheckDir.path());
    }
    emit checksChanged();
#endif
}

QVariantList VirtualDisplay::checks() const
{
    QVariantList res;
#ifdef HAS_LISPBM
    for (const auto &c: mCheck ? mCheck->cases() : QVector<DashCheck::Case>()) {
        res.append(QVariantMap({{"name", c.name}, {"done", c.done}, {"problems", c.problems.join("\n")},
                                {"picture", QFile::exists(c.picture) ? QUrl::fromLocalFile(c.picture) : QUrl()}}));
    }
#endif
    return res;
}

bool VirtualDisplay::windowOpen()
{
    return dashWindow && dashWindow->isVisible();
}

void VirtualDisplay::setWindowOpen(bool open)
{
    if (open == windowOpen()) {
        return;
    }
    if (!open) {
        dashWindow->close();
        return;
    }

    // It goes with the window of the page
    QWindow *owner = nullptr;
    if (window()) {
        owner = QQuickRenderControl::renderWindowFor(window());
        for (owner = owner ? owner : window();owner->parent();owner = owner->parent()) {}
    }
    openWindow(owner);
}

void VirtualDisplay::openWindow(QWindow *owner)
{
    if (windowOpen()) {
        return;
    }

    auto w = new QQuickView;
    dashWindow = w;
    w->setTitle(tr("Simulated Display"));
    w->setColor(Utility::getAppQColor("darkBackground"));
    w->engine()->rootContext()->setContextProperty("Utility", new Utility(w));
    w->setResizeMode(QQuickView::SizeRootObjectToView);
    w->setSource(QUrl("qrc:/res/virtual_vesc/DashWindow.qml"));

    // Above its owner, and it closes when VESC Tool does
    if (owner) {
        w->setTransientParent(owner);
    }

    w->setMinimumSize(QSize(440, 460));
    const QRect last = QSettings().value("simDisplayWindow").toRect();
    if (last.isValid() && QGuiApplication::screenAt(last.center())) {
        w->setGeometry(last);
    } else {
        w->resize(520, 680);
    }

    connect(w, &QWindow::visibleChanged, w, [w](bool visible) {
        if (!visible) {
            QSettings().setValue("simDisplayWindow", w->geometry());
            w->deleteLater();
            if (auto vesc = VirtualVesc::withDash()) {
                vesc->dashRunEnd();
            }
        }
    });
    connect(qApp, &QCoreApplication::aboutToQuit, w, [w]() { delete w; });
    w->show();
}
