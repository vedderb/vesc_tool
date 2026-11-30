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

#ifndef PAGEWELCOME_H
#define PAGEWELCOME_H

#include <QWidget>
#include "vescinterface.h"
#include "mobile/qmlui.h"
#include "utility.h"

namespace Ui {
class PageWelcome;
}

class PageWelcome : public QWidget
{
    Q_OBJECT

public:
    explicit PageWelcome(QWidget *parent = 0);
    ~PageWelcome();

    VescInterface *vesc() const;
    void setVesc(VescInterface *vesc);

public slots:
    void startSetupWizardFocSimple();
    void startSetupWizardFocQml();
    void startSetupWizardMotor();
    void startSetupWizardApp();
    void autoConnect();
    void triggerWindowAction(const QString &name);
    void showDirSetup();
    void showNrfPair();

signals:
    void wizardOpenChanged(bool open);

protected:
    bool eventFilter(QObject *object, QEvent *event) override;
    void changeEvent(QEvent *event) override;

private:
    Ui::PageWelcome *ui;
    VescInterface *mVesc;
    QmlUi mQmlUi;
    Utility *mUtil;

};

#endif // PAGEWELCOME_H
