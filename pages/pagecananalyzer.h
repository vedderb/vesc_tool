/*
    Copyright 2020 Benjamin Vedder	benjamin@vedder.se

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

#ifndef PAGECANANALYZER_H
#define PAGECANANALYZER_H

#include <QWidget>
#include <QElapsedTimer>
#include <QMap>
#include <QTimer>
#include "vescinterface.h"
#include "widgets/paramtable.h"

class QTreeWidgetItem;
class QCPGraph;

namespace Ui {
class PageCanAnalyzer;
}

class PageCanAnalyzer : public QWidget
{
    Q_OBJECT

public:
    explicit PageCanAnalyzer(QWidget *parent = nullptr);
    ~PageCanAnalyzer();

    VescInterface *vesc() const;
    void setVesc(VescInterface *vesc);
    void reloadParams();
    void openDbc(QString fileName);

private slots:
    void canFrameRx(QByteArray data, quint32 id, bool isExtended);
    void on_sendButton_clicked();
    void on_clearRxButton_clicked();
    void on_openLogButton_clicked();
    void on_saveLogButton_clicked();
    void on_changesButton_toggled(bool checked);
    void on_dbcButton_clicked();
    void on_frameTree_itemChanged(QTreeWidgetItem *item, int column);
    void updateFrames();
    void on_updateCanBaudButton_clicked();

protected:
    void changeEvent(QEvent *event) override;

private:
    // A frame that was received: the time in ms and its first eight bytes
    struct Sample {
        qint64 time;
        quint64 bits;
        int len;
    };

    // What is known about the frames with one ID
    struct Frame {
        QByteArray data;
        QVector<qint64> changed; // When each byte last got another value
        int count = 0;
        qint64 last = 0;
        double period = 0.0; // Mean time between frames in ms
        bool shown = false;
        QVector<Sample> log;
        quint64 bits = 0;
        quint64 varied = 0; // The bits that changed at some time
        quint64 known = 0; // The ones that had changed when New Changes was switched on
        quint64 fresh = 0; // The ones that changed after that for the first time
    };

    // A signal in the plot
    struct Trace {
        quint32 key;
        QString sig;
        QCPGraph *graph;
        int next; // The first frame of the log that is not in the plot yet
    };

    Ui::PageCanAnalyzer *ui;
    VescInterface *mVesc;
    QMap<quint32, Frame> mFrames; // By ID, with bit 31 set for an extended one
    QVector<Trace> mTraces;
    QElapsedTimer mTime;
    QTimer mUpdateTimer;
    qint64 mEpoch; // The time of day at time 0, in ms
    qint64 mOffset;
    qint64 mLast;
    int mLogSize;
    double mPlotEnd;
    bool mLoaded;
    bool mDbcChanged;
    bool mPlotChanged;

    void addFrame(const QByteArray &data, quint32 key, qint64 time);
    int findTrace(quint32 key, const QString &sig) const;
    void removeTrace(int ind);
    void updatePlot(qint64 now);

};

#endif // PAGECANANALYZER_H
