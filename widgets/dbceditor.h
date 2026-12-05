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

// The first eight bytes of a message with the bits of its signals
class DbcBitView : public QWidget
{
    Q_OBJECT

public:
    explicit DbcBitView(QWidget *parent = nullptr);
    void setMessage(const DbcMessage &msg, int selected);
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

signals:
    void signalClicked(int ind);

protected:
    bool event(QEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

private:
    DbcMessage mMessage;
    int mSelected;

    QRectF cellRect(int byte, int bit) const;
    QVector<int> owners(QVector<bool> *clash = nullptr) const;
    int signalAt(const QPoint &pos) const;

};

class DbcEditor : public QWidget
{
    Q_OBJECT

public:
    explicit DbcEditor(QWidget *parent = nullptr);
    ~DbcEditor();
    void open(const QString &fileName);

signals:
    void canFrameTx(QByteArray data, quint32 id, bool isExtended);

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
    QTimer mRepeatTimer;

    DbcMessage *currentMessage();
    DbcSignal *currentSignal();
    QList<int> shownMessages() const;
    void save(const QString &fileName);
    void setChanged(bool changed);
    void setView(int view);
    void applyText();
    void updateText();
    void updateMessages(int select);
    void updateMessageRow(int row);
    void updateSignals();
    void updateSignalRow(int row);
    void updateDetails();

};

#endif // DBCEDITOR_H
