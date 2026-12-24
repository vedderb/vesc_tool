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

#include "rtlog.h"

#include <QTextStream>
#include <cmath>
#include <cstring>
#include <limits>
#include <type_traits>

namespace {
constexpr int columnCount = 55;

struct Field {
    const char *key;
    const char *name;
    const char *unit;
    int precision;
    bool startsGroup = false;
};

// Keep the CSV and VESCLOG order in one place. Motor and setup precisions are the
// scales in COMM_GET_VALUES and COMM_GET_VALUES_SETUP. IMU samples arrive as
// floats, which resolve about 1e-7 near 1. Position data retains the eight
// decimal places used by the CSV log.
template <class Sample, class Visitor>
void visitFields(Sample &d, Visitor visit)
{
    // An unavailable group retains its -1 timestamp in VESCLOG. The following
    // measurements are absent until we receive a sample from that source.
    bool available = true;
    auto field = [&](Field f, auto &value) {
        visit(f, value, available);
    };
    auto group = [&](Field f, auto &time) {
        f.startsGroup = true;
        visit(f, time, true);
        available = time >= 0;
    };
    auto &v = d.values;
    field({"ms_today", "Time", "ms", 0}, d.valTime);
    field({"input_voltage", "Input Voltage", "V", 1}, v.v_in);
    field({"temp_mos_max", "Temp MOSFET", "°C", 1}, v.temp_mos);
    field({"temp_mos_1", "Temp MOSFET 1", "°C", 1}, v.temp_mos_1);
    field({"temp_mos_2", "Temp MOSFET 2", "°C", 1}, v.temp_mos_2);
    field({"temp_mos_3", "Temp MOSFET 3", "°C", 1}, v.temp_mos_3);
    field({"temp_motor", "Temp Motor", "°C", 1}, v.temp_motor);
    field({"current_motor", "Current Motor", "A", 2}, v.current_motor);
    field({"current_in", "Current Battery", "A", 2}, v.current_in);
    field({"d_axis_current", "id", "A", 2}, v.id);
    field({"q_axis_current", "iq", "A", 2}, v.iq);
    field({"erpm", "ERPM", "", 0}, v.rpm);
    field({"duty_cycle", "Duty", "%", 3}, v.duty_now);
    field({"amp_hours_used", "Ah Used", "Ah", 4}, v.amp_hours);
    field({"amp_hours_charged", "Ah Charged", "Ah", 4}, v.amp_hours_charged);
    field({"watt_hours_used", "Wh Used", "Wh", 4}, v.watt_hours);
    field({"watt_hours_charged", "Wh Charged", "Wh", 4}, v.watt_hours_charged);
    field({"tachometer", "Tachometer", "", 0}, v.tachometer);
    field({"tachometer_abs", "Tachometer ABS", "", 0}, v.tachometer_abs);
    field({"encoder_position", "Motor Pos", "°", 6}, v.position);
    field({"fault_code", "Fault Code", "", 0}, v.fault_code);
    field({"vesc_id", "VESC ID", "", 0}, v.vesc_id);
    field({"d_axis_voltage", "vd", "V", 3}, v.vd);
    field({"q_axis_voltage", "vq", "V", 3}, v.vq);

    auto &s = d.setupValues;
    group({"ms_today_setup", "Time Setup", "ms", 0}, d.setupValTime);
    field({"amp_hours_setup", "Ah Used Setup", "Ah", 4}, s.amp_hours);
    field({"amp_hours_charged_setup", "Ah Charged Setup", "Ah", 4}, s.amp_hours_charged);
    field({"watt_hours_setup", "Wh Used Setup", "Wh", 4}, s.watt_hours);
    field({"watt_hours_charged_setup", "Wh Charged Setup", "Wh", 4}, s.watt_hours_charged);
    field({"battery_level", "Battery Level", "%", 3}, s.battery_level);
    field({"battery_wh_tot", "Battery Wh", "Wh", 3}, s.battery_wh);
    field({"current_in_setup", "Current Battery Setup", "A", 2}, s.current_in);
    field({"current_motor_setup", "Current Motors Setup", "A", 2}, s.current_motor);
    field({"speed_meters_per_sec", "Speed VESC", "m/s", 3}, s.speed);
    field({"tacho_meters", "Trip VESC", "m", 3}, s.tachometer);
    field({"tacho_abs_meters", "Trip VESC ABS", "m", 3}, s.tachometer_abs);
    field({"num_vescs", "VESC num", "", 0}, s.num_vescs);

    auto &imu = d.imuValues;
    group({"ms_today_imu", "Time IMU", "ms", 0}, d.imuValTime);
    field({"roll", "Roll", "rad", 7}, imu.roll);
    field({"pitch", "Pitch", "rad", 7}, imu.pitch);
    field({"yaw", "Yaw", "rad", 7}, imu.yaw);
    field({"accX", "Accel X", "G", 7}, imu.accX);
    field({"accY", "Accel Y", "G", 7}, imu.accY);
    field({"accZ", "Accel Z", "G", 7}, imu.accZ);
    field({"gyroX", "Gyro X", "°/s", 7}, imu.gyroX);
    field({"gyroY", "Gyro Y", "°/s", 7}, imu.gyroY);
    field({"gyroZ", "Gyro Z", "°/s", 7}, imu.gyroZ);

    group({"gnss_posTime", "Time GNSS", "ms", 0}, d.posTime);
    field({"gnss_lat", "Latitude", "°", 8}, d.lat);
    field({"gnss_lon", "Longitude", "°", 8}, d.lon);
    field({"gnss_alt", "Altitude", "m", 8}, d.alt);
    field({"gnss_gVel", "Speed GNSS", "m/s", 8}, d.gVel);
    field({"gnss_vVel", "V. Speed GNSS", "m/s", 8}, d.vVel);
    field({"gnss_hAcc", "H. Accuracy GNSS", "m", 8}, d.hAcc);
    field({"gnss_vAcc", "V. Accuracy GNSS", "m", 8}, d.vAcc);
}

bool writeBytes(void *ctx, const uint8_t *data, size_t len)
{
    auto file = static_cast<QFile *>(ctx);
    return file->write(reinterpret_cast<const char *>(data), len) == qint64(len);
}
}

