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

#ifndef PAGECONNECTION_H
#define PAGECONNECTION_H

#include <QWidget>
#include <QTimer>
#include "vescinterface.h"
#include "udpserversimple.h"
#include <functional>

namespace Ui {
class PageConnection;
}

class PageConnection : public QWidget
{
    Q_OBJECT

public:
    explicit PageConnection(QWidget *parent = nullptr);
    ~PageConnection();

    VescInterface *vesc() const;
    void setVesc(VescInterface *vesc);
    void setLeaveCheck(std::function<bool(bool switchDevice)> check) { mLeaveCheck = check; }

protected:
    void changeEvent(QEvent *event) override;

private slots:
    void fitTab();
    void timerSlot();
    void bleScanDone(QVariantMap devs, bool done);
    void pingCanRx(QVector<int> devs, bool isTimeout);
    void CANbusNewNode(int node);
    void CANbusInterfaceListUpdated();
    void pairingListUpdated();

    void on_serialRefreshButton_clicked();
    void on_serialDisconnectButton_clicked();
    void on_serialConnectButton_clicked();
    void on_CANbusScanButton_clicked();
    void on_CANbusDisconnectButton_clicked();
    void on_CANbusConnectButton_clicked();
    void on_tcpDisconnectButton_clicked();
    void on_udpDisconnectButton_clicked();
    void on_tcpConnectButton_clicked();
    void on_udpConnectButton_clicked();
    void on_helpButton_clicked();
    void on_canFwdButton_clicked();
    void on_autoConnectButton_clicked();
    void on_bleScanButton_clicked();
    void on_bleDisconnectButton_clicked();
    void on_bleConnectButton_clicked();
    void on_bleSetNameButton_clicked();
    void on_canFwdBox_activated(int);
    void on_canRefreshButton_clicked();
    void on_canDefaultButton_clicked();
    void on_pairConnectedButton_clicked();
    void on_addConnectedButton_clicked();
    void on_deletePairedButton_clicked();
    void on_clearPairedButton_clicked();
    void on_addUuidButton_clicked();
    void on_unpairButton_clicked();
    void on_tcpServerEnableBox_toggled(bool isEnabled);
    void on_udpServerEnableBox_toggled(bool isEnabled);
    void on_tcpDetectConnectButton_clicked();
    void on_tcpDetectDisconnectButton_clicked();
    void on_tcpHubConnectButton_clicked();
    void on_tcpHubDisconnectButton_clicked();
    void on_hubDefaultButton_clicked();
    void on_virtualConnectButton_clicked();
    void on_virtualDisconnectButton_clicked();

private:
    bool canLeave(bool switchDevice = false);

    Ui::PageConnection *ui;
    VescInterface *mVesc;
    QTimer *mTimer;
    UdpServerSimple *mUdpListen;
    std::function<bool(bool switchDevice)> mLeaveCheck;

};

#endif // PAGECONNECTION_H
