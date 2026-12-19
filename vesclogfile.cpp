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

#include "vesclogfile.h"

#include "rtlog.h"

#include <QBuffer>
#include <QFile>
#include <QStringTokenizer>
#include <QtMath>
#include <QtEndian>
#include <cmath>

namespace {
const uint8_t *bytes(QByteArrayView data)
{
    return reinterpret_cast<const uint8_t *>(data.data());
}

// Keep the original line for range exports. Cell views expire at the next read.
struct CsvReader {
    QBuffer file;
    QByteArray line;
    QStringList header;
    QVector<QLatin1StringView> cells;
    char separator;

    explicit CsvReader(QByteArray &data) : file(&data) {
        file.open(QIODevice::ReadOnly);
        readHeader();
    }

    bool readLine() {
        line = file.readLine();
        if (line.isEmpty()) return false;
        if (line.endsWith('\n')) line.chop(1);
        if (line.endsWith('\r')) line.chop(1);
        return true;
    }

    void readHeader() {
        readLine();
        separator = line.contains(';') ? ';' : line.contains(',') ? ',' : '\t';
        header = QString::fromUtf8(line).split(separator);
        if (header.last().trimmed().isEmpty()) {
            header.removeLast();
        }
    }

    bool next() {
        while (readLine()) {
            cells.clear();
            for (auto cell : QLatin1StringView(line).tokenize(QLatin1Char(separator))) {
                cells.append(cell);
                if (cells.size() > header.size() + 1) {
                    break;
                }
            }
            // Allow the real-time logger's trailing delimiter, skip torn rows.
            if (cells.size() == header.size() ||
                    (cells.size() == header.size() + 1 && cells.last().isEmpty())) {
                return true;
            }
        }
        return false;
    }
};

template<typename Visitor>
bool readBinary(const QByteArray &data, QString &warning, Visitor visit)
{
    vesclog_stats_t stats;
    auto callback = [](void *ctx, const vesclog_row_t *row) {
        return (*static_cast<Visitor *>(ctx))(*row);
    };
    if (!vesclog_decode(bytes(data), data.size(), callback, &visit, &stats)) {
        return false;
    }

    if (stats.skipped_bytes || stats.skipped_rows || !stats.clean) {
        warning = QObject::tr("Recovered %1 rows. Skipped %2 bytes and %3 rows.")
                .arg(stats.rows).arg(stats.skipped_bytes).arg(stats.skipped_rows);
        if (!stats.clean) {
            warning += QObject::tr(" The log ended unexpectedly. Missing final rows cannot be counted.");
        }
    }
    return true;
}
}

bool VescLogFile::hasBinarySuffix(QStringView name)
{
    return name.endsWith(u".vesclog", Qt::CaseInsensitive);
}

QByteArray VescLogFile::fileInfo(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }

    QByteArray head = file.read(8);
    if (head.size() != 8 || !head.startsWith("VLOG")) {
        return {};
    }
    int len = qFromLittleEndian<quint16>(head.constData() + 6);
    if (len < 26) {
        return {};
    }
    head += file.read(len - 8);
    vesclog_header_t header;
    if (!vesclog_parse_header(bytes(head), head.size(), &header, nullptr)) {
        return {};
    }

    // A clean END fits in a small read. After power loss look farther back for a KEY.
    vesclog_scan_t scan = {};
    for (int window : {4096, 128 * 1024, 1024 * 1024}) {
        qint64 pos = qMax<qint64>(len, file.size() - window);
        if (!file.seek(pos)) {
            break;
        }
        QByteArray tail = file.read(window);
        if (vesclog_scan(bytes(tail), tail.size(), &scan) || pos == len) {
            break;
        }
    }

    QByteArray info(VESCLOG_INFO_SIZE, Qt::Uninitialized);
    vesclog_info(reinterpret_cast<uint8_t *>(info.data()), header.start_unix_s, &scan);
    return info;
}

void VescLogFile::parseInfo(FILE_LIST_ENTRY &entry, QByteArrayView info)
{
    if (info.size() < 6 || info[0] != 1) {
        return;
    }

    const auto *p = bytes(info);
    entry.cleanEnd = p[1] & 1;
    entry.startUnix = qFromLittleEndian<quint32>(p + 2);

    vesclog_summary_t s;
    if (!vesclog_summary_read(&s, p + 6, info.size() - 6)) {
        return;
    }
    entry.hasSummary = true;
    entry.durationMs = s.elapsed_ms;
    // Valid bit n marks float field n: 0 dist_m, 1 wh, ..., 6 gnss_dist_m.
    // Keep the same preference as CSV logs in Utility::logDistance.
    if ((s.valid & (1 << 6)) && std::isfinite(s.gnss_dist_m) && s.gnss_dist_m > 0.0f) {
        entry.distance = s.gnss_dist_m;
    } else if ((s.valid & 1) && std::isfinite(s.dist_m)) {
        entry.distance = qMax(0.0f, s.dist_m);
    }
    if ((s.valid & 2) && std::isfinite(s.wh)) {
        entry.wh = s.wh;
    }
}

