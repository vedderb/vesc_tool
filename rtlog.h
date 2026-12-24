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

#ifndef RTLOG_H
#define RTLOG_H

#include "datatypes.h"
#include "vesclog/vesclog.h"
#include <QElapsedTimer>
#include <QFile>

// A recording owns the encoder storage. The caller owns and closes the file.
class RtLog
{
public:
    explicit RtLog(QFile &file) : mFile(file) {}
    bool begin(bool binary, double rateHz);
    bool append(const LOG_DATA &sample);
    bool finish();

    static QVector<int> mapFields(QVector<LOG_HEADER> &columns, QMap<int, QVector<int>> &groups);
    static LOG_DATA sample(const QVector<double> &values, const QVector<int> &fields);

private:
    Q_DISABLE_COPY_MOVE(RtLog)
    QFile &mFile;
    QElapsedTimer mElapsed;
    qint64 mLastSync = 0;
    QVector<quint64> mStorage;
    QByteArray mBlock;
    vesclog_encoder_t *mEncoder = nullptr;
    bool mCsv = false;
};

#endif // RTLOG_H
