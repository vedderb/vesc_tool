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

#ifndef CACHEMANAGER_H
#define CACHEMANAGER_H

#include <QLabel>
#include <QTreeWidget>
#include <QWidget>
#include "vescinterface.h"

// The page of the preferences with the files that VESC Tool downloaded or made, and how to remove them
class CacheManager : public QWidget
{
    Q_OBJECT

public:
    explicit CacheManager(VescInterface *vesc, QWidget *parent = nullptr);

protected:
    void showEvent(QShowEvent *event) override;

private:
    void refresh();
    void updateTotal();
    void remove(const QList<QTreeWidgetItem*> &items);

    VescInterface *mVesc;
    QTreeWidget *mTree;
    QLabel *mTotal;
};

#endif // CACHEMANAGER_H