VescLogFile::Reader::Reader(const QByteArray &data, const QString &name) :
    binary(data.startsWith("VLOG")), mData(data)
{
    if (binary || hasBinarySuffix(name)) {
        vesclog_header_t header;
        mFields.resize(VESCLOG_MAX_COLS);
        if (!vesclog_parse_header(bytes(data), data.size(), &header, mFields.data())) {
            error = QObject::tr("Invalid VESC log header");
            return;
        }
        mFields.resize(header.ncols);
        for (const auto &f : std::as_const(mFields)) {
            columns.emplaceBack(QString::fromUtf8(f.key).trimmed(), QString::fromUtf8(f.name).trimmed(),
                                QString::fromUtf8(f.unit).trimmed(), f.precision, f.is_relative, f.is_timestamp);
        }
        mBareKeys = header.flags & VESCLOG_FLAG_RT_CSV;
    } else {
        CsvReader csv(mData);
        for (const auto &field : csv.header) {
            auto parts = field.split(':');
            LOG_HEADER col;
            col.key = parts.first().trimmed();
            col.name = parts.value(1, col.key).trimmed();
            col.unit = parts.value(2).trimmed();
            if (parts.size() > 3) {
                col.precision = parts.at(3).toInt();
            }
            col.isRelativeToFirst = parts.value(4).toInt();
            col.isTimeStamp = parts.value(5).toInt();
            columns.append(col);
        }
        if (columns.isEmpty() || csv.line.contains('\0')) {
            error = QObject::tr("Missing log header");
            return;
        }
        mBareKeys = !csv.line.contains(':');
    }
    if (mBareKeys) {
        mRtFields = RtLog::mapFields(columns, mGroups);
    }
}

// Plots on desktop use held values, including those restored by a checkpoint.
// Mobile and real-time samples need to distinguish missing cells from updates.
void VescLogFile::Reader::read(Missing missing, const std::function<bool(const QVector<double> &)> &append)
{
    if (!error.isEmpty()) {
        return;
    }
    QVector<double> row(columns.size(), 0.0);
    auto finishRow = [&]() {
        // Real-time CSV logs write zeros for a group with a negative timestamp, where
        // .vesclog leaves the cells absent. Blank them so that both formats plot the same.
        if (missing == LeaveEmpty) {
            for (auto it = mGroups.cbegin();it != mGroups.cend();++it) {
                if (row.at(it.key()) < 0) {
                    for (int i : it.value()) {
                        row[i] = qQNaN();
                    }
                }
            }
        }
        return append(row);
    };

    if (!binary) {
        CsvReader csv(mData);
        while (csv.next()) {
            for (int i = 0;i < columns.size();i++) {
                auto cell = csv.cells.at(i);
                bool ok = false;
                double value = cell.isEmpty() ? 0.0 : cell.toDouble(&ok);
                if (ok && std::isfinite(value)) {
                    row[i] = value;
                } else if (missing == LeaveEmpty) {
                    row[i] = qQNaN();
                }
            }
            if (!finishRow()) {
                break;
            }
        }
        return;
    }

    QVector<double> divisor;
    for (const auto &col : std::as_const(columns)) {
        divisor.append(std::pow(10.0, col.precision));
    }
    readBinary(mData, warning, [&](const vesclog_row_t &r) {
        for (int i = 0;i < row.size();i++) {
            row[i] = missing == HoldLast || (r.present[i / 8] & (1 << (i % 8))) ?
                        double(r.values[i]) / divisor.at(i) : qQNaN();
        }
        return finishRow();
    });
}

QVector<QVector<double>> VescLogFile::Reader::readRows()
{
    QVector<QVector<double>> rows;
    read(HoldLast, [&](const QVector<double> &row) {
        rows.append(row);
        return true;
    });
    return rows;
}

QVector<LOG_DATA> VescLogFile::Reader::readSamples()
{
    QVector<LOG_DATA> samples;
    if (isRealtime()) {
        read(LeaveEmpty, [&](const QVector<double> &row) {
            samples.append(RtLog::sample(row, mRtFields));
            return true;
        });
    }
    return samples;
}

