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

#ifndef DBCEDITOR_H
#define DBCEDITOR_H

#include <QWidget>
#include <QHash>
#include <QTimer>
#include "dbcfile.h"

class QTableWidgetItem;

namespace Ui {
class DbcEditor;
}

// The first eight bytes of a message with the bits of its signals. Free bits can be marked for a new signal.
class DbcBitView : public QWidget
{
    Q_OBJECT

public:
    explicit DbcBitView(QWidget *parent = nullptr);
    void setMessage(const DbcMessage &msg, int selected);
    void setVaried(quint64 varied);
    int markedStart() const;
    int markedLength() const;
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

signals:
    void signalClicked(int ind);
    void addRequested();

protected:
    bool event(QEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

private:
    DbcMessage mMessage;
    int mSelected;
    quint64 mVaried; // The bits that were seen to change, as the bytes of a frame
    int mMarkFrom; // The marked bits, or -1 when there are none
    int mMarkTo;

    QRectF cellRect(int byte, int bit) const;
    QVector<int> owners(QVector<bool> *clash = nullptr) const;
    int bitAt(const QPoint &pos) const;
    void mark(int from, int to);

};

class DbcEditor : public QWidget
{
    Q_OBJECT

public:
    explicit DbcEditor(QWidget *parent = nullptr);
    ~DbcEditor();
    void open(const QString &fileName);
    const DbcFile &dbc();
    void openMessage(quint32 id, bool isExtended, int dlc, int sig);
    void clearFrames();

signals:
    void canFrameTx(QByteArray data, quint32 id, bool isExtended);
    void dbcChanged();

public slots:
    void canFrameRx(QByteArray data, quint32 id, bool isExtended);

protected:
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private slots:
    void on_newButton_clicked();
    void on_openButton_clicked();
    void on_saveButton_clicked();
    void on_saveAsButton_clicked();
    void on_pdfButton_clicked();
    void on_filterEdit_textChanged(const QString &filter);
    void on_msgAddButton_clicked();
    void on_msgRemoveButton_clicked();
    void on_sigAddButton_clicked();
    void on_sigRemoveButton_clicked();
    void on_sigSendButton_clicked();
    void on_repeatButton_toggled(bool checked);
    void on_msgTable_itemChanged(QTableWidgetItem *item);
    void on_msgTable_currentCellChanged(int row, int column, int previousRow, int previousColumn);
    void on_msgTable_cellClicked(int row, int column);
    void on_msgTable_cellDoubleClicked(int row, int column);
    void on_sigTable_itemChanged(QTableWidgetItem *item);
    void on_sigTable_currentCellChanged(int row, int column, int previousRow, int previousColumn);
    void on_sigTable_cellDoubleClicked(int row, int column);
    void on_commentEdit_textChanged();
    void on_valuesEdit_textChanged();

private:
    Ui::DbcEditor *ui;
    DbcFile mDbc;
    QString mFileName;
    bool mShown;
    QHash<quint32, QByteArray> mFrames;
    QHash<quint32, QByteArray> mTxFrames;
    QHash<quint32, quint64> mVaried;
    QTimer mRepeatTimer;

    DbcMessage *currentMessage();
    DbcSignal *currentSignal();
    QList<int> shownMessages() const;
    void openLast();
    void addSignal(int start, int length);
    void save(const QString &fileName);
    void setChanged(bool changed);
    void setView(int view);
    void applyText();
    void updateText();
    void updateMessages(int select);
    void updateMessageRow(int row);
    void setMessageId(int row, quint32 id, bool isExtended);
    void updateSignals();
    void updateSignalRow(int row);
    void updateDetails();

};

#endif // DBCEDITOR_H
