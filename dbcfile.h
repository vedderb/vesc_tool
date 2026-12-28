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

#ifndef DBCFILE_H
#define DBCFILE_H

#include <QByteArray>
#include <QList>
#include <QPair>
#include <QString>
#include <QStringList>
#include <QVector>

struct DbcSignal
{
    QString name;
    QString mux; // As in the file: empty, M for the multiplexor or m<value>
    int startBit = 0;
    int length = 8;
    bool bigEndian = false;
    bool isSigned = false;
    int valType = -1; // From SIG_VALTYPE_: 1 is float32 and 2 is float64. -1 when the file does not have it.
    double factor = 1.0;
    double offset = 0.0;
    double min = 0.0;
    double max = 0.0;
    QString unit;
    QString receivers;
    QString comment;
    QVector<QPair<qint64, QString>> values;

    bool isFloat() const;
    void setFloat(bool on);
    void setBigEndian(bool on);
    int bitPos(int ind) const;
    bool raw(const QByteArray &data, qint64 &value) const;
    void setRaw(QByteArray &data, qint64 value) const;
    double rawToNumber(qint64 raw) const;
    qint64 numberToRaw(double number) const;
};

struct DbcMessage
{
    quint32 id = 0;
    bool isExtended = false;
    QString name;
    int dlc = 8;
    QString sender;
    int cycleTime = 0;
    QString comment;
    QVector<DbcSignal> sigs;
    QStringList other; // The lines of its signals that could not be read, as they are in the file

    quint32 rawId() const;
    bool value(int ind, const QByteArray &data, qint64 &raw, double &val) const;
    QString valueText(int ind, const QByteArray &data) const;
};

class DbcFile
{
public:
    bool load(const QString &fileName);
    bool save(const QString &fileName) const;
    void parse(const QString &text);
    QString toString() const;
    QString toLisp(const QList<int> &inds) const;
    QString toHtml(const QList<int> &inds, const QString &title) const;
    void updateOther(const DbcMessage &msg, const QString &sig, const QString &to);

    QVector<DbcMessage> messages;
    int badLines = 0;

private:
    // The statements that are not shown, as they are in the file, each with its place in the order of a DBC file
    QVector<QPair<int, QString>> mOther;
    bool mLatin1 = false;
    bool mCrlf = false;

};

#endif // DBCFILE_H
