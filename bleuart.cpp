/*
    Copyright 2017 Benjamin Vedder	benjamin@vedder.se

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

#include "bleuart.h"
#include "utility.h"

#include <QDebug>
#include <QLowEnergyConnectionParameters>
#include <QSettings>
#if defined(Q_OS_ANDROID) || defined(Q_OS_MACOS) || defined(Q_OS_IOS)
#include <QCoreApplication>
#include <QPermissions>
#endif

BleUart::BleUart(QObject *parent) : QObject(parent)
{
    mControl = nullptr;
    mService = nullptr;
    mUartServiceFound = false;
    mConnectDone = false;
    mConnectNoTimeout = false;
    mScanFinished = true;
    mInitDone = false;
    mHighPriorityHolds = 0;
    mHighPriorityAlways = false;
    mHighPriorityRequested = false;

    mServiceUuid = "6e400001-b5a3-f393-e0a9-e50e24dcca9e";
    mRxUuid = "6e400002-b5a3-f393-e0a9-e50e24dcca9e";
    mTxUuid = "6e400003-b5a3-f393-e0a9-e50e24dcca9e";
}

BleUart::~BleUart() {
    if (mService) {
        delete mService;
        mService = nullptr;
    }

    if (mControl) {
        delete mControl;
        mControl = nullptr;
    }
}

void BleUart::startScan()
{
#if defined(Q_OS_MACOS) || defined(Q_OS_IOS)
    QBluetoothPermission bluetooth;
    if (qApp->checkPermission(bluetooth) != Qt::PermissionStatus::Granted) {
        qApp->requestPermission(bluetooth, this, [this](const QPermission &permission) {
            if (permission.status() == Qt::PermissionStatus::Granted) {
                startScan();
            } else {
                mScanFinished = true;
                emit scanDone(QVariantMap(), true);
                emit bleError(tr("Bluetooth permission is required. "
                                 "Allow Bluetooth in the application settings."));
            }
        });
        return;
    }
#endif
#ifdef Q_OS_ANDROID
    QLocationPermission location;
    location.setAccuracy(QLocationPermission::Precise);
    if (qApp->checkPermission(location) != Qt::PermissionStatus::Granted) {
        qApp->requestPermission(location, this, [this](const QPermission &permission) {
            if (permission.status() == Qt::PermissionStatus::Granted) {
                startScan();
            } else {
                mScanFinished = true;
                emit scanDone(QVariantMap(), true);
                emit bleError(tr("BLE scan requires precise location permission. "
                                 "Allow precise location in the application settings."));
            }
        });
        return;
    }
#endif
    init();

    mDevs.clear();
    mRssi.clear();
    mScanFinished = false;
    mDeviceDiscoveryAgent->start(QBluetoothDeviceDiscoveryAgent::LowEnergyMethod);
}

void BleUart::startConnect(QString addr, int timeoutMs)
{
#if defined(Q_OS_MACOS) || defined(Q_OS_IOS)
    QBluetoothPermission bluetooth;
    if (qApp->checkPermission(bluetooth) != Qt::PermissionStatus::Granted) {
        qApp->requestPermission(bluetooth, this, [this, addr, timeoutMs](const QPermission &permission) {
            if (permission.status() == Qt::PermissionStatus::Granted) {
                startConnect(addr, timeoutMs);
            } else {
                emit bleError(tr("Bluetooth permission is required. "
                                 "Allow Bluetooth in the application settings."));
            }
        });
        return;
    }
#endif
    init();

    disconnectBle();

    mUartServiceFound = false;
    mConnectDone = false;
    mConnectNoTimeout = timeoutMs <= 0;

#if defined(Q_OS_MACOS) || defined(Q_OS_IOS)
    // Create BT Controller from unique device UUID stored as addr. Creating
    // a controller using a devices address is not supported on macOS or iOS.
    QBluetoothDeviceInfo deviceInfo = QBluetoothDeviceInfo();
    deviceInfo.setDeviceUuid(QBluetoothUuid(addr));
#else
    QBluetoothDeviceInfo deviceInfo = QBluetoothDeviceInfo(QBluetoothAddress(addr), "VescBLE", 0);
#endif

    mControl = QLowEnergyController::createCentral(deviceInfo);
    mControl->setRemoteAddressType(QLowEnergyController::RandomAddress);

    connect(mControl, SIGNAL(serviceDiscovered(QBluetoothUuid)),
            this, SLOT(serviceDiscovered(QBluetoothUuid)));
    connect(mControl, SIGNAL(discoveryFinished()),
            this, SLOT(serviceScanDone()));
    connect(mControl, SIGNAL(errorOccurred(QLowEnergyController::Error)),
            this, SLOT(controllerError(QLowEnergyController::Error)));
    connect(mControl, SIGNAL(connected()),
            this, SLOT(deviceConnected()));
    connect(mControl, SIGNAL(disconnected()),
            this, SLOT(deviceDisconnected()));
    connect(mControl, SIGNAL(stateChanged(QLowEnergyController::ControllerState)),
            this, SLOT(controlStateChanged(QLowEnergyController::ControllerState)));
    connect(mControl, SIGNAL(connectionUpdated(QLowEnergyConnectionParameters)),
            this, SLOT(connectionUpdated(QLowEnergyConnectionParameters)));

    mControl->connectToDevice();

    // Without a timeout the connection stays pending until the device shows up
    if (timeoutMs > 0) {
        mConnectTimeoutTimer.start(timeoutMs);
    } else {
        mConnectTimeoutTimer.stop();
    }
}

void BleUart::disconnectBle()
{
    init();

    if (mService) {
        mService->deleteLater();
        mService = nullptr;
    }

    if (mControl) {
        mControl->deleteLater();
        mControl = nullptr;
    }
}

bool BleUart::isConnected()
{
    return mControl != nullptr && mConnectDone;
}

bool BleUart::isConnecting()
{
    return mControl && !mConnectDone;
}

// While held, a short connection interval is requested, which speeds up long
// series of request-response round trips, like reading configs and UIs, at the
// cost of more power use. Holds are counted, each has to be released.
void BleUart::holdHighConnectionPriority()
{
    mHighPriorityHolds++;
    updateConnectionPriority();
}

void BleUart::releaseHighConnectionPriority()
{
    if (mHighPriorityHolds > 0) {
        mHighPriorityHolds--;
    }
    updateConnectionPriority();
}

// Keeps high priority on all the time, regardless of holds.
void BleUart::setAlwaysHighConnectionPriority(bool always)
{
    mHighPriorityAlways = always;
    updateConnectionPriority();
}

// Requests the connection priority needed now, when it changes. Balanced is
// only requested after high was, so that a connection that never needed high
// priority keeps the interval Android picked for it (the balanced request can
// give a longer one).
void BleUart::updateConnectionPriority()
{
#ifdef Q_OS_ANDROID
    if (!isConnected()) {
        return;
    }

    bool high = mHighPriorityAlways || mHighPriorityHolds > 0;
    if (high == mHighPriorityRequested) {
        return;
    }
    mHighPriorityRequested = high;

    // Android only takes a connection priority, Qt maps the minimum interval to
    // it: below 30 ms is HIGH (11.25 - 15 ms interval), 30 - 100 ms is BALANCED
    // (30 - 50 ms).
    QLowEnergyConnectionParameters param;
    if (high) {
        param.setIntervalRange(7.5, 15);
    } else {
        param.setIntervalRange(30, 50);
    }
    mControl->requestConnectionUpdate(param);
#endif
}

void BleUart::emitScanDone()
{
    mConnectTimeoutTimer.stop();
    emit scanDone(mDevs, mScanFinished);
}

int BleUart::getRssi(QString addr)
{
    return mRssi.value(addr);
}

void BleUart::writeData(QByteArray data)
{
    if (isConnected() && mService) {
        const QLowEnergyCharacteristic  rxChar = mService->characteristic(QBluetoothUuid(QUuid(mRxUuid)));
        if (rxChar.isValid()) {
            // Write up to MTU - 3 bytes at once. mtu() is 23 before the MTU exchange, and -1 or 0
            // where it is unknown. Older Bluedroid VESC Express firmware copies writes into a
            // 255 byte buffer without a check, and nrf52_vesc takes 244 bytes, so cap there.
            int mtu = mControl->mtu();
            int chunk = mtu > 23 ? qMin(mtu - 3, 244) : 20;
            while(data.size() > chunk) {
                mService->writeCharacteristic(rxChar, data.mid(0, chunk),
                                              QLowEnergyService::WriteWithoutResponse);
                data.remove(0, chunk);
            }

            mService->writeCharacteristic(rxChar, data, QLowEnergyService::WriteWithoutResponse);
        }
    }
}

void BleUart::addDevice(const QBluetoothDeviceInfo &dev)
{
    if ((dev.coreConfigurations() & QBluetoothDeviceInfo::LowEnergyCoreConfiguration)) {
#if defined(Q_OS_MACOS) || defined(Q_OS_IOS)
        // macOS and iOS do not expose the hardware address of BLTE devices, must use
        // the OS generated UUID.
        QString addr = dev.deviceUuid().toString();
#else
        QString addr = dev.address().toString();
#endif

        bool preferred = false;

        {
            QSettings set;
            int size = set.beginReadArray("blePreferred");
            for (int i = 0; i < size; ++i) {
                set.setArrayIndex(i);
                QString address = set.value("address").toString();
                bool pref = set.value("preferred").toBool();

                if (addr == address && pref) {
                    preferred = true;
                }
            }
            set.endArray();
        }

        if(preferred || dev.serviceUuids().contains(QBluetoothUuid(QUuid("6e400001-b5a3-f393-e0a9-e50e24dcca9e")))) {
            mDevs.insert(addr, dev.name());
        }

        mRssi.insert(addr, dev.rssi());
        mConnectTimeoutTimer.stop();
        emit scanDone(mDevs, false);
    }
}

void BleUart::scanFinished()
{
    mScanFinished = true;
    mConnectTimeoutTimer.stop();
    emit scanDone(mDevs, true);
}

void BleUart::deviceScanError(QBluetoothDeviceDiscoveryAgent::Error e)
{
    qWarning() << "BLE Scan error: " << e;
    mDevs.clear();
    mScanFinished = true;
    emit scanDone(mDevs, true);
    QString errorStr = tr("BLE Scan error: ") + Utility::QEnumToQString(e);

#ifdef Q_OS_ANDROID
    errorStr += ". If you are on Android 10, make sure that both bluetooth and the "
                "location service are activated.";
#endif

    mConnectTimeoutTimer.stop();
    emit bleError(errorStr);
}

void BleUart::serviceDiscovered(const QBluetoothUuid &gatt)
{
    if (gatt==QBluetoothUuid(QUuid(mServiceUuid))){
        mUartServiceFound = true;
    }
}

void BleUart::serviceScanDone()
{
    if (mService) {
        mService->deleteLater();
        mService = nullptr;
    }

    if (!mControl) {
        qWarning() << "mControl invalid";
        return;
    }

    if (mUartServiceFound) {
        mService = mControl->createServiceObject(QBluetoothUuid(QUuid(mServiceUuid)), this);

        connect(mService, SIGNAL(stateChanged(QLowEnergyService::ServiceState)),
                this, SLOT(serviceStateChanged(QLowEnergyService::ServiceState)));
        connect(mService, SIGNAL(errorOccurred(QLowEnergyService::ServiceError)),
                this, SLOT(serviceError(QLowEnergyService::ServiceError)));
        connect(mService, SIGNAL(characteristicChanged(QLowEnergyCharacteristic,QByteArray)),
                this, SLOT(updateData(QLowEnergyCharacteristic,QByteArray)));
        connect(mService, SIGNAL(descriptorWritten(QLowEnergyDescriptor,QByteArray)),
                this, SLOT(confirmedDescriptorWrite(QLowEnergyDescriptor,QByteArray)));

        mService->discoverDetails();
    } else {
        qWarning() << "BLE UART service not found";
        disconnectBle();
    }
}

void BleUart::controllerError(QLowEnergyController::Error e)
{
    qWarning() << "BLE error:" << e;

    // Connections without timeout are retried by the caller
    bool retried = mConnectNoTimeout && !mConnectDone;

    QString str = "";
    if (mControl) {
        str = "\n" + mControl->errorString();
    }

    // On android we get ConnectionError when the device goes out of range
    // and we don't want to display an error if we are going to try
    // reconnecting.
#ifdef Q_OS_ANDROID
    if (mConnectDone && e == QLowEnergyController::ConnectionError) {
        retried = true;
    }
#endif

    disconnectBle();
    mConnectTimeoutTimer.stop();

    if (!retried) {
        emit bleError(tr("BLE error: ") + Utility::QEnumToQString(e) + str);
    }
}

void BleUart::deviceConnected()
{
    if (!mControl) {
        qWarning() << "mControl invalid";
        return;
    }

    mControl->discoverServices();
}

void BleUart::deviceDisconnected()
{
    disconnectBle();
}

void BleUart::serviceStateChanged(QLowEnergyService::ServiceState s)
{
    // A descriptor can only be written if the service is in the ServiceDiscovered state
    switch (s) {
    case QLowEnergyService::InvalidService: {
        //this gets triggered when a connected device is shutoff or goes out of BLE range
        qDebug() << "device disconnected unintentionally";
        emit unintentionalDisconnect();
        break;
    }
    case QLowEnergyService::RemoteServiceDiscovered: {
        if (!mService) {
            qWarning() << "mService invalid";
            return;
        }

        //looking for the TX characteristic
        const QLowEnergyCharacteristic txChar = mService->characteristic(
                    QBluetoothUuid(QUuid(mTxUuid)));

        if (!txChar.isValid()){
            qDebug() << "BLE Tx characteristic not found";
            break;
        }

        //looking for the RX characteristic
        const QLowEnergyCharacteristic  rxChar = mService->characteristic(QBluetoothUuid(QUuid(mRxUuid)));

        if (!rxChar.isValid()) {
            qDebug() << "BLE Rx characteristic not found";
            break;
        }

        // Bluetooth LE spec Where a characteristic can be notified, a Client Characteristic Configuration descriptor
        // shall be included in that characteristic as required by the Bluetooth Core Specification
        // Tx notify is enabled
        mNotificationDescTx = txChar.clientCharacteristicConfiguration();

        if (mNotificationDescTx.isValid()) {
            // enable notification
            mService->writeDescriptor(mNotificationDescTx, QByteArray::fromHex("0100"));
        }

        break;
    }

    default:
        break;
    }
}

void BleUart::serviceError(QLowEnergyService::ServiceError e){
    qDebug() << "serviceError:" << e;
}

void BleUart::updateData(const QLowEnergyCharacteristic &c, const QByteArray &value)
{
    if (c.uuid() == QBluetoothUuid(QUuid(mTxUuid))) {
        emit dataRx(value);
    }
}

void BleUart::confirmedDescriptorWrite(const QLowEnergyDescriptor &d, const QByteArray &value)
{
    if (d.isValid() && d == mNotificationDescTx && value == QByteArray("0000")) {
        //disabled notifications -> assume disconnect intent
        disconnectBle();
    } else {
        mConnectDone = true;
        mConnectTimeoutTimer.stop();

        // A new connection starts with the interval Android picks
        mHighPriorityRequested = false;
        updateConnectionPriority();

        emit connected();
    }
}

void BleUart::controlStateChanged(QLowEnergyController::ControllerState state)
{
    (void)state;

//    qDebug() << state;

//    if (state == QLowEnergyController::ConnectedState) {
//        QLowEnergyConnectionParameters param;
//        param.setIntervalRange(7.5, 7.5);
//        param.setSupervisionTimeout(10000);
//        param.setLatency(0);
//        mControl->requestConnectionUpdate(param);
//    }
}

void BleUart::connectionUpdated(const QLowEnergyConnectionParameters &newParameters)
{
    (void)newParameters;
}

void BleUart::init()
{
    if (mInitDone) {
        return;
    }

    Utility::requestBleScanPermission();
    Utility::requestBleConnectPermission();

    mDeviceDiscoveryAgent = new QBluetoothDeviceDiscoveryAgent(this);

    connect(mDeviceDiscoveryAgent, SIGNAL(deviceDiscovered(const QBluetoothDeviceInfo&)),
            this, SLOT(addDevice(const QBluetoothDeviceInfo&)));
#if defined(Q_OS_WIN)
    // Windows reports a device before its scan response, where VESC devices have the UART service, and only
    // the updates after that have the service
    connect(mDeviceDiscoveryAgent, &QBluetoothDeviceDiscoveryAgent::deviceUpdated,
            this, [this](const QBluetoothDeviceInfo &dev) {
        if (!mDevs.contains(dev.address().toString()) &&
                dev.serviceUuids().contains(QBluetoothUuid(QUuid(mServiceUuid)))) {
            addDevice(dev);
        }
    });
#endif
    connect(mDeviceDiscoveryAgent, SIGNAL(errorOccurred(QBluetoothDeviceDiscoveryAgent::Error)),
            this, SLOT(deviceScanError(QBluetoothDeviceDiscoveryAgent::Error)));
    connect(mDeviceDiscoveryAgent, SIGNAL(finished()), this, SLOT(scanFinished()));

    mInitDone = true;

    mConnectTimeoutTimer.setSingleShot(true);
    connect(&mConnectTimeoutTimer, &QTimer::timeout, [this]() {
        disconnectBle();
        qDebug() << "BLE connect timeout";
        emit bleError(tr("BLE connect timed out."));
    });
}
