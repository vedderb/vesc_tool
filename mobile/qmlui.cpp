/*
    Copyright 2017 - 2019 Benjamin Vedder	benjamin@vedder.se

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

#include "qmlui.h"

#if defined(Q_OS_IOS) || defined(Q_OS_ANDROID)
#include "ridesession.h"
#endif

#include <QQuickStyle>
#include <QApplication>
#include <QQuickWindow>
#include <QQmlComponent>
#include <QQmlFileSelector>

VescInterface *QmlUi::mVesc = nullptr;

QmlUi::QmlUi(QObject *parent) : QObject(parent)
{
    mEngine = nullptr;
#ifdef DEBUG_BUILD
    qApp->installEventFilter(this);
#endif
}

QmlUi::~QmlUi()
{
    // See stopCustomGui()
    delete mCustomGuiRoot;

    // Before mUtil, which is a context property of the engine
    delete mEngine;
}

bool QmlUi::startQmlUi()
{
    if (!mEngine) {
        mEngine = new QQmlApplicationEngine(this);
        Utility::sharpenQmlImages(mEngine);
    }

    qmlRegisterSingletonType<VescInterface>("Vedder.vesc.vescinterface", 1, 0, "VescIf", vescinterface_singletontype_provider);
    qmlRegisterSingletonType<Utility>("Vedder.vesc.utility", 1, 0, "Utility", utility_singletontype_provider);
#if defined(Q_OS_IOS) || defined(Q_OS_ANDROID)
    auto *vesc = mEngine->singletonInstance<VescInterface *>(
                qmlTypeId("Vedder.vesc.vescinterface", 1, 0, "VescIf"));
    mEngine->setInitialProperties({{"rideSession", QVariant::fromValue(new RideSession(vesc, mEngine))}});
#endif

    mEngine->load(QUrl(QLatin1String("qrc:/mobile/main.qml")));
    return !mEngine->rootObjects().isEmpty();
}

bool QmlUi::eventFilter(QObject *object, QEvent *e)
{
    (void)object;

    if (e->type() == QEvent::KeyPress || e->type() == QEvent::KeyRelease) {
        QKeyEvent *keyEvent = static_cast<QKeyEvent *>(e);
        bool isPress = e->type() == QEvent::KeyPress;

        if (isPress && !keyEvent->isAutoRepeat()) {
            switch(keyEvent->key()) {
            case Qt::Key_F5:
                // See stopCustomGui()
                delete mCustomGuiRoot;
                delete mEngine;
                mEngine = new QQmlApplicationEngine(this);
//                mEngine->load(QUrl(QLatin1String("mobile/main.qml")));
                mEngine->load(QUrl(QLatin1String("/home/benjamin/Nextcloud/Dokument/QtCreator/vesc_tool/mobile/main.qml")));
                return true;

            default:
                break;
            }
        }
    }

    return false;
}

void QmlUi::setVisible(bool visible)
{
    if (mEngine) {
        QObject *rootObject = mEngine->rootObjects().first();
        QQuickWindow *window = qobject_cast<QQuickWindow *>(rootObject);
        if (window) {
            window->setVisible(visible);
        }
    }
}

void QmlUi::startCustomGui(VescInterface *vesc, QString qmlFile, int width, int height)
{
    stopCustomGui();

    // load() can only create in the root context. Of what it does on its first use, the window needs
    // quit() and exit() connected, file selectors, and its incubation controller set, for
    // asynchronous loading.
    mEngine = new QQmlApplicationEngine(this);
    Utility::sharpenQmlImages(mEngine);
    connect(mEngine, &QQmlEngine::quit, qApp, &QCoreApplication::quit, Qt::QueuedConnection);
    connect(mEngine, &QQmlEngine::exit, qApp, &QCoreApplication::exit, Qt::QueuedConnection);
    new QQmlFileSelector(mEngine, mEngine);

    auto context = Utility::createQmlContext(mEngine, vesc, &mUtil, this);
    QQmlComponent component(mEngine, QUrl(qmlFile));
    mCustomGuiRoot = component.isReady() ? component.beginCreate(context) : nullptr;
    if (mCustomGuiRoot) {
        if (auto window = qobject_cast<QQuickWindow *>(mCustomGuiRoot)) {
            mEngine->setIncubationController(window->incubationController());
        }
        component.completeCreate();

        if (width > 0) {
            mCustomGuiRoot->setProperty("width", width);
        }

        if (height > 0) {
            mCustomGuiRoot->setProperty("height", height);
        }
    } else {
        for (const auto &error: component.errors()) {
            qWarning() << error;
        }
    }

    if (!mImportPathList.isEmpty()) {
        mEngine->setImportPathList(mImportPathList);
    }
}

void QmlUi::stopCustomGui()
{
    // Before the engine, as QQmlApplicationEngine does with what load() creates
    delete mCustomGuiRoot;

    if (mEngine) {
        mEngine->deleteLater();
        mEngine = nullptr;
    }
}

bool QmlUi::isCustomGuiRunning()
{
    return mEngine != nullptr;
}

QQuickWindow *QmlUi::customGuiWindow()
{
    return qobject_cast<QQuickWindow *>(mCustomGuiRoot);
}

void QmlUi::emitReloadCustomGui(QString fileName)
{
    emit reloadFile(fileName);
}

void QmlUi::emitReloadQml(QString str, QString fileUrl)
{
    emit reloadQml(str, fileUrl);
}

void QmlUi::emitReloadQmlUrl(QString url)
{
    emit reloadQmlUrl(url);
}

void QmlUi::emitToggleFullscreen()
{
    emit toggleFullscreen();
}

void QmlUi::emitMoveToOtherScreen()
{
    emit moveToOtherScreen();
}

void QmlUi::emitMoveToFirstScreen()
{
    emit moveToFirstScreen();
}

void QmlUi::emitRotateScreen(double rot)
{
    emit rotateScreen(rot);
}

void QmlUi::clearQmlCache()
{
    if (mEngine) {
        mEngine->clearComponentCache();
    }
}

void QmlUi::setImportPathList(QStringList paths)
{
    mImportPathList = paths;

    if (mEngine) {
        mEngine->setImportPathList(paths);
    }
}

VescInterface *QmlUi::vesc()
{
    return mVesc;
}

// For the UIs other than the mobile one, which creates its VescInterface in its singleton.
// The desktop UI has an engine per page, so qmlRegisterSingletonInstance(), which binds the
// instance to one engine, can't be used.
void QmlUi::registerSingletons(VescInterface *vesc)
{
    qmlRegisterSingletonType<VescInterface>("Vedder.vesc.vescinterface", 1, 0, "VescIf",
                                            [vesc](QQmlEngine *, QJSEngine *) -> QObject * {
        QJSEngine::setObjectOwnership(vesc, QJSEngine::CppOwnership);
        return vesc;
    });
    qmlRegisterSingletonType<Utility>("Vedder.vesc.utility", 1, 0, "Utility", utility_singletontype_provider);
}

QObject *QmlUi::vescinterface_singletontype_provider(QQmlEngine *engine, QJSEngine *scriptEngine)
{
    (void)engine;
    (void)scriptEngine;

    VescInterface *vesc = new VescInterface();
    mVesc = vesc;
    vesc->fwConfig()->loadParamsXml(Utility::configPath("fw.xml"));
    Utility::configLoadLatest(vesc);

    return vesc;
}

QObject *QmlUi::utility_singletontype_provider(QQmlEngine *engine, QJSEngine *scriptEngine)
{
    (void)engine;
    (void)scriptEngine;

    Utility *util = new Utility();

    return util;
}