QVariantMap VescLogFile::Reader::readColumns()
{
    if (!error.isEmpty()) {
        return {{"error", error}};
    }

    // Leave room for the plot's per-row indices even in a single-column log.
    const qsizetype stride = qMax<qsizetype>(4, columns.size()) * sizeof(double);
    const int limit = 192 * 1024 * 1024 / stride;
    const QString tooLarge = QObject::tr("This log is too large to plot on mobile. Use desktop VESC Tool to open it or export CSV.");
    quint64 hint = 0;
    if (binary) {
        vesclog_scan_t tail = {};
        const auto end = QByteArrayView(mData).last(qMin<qsizetype>(4096, mData.size()));
        if (vesclog_scan(bytes(end), end.size(), &tail) && tail.clean && tail.has_summary) {
            hint = tail.summary.rows;
        }
    } else {
        hint = mData.count('\n') - mData.endsWith('\n');
    }
    if (hint > quint64(limit)) {
        return {{"error", tooLarge}};
    }

    struct Column {
        QVector<double> values;
        double min = qInf();
        double max = -qInf();
    };
    QVector<Column> data(columns.size());
    int count = 0;
    read(LeaveEmpty, [&](const QVector<double> &row) {
        if (count >= limit) {
            error = tooLarge;
            return false;
        }
        for (int i = 0;i < row.size();i++) {
            double v = row.at(i);
            if (qIsNaN(v)) {
                continue;
            }
            auto &col = data[i];
            if (col.values.isEmpty()) {
                col.values.reserve(hint);
            }
            col.values.resize(count, qQNaN());
            col.values.append(v);
            col.min = qMin(col.min, v);
            col.max = qMax(col.max, v);
        }
        count++;
        return true;
    });

    if (!error.isEmpty() || !count) {
        return {{"error", count ? error : QObject::tr("Log file has no data rows.")}};
    }
    QVariantList result;
    for (int i = 0;i < columns.size();i++) {
        const auto &h = columns.at(i);
        auto &col = data[i];
        QVariantMap def{{"key", h.key}, {"name", h.name}, {"unit", h.unit},
                        {"rawMin", col.min}, {"rawMax", col.max}};
        if (mBareKeys && h.unit == "%") {
            def["scale"] = 100;
        }
        if (!col.values.isEmpty()) {
            auto values = std::move(col.values);
            values.resize(count, qQNaN());
            def["values"] = QByteArray(reinterpret_cast<const char *>(values.constData()), count * sizeof(double));
        }
        result.append(def);
    }
    return {{"binary", binary}, {"rows", count}, {"columns", result}, {"warning", warning}};
}

// Export the original rows. The plot may hold previous values or use display
// units, and converting a scaled integer to double can lose decimal places.
bool VescLogFile::Reader::writeCsv(QIODevice &out, int firstRow, int lastRow)
{
    if (!error.isEmpty() || firstRow < 0 || (lastRow >= 0 && lastRow < firstRow)) {
        return false;
    }
    if (!binary) {
        CsvReader csv(mData);
        auto write = [&] { return out.write(csv.line) == csv.line.size() && out.putChar('\n'); };
        if (!write()) {
            return false;
        }
        for (int i = 0;(lastRow < 0 || i <= lastRow) && csv.next();i++) {
            if (i >= firstRow && !write()) {
                return false;
            }
        }
        return true;
    }

    QByteArray buffer;
    auto flush = [&]() {
        if (out.write(buffer) != buffer.size()) {
            return false;
        }
        buffer.resize(0);
        return true;
    };

    for (const auto &f : std::as_const(mFields)) {
        buffer.append(f.key);
        if (!mBareKeys) {
            buffer.append(':').append(f.name).append(':').append(f.unit).append(':')
                    .append(QByteArray::number(f.precision)).append(f.is_relative ? ":1:" : ":0:")
                    .append(f.is_timestamp ? '1' : '0');
        }
        buffer.append(';');
    }
    if (!mBareKeys) {
        buffer.chop(1);
    }
    buffer.append('\n');

    qint64 index = 0;
    bool done = false;
    bool ok = readBinary(mData, warning, [&](const vesclog_row_t &row) {
        if (index++ < firstRow) {
            return true;
        }
        auto offset = buffer.size();
        buffer.resize(offset + mFields.size() * VESCLOG_CELL_SIZE + 1);
        char *p = buffer.data() + offset;
        for (int i = 0;i < mFields.size();i++) {
            if (row.present[i / 8] & (1 << (i % 8))) {
                p += vesclog_cell(p, row.values[i], mFields.at(i).precision);
            }
            if (i + 1 < mFields.size() || mBareKeys) {
                *p++ = ';';
            }
        }
        *p++ = '\n';
        buffer.resize(p - buffer.data());
        if (index - 1 == lastRow) {
            done = true;
            return false;
        }
        return buffer.size() < 64 * 1024 || flush();
    });
    return (ok || done) && flush();
}