bool RtLog::begin(bool binary, double rateHz)
{
    LOG_DATA sample;
    if (!binary) {
        mCsv = true;
        QTextStream out(&mFile);
        visitFields(sample, [&](Field f, auto &, bool) { out << f.key << ';'; });
        out << '\n';
        out.flush();
        return out.status() == QTextStream::Ok && mFile.flush();
    }

    vesclog_column_t columns[columnCount] = {};
    int c = 0;
    visitFields(sample, [&](Field f, auto &, bool) {
        auto &col = columns[c++];
        col.key = col.name = f.key;
        col.unit = "";
        col.precision = f.precision;
        col.is_timestamp = !std::strcmp(f.unit, "ms");
    });
    vesclog_assign_roles(columns, columnCount);
    const auto now = QDateTime::currentDateTimeUtc();
    vesclog_header_t h = {};
    h.ncols = columnCount;
    h.pat_max = 16;
    h.flags = VESCLOG_FLAG_RT_CSV;
    h.rate_mhz = qRound(qBound(0.0, rateHz, 10000.0) * 1000);
    h.start_unix_s = now.toSecsSinceEpoch();
    h.start_ms_today = now.time().msecsSinceStartOfDay();
    QByteArray header(vesclog_header(nullptr, &h, columns), Qt::Uninitialized);
    vesclog_header(reinterpret_cast<uint8_t *>(header.data()), &h, columns);
    const auto size = vesclog_encoder_size(h.ncols, h.pat_max);
    mStorage.resize((size + sizeof(quint64) - 1) / sizeof(quint64));
    mBlock.resize(8192);
    mEncoder = vesclog_begin(mStorage.data(), size, reinterpret_cast<uint8_t *>(mBlock.data()),
                         mBlock.size(), &h, columns, writeBytes, &mFile);
    mElapsed.start();
    return mEncoder && mFile.write(header) == header.size() && mFile.flush();
}

bool RtLog::append(const LOG_DATA &sample)
{
    if (mCsv) {
        QTextStream out(&mFile);
        visitFields(sample, [&](Field f, auto value, bool) {
            if (f.precision == 8) {
                out << Qt::fixed << qSetRealNumberPrecision(8);
            }
            out << value << ';';
        });
        out << '\n';
        out.flush();
        return out.status() == QTextStream::Ok && mFile.error() == QFileDevice::NoError;
    }

    int64_t values[columnCount] = {};
    uint8_t present[VESCLOG_BITMAP_BYTES(columnCount)] = {};
    int i = 0;
    visitFields(sample, [&](Field f, auto value, bool available) {
        int c = i++;
        if (available && vesclog_scale(value, f.precision, &values[c])) {
            present[c / 8] |= 1 << (c % 8);
        }
    });
    const qint64 now = mElapsed.elapsed();
    if (!vesclog_row(mEncoder, values, present, now)) {
        return false;
    }
    // Write out the open block regularly so that a crash loses at most a few seconds.
    if (now - mLastSync >= 2000) {
        mLastSync = now;
        return vesclog_sync(mEncoder) && mFile.flush();
    }
    return true;
}

bool RtLog::finish()
{
    return (mCsv || vesclog_end(mEncoder)) && mFile.flush();
}

// Older recordings omit setup, IMU or GNSS. Map the keys once when opening
// the file so the writer and reader can use the same field definitions.
QVector<int> RtLog::mapFields(QVector<LOG_HEADER> &columns, QMap<int, QVector<int>> &groups)
{
    QHash<QString, int> index;
    for (int i = 0;i < columns.size();i++) {
        index.insert(columns.at(i).key.toLower(), i);
    }

    LOG_DATA sample;
    QVector<int> fields;
    int groupTime = -1;
    visitFields(sample, [&](Field f, auto &, bool) {
        int i = index.value(QString::fromLatin1(f.key).toLower(), -1);
        fields.append(i);
        if (f.startsGroup) {
            groupTime = i;
        } else if (groupTime >= 0 && i >= 0) {
            groups[groupTime].append(i);
        }
        if (i >= 0) {
            auto &col = columns[i];
            col.name = QString::fromUtf8(f.name);
            col.unit = QString::fromUtf8(f.unit);
            col.isTimeStamp = col.unit == "ms";
        }
    });

    // All real-time versions have the original 22 motor fields.
    return fields.first(22).contains(-1) ? QVector<int>() : fields;
}

LOG_DATA RtLog::sample(const QVector<double> &values, const QVector<int> &fields)
{
    LOG_DATA sample;
    sample.valTime = 0;
    int i = 0;
    visitFields(sample, [&](Field, auto &dest, bool) {
        int col = fields.at(i++);
        if (col < 0) {
            return;
        }
        double value = values.at(col);
        if (!std::isfinite(value)) {
            return;
        }
        using T = std::decay_t<decltype(dest)>;
        if constexpr (std::is_enum_v<T>) {
            if (value >= 0 && value <= UINT8_MAX) {
                dest = T(int(value));
            }
        } else if constexpr (std::is_integral_v<T>) {
            if (value >= std::numeric_limits<T>::min() && value <= std::numeric_limits<T>::max()) {
                dest = T(value);
            }
        } else {
            dest = value;
        }
    });
    return sample;
}
