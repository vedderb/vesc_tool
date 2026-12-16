/*
    Copyright 2016 - 2020 Benjamin Vedder	benjamin@vedder.se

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

#ifndef PAGEFOC_H
#define PAGEFOC_H

#include <QWidget>
#include "vescinterface.h"

namespace Ui {
class PageFoc;
}

class PageFoc : public QWidget
{
    Q_OBJECT

public:
    explicit PageFoc(QWidget *parent = nullptr);
    ~PageFoc();

    VescInterface *vesc() const;
    void setVesc(VescInterface *vesc);
    void reloadParams();
    bool checkHfiWrite();

private slots:
    void on_openloopOldButton_clicked();
    void on_openloopGenericButton_clicked();
    void on_openloopFastStartButton_clicked();
    void on_openloopPropellerButton_clicked();
    void on_openloopHeavyInertialButton_clicked();
    void on_offsetMeasureButton_clicked();

private:
    void reloadHfiParams();
    Ui::PageFoc *ui;
    VescInterface *mVesc;

};

#endif // PAGEFOC_H
