/*
    Copyright 2026 Jeffrey M. Friesen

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

#ifndef VESCLOGFILE_H
#define VESCLOGFILE_H

#include "datatypes.h"
#include "vesclog/vesclog_reader.h"

#include <QIODevice>
#include <functional>

namespace VescLogFile {

bool hasBinarySuffix(QStringView name);
QByteArray fileInfo(const QString &path);
void parseInfo(FILE_LIST_ENTRY &entry, QByteArrayView info);

class Reader
{
public:
    explicit Reader(const QByteArray &data, const QString &name = {});

    QVector<LOG_HEADER> columns;
    bool binary = false;
    QString error;
    QString warning;

    bool isRealtime() const { return !mRtFields.isEmpty(); }
    QVector<QVector<double>> readRows();
    QVector<LOG_DATA> readSamples();
    QVariantMap readColumns();
    bool writeCsv(QIODevice &out, int firstRow = 0, int lastRow = -1);

private:
    enum Missing { HoldLast, LeaveEmpty };
    void read(Missing missing, const std::function<bool(const QVector<double> &)> &append);
    QByteArray mData;
    QVector<vesclog_column_t> mFields; // Untrimmed for CSV export. Strings point into mData.
    QVector<int> mRtFields;
    QMap<int, QVector<int>> mGroups;
    bool mBareKeys = false;
};

}

#endif // VESCLOGFILE_H
