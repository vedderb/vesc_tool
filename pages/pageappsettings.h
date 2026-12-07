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

#ifndef PAGEAPPSETTINGS_H
#define PAGEAPPSETTINGS_H

#include <QWidget>
#include "vescinterface.h"

namespace Ui {
class PageAppSettings;
}

class PageAppSettings : public QWidget
{
    Q_OBJECT

public:
    explicit PageAppSettings(QWidget *parent = nullptr);
    ~PageAppSettings();

    VescInterface *vesc() const;
    void setVesc(VescInterface *vesc);

signals:
    void startAppWizard();

protected:
    void changeEvent(QEvent *event) override;

private slots:
    void on_appWizardButton_clicked();

private:
    Ui::PageAppSettings *ui;
    VescInterface *mVesc;

};

#endif // PAGEAPPSETTINGS_H
