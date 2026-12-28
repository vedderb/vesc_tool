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

#include "zstdif.h"
#include "zstd.h"

#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QPointer>
#include <QSaveFile>
#include <QThreadPool>
#include <memory>

bool ZstdIf::unpack(const QString &from, const QString &to)
{
    QDir().mkpath(QFileInfo(to).absolutePath());
    QFile in(from);
    QSaveFile out(to);
    if (!in.open(QIODevice::ReadOnly) || !out.open(QIODevice::WriteOnly)) {
        qWarning() << "Could not open" << from << "or" << to;
        return false;
    }

    const std::unique_ptr<ZSTD_DStream, decltype(&ZSTD_freeDStream)> stream(ZSTD_createDStream(), &ZSTD_freeDStream);
    QByteArray unpacked(qsizetype(ZSTD_DStreamOutSize()), Qt::Uninitialized);
    size_t left = 1; // 0 at the end of what was compressed
    bool ok = stream != nullptr;
    while (ok && !in.atEnd()) {
        const QByteArray data = in.read(qint64(ZSTD_DStreamInSize()));
        ZSTD_inBuffer input = {data.constData(), size_t(data.size()), 0};
        ok = !data.isEmpty();
        // Also when everything is read and there is more to write
        bool isFull = false;
        while (ok && (input.pos < input.size || isFull)) {
            ZSTD_outBuffer output = {unpacked.data(), size_t(unpacked.size()), 0};
            left = ZSTD_decompressStream(stream.get(), &output, &input);
            ok = !ZSTD_isError(left) && out.write(unpacked.constData(), qint64(output.pos)) == qint64(output.pos);
            isFull = output.pos == output.size && left != 0;
        }
    }

    ok = ok && left == 0 && out.commit();
    if (!ok) {
        qWarning() << "Could not unpack" << from << "to" << to;
    }
    return ok;
}

void ZstdIf::unpack(const QString &from, const QString &to, QObject *context, std::function<void(bool)> done)
{
    QThreadPool::globalInstance()->start([from, to, context = QPointer<QObject>(context), done = std::move(done)]() {
        const bool ok = unpack(from, to);
        // Through the application, as context can be deleted meanwhile
        QMetaObject::invokeMethod(qApp, [ok, context, done]() {
            if (context) {
                done(ok);
            }
        });
    });
}
