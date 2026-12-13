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

#include "pagecananalyzer.h"
#include "ui_pagecananalyzer.h"
#include "utility.h"
#include <QDateTime>
#include <QFileDialog>
#include <QMessageBox>
#include <QPainter>
#include <QStyledItemDelegate>

namespace {
enum {
    ColId = 0,
    ColName,
    ColLen,
    ColCount,
    ColRate,
    ColData
};

bool matchesFilter(const QTreeWidgetItem *item, const QString &filter)
{
    if (filter.isEmpty() || item->text(ColId).contains(filter, Qt::CaseInsensitive) ||
            item->text(ColName).contains(filter, Qt::CaseInsensitive)) {
        return true;
    }

    for (int i = 0; i < item->childCount(); i++) {
        if (item->child(i)->text(ColName).contains(filter, Qt::CaseInsensitive)) {
            return true;
        }
    }
    return false;
}

// The data bytes of a frame, the ones that changed a moment ago in the accent color. Which ones is in the user
// role of the item, a byte for each.
class DataDelegate : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        QByteArray changed = index.data(Qt::UserRole).toByteArray();
        if (changed.isEmpty()) {
            QStyledItemDelegate::paint(painter, option, index);
            return;
        }

        QStyleOptionViewItem opt = option;
        initStyleOption(&opt, index);
        QString text = opt.text;
        opt.text.clear();
        QStyle *style = opt.widget->style();
        style->drawControl(QStyle::CE_ItemViewItem, &opt, painter, opt.widget);

        int margin = style->pixelMetric(QStyle::PM_FocusFrameHMargin, nullptr, opt.widget) + 1;
        QRect rect = style->subElementRect(QStyle::SE_ItemViewItemText, &opt, opt.widget).adjusted(margin, 0, 0, 0);
        int step = opt.fontMetrics.horizontalAdvance("00 ");
        bool selected = opt.state & QStyle::State_Selected;
        painter->save();
        painter->setFont(opt.font);
        painter->setClipRect(rect);
        for (int i = 0;i < changed.size();i++) {
            painter->setPen(Utility::getAppQColor(changed.at(i) ? "accent" : selected ? "titleText" : "lightText"));
            painter->drawText(rect.adjusted(i * step, 0, 0, 0), Qt::AlignLeft | Qt::AlignVCenter, text.mid(i * 3, 2));
        }
        painter->restore();
    }
};
}

PageCanAnalyzer::PageCanAnalyzer(QWidget *parent) :
    QWidget(parent),
    ui(new Ui::PageCanAnalyzer)
{
    ui->setupUi(this);

    ui->clearRxButton->setIcon(Utility::getIcon("icons/Delete-96.png"));
    ui->sendButton->setIcon(Utility::getIcon("icons/Send File-96.png"));

    layout()->setContentsMargins(0, 0, 0, 0);
    ui->frameTree->setColumnWidth(ColName, 160);
    ui->frameTree->header()->setSectionResizeMode(ColData, QHeaderView::Stretch);
    ui->frameTree->setColumnWidth(ColId, 130);
    ui->frameTree->setColumnWidth(ColLen, 50);
    ui->frameTree->setColumnWidth(ColCount, 80);
    ui->frameTree->setColumnWidth(ColRate, 90);
    ui->frameTree->setItemDelegateForColumn(ColData, new DataDelegate(this));
    ui->canBaudNoteIcon->setPixmap(QIcon(Utility::getIcon("icons/About-96.png")).pixmap(16, 16));
    mVesc = nullptr;
    mDbcChanged = false;
    mPlotChanged = false;

    ui->openLogButton->setIcon(Utility::getIcon("icons/Open Folder-96.png"));
    ui->saveLogButton->setIcon(Utility::getIcon("icons/Save-96.png"));
    ui->plotSplitter->setStretchFactor(0, 3);
    ui->plotSplitter->setStretchFactor(1, 2);
    ui->plot->setMinimumHeight(100);
    ui->plotFrame->hide();
    ui->plot->yAxis->setTicks(false);
    ui->plot->yAxis->grid()->setVisible(false);
    ui->plot->axisRect()->setRangeDrag(Qt::Horizontal);
    ui->plot->axisRect()->setRangeZoom(Qt::Horizontal);
    ui->plot->setInteractions(QCP::iRangeDrag | QCP::iRangeZoom);
    Utility::setPlotColors(ui->plot);
    Utility::setPlotLegendRow(ui->plot);
    ui->plot->plotLayout()->setRowSpacing(0);
    ui->plot->axisRect()->setMinimumMargins(QMargins(15, 2, 15, 15));
    on_clearRxButton_clicked();

    // A VESC Express forwards the frames that it receives for as long as it is asked to, with CAN mode 2 (comm
    // bridge) that is not stored. Not through another device on the bus, as that would fill the bus.
    QTimer *fwdTimer = new QTimer(this);
    fwdTimer->start(1000);
    connect(fwdTimer, &QTimer::timeout, [this]() {
        if (isVisible() && mVesc && mVesc->isPortConnected() && !mVesc->commands()->getSendCan() &&
                mVesc->getLastFwRxParams().hwType == HW_TYPE_CUSTOM_MODULE) {
            mVesc->commands()->setCanMode(2, false, false);
        }
    });

    mUpdateTimer.start(100);
    connect(&mUpdateTimer, &QTimer::timeout, this, &PageCanAnalyzer::updateFrames);
    connect(ui->dbcEditor, &DbcEditor::dbcChanged, [this]() {
        mDbcChanged = true;
    });
    connect(ui->frameTree, &QTreeWidget::itemSelectionChanged, [this]() {
        ui->dbcButton->setEnabled(ui->frameTree->currentItem() != nullptr);
    });
    ui->dbcButton->setEnabled(false);
}

PageCanAnalyzer::~PageCanAnalyzer()
{
    delete ui;
}

// On a small window the data bytes of the frame to send go on a row of their own
void PageCanAnalyzer::changeEvent(QEvent *event)
{
    if (event->type() == QEvent::StyleChange) {
        bool compact = window()->property("compact").toBool();
        auto put = [this](QWidget *w, int row, int column, int span) {
            ui->gridLayout->removeWidget(w);
            ui->gridLayout->addWidget(w, row, column, 1, span);
        };

        const QList<QWidget*> labels = {ui->label_3, ui->label_4, ui->label_5, ui->label_6,
                                        ui->label_7, ui->label_8, ui->label_9, ui->label_10};
        const QList<QWidget*> boxes = {ui->sendD0Box, ui->sendD1Box, ui->sendD2Box, ui->sendD3Box,
                                       ui->sendD4Box, ui->sendD5Box, ui->sendD6Box, ui->sendD7Box};
        for (int i = 0;i < 8;i++) {
            put(labels.at(i), compact ? 2 : 0, compact ? i : i + 2, 1);
            put(boxes.at(i), compact ? 3 : 1, compact ? i : i + 2, 1);
        }
        put(ui->label_2, 0, 1, compact ? 6 : 1);
        put(ui->sendIdEdit, 1, 1, compact ? 6 : 1);
        put(ui->sendButton, 1, compact ? 7 : 10, 1);
        ui->horizontalLayout_3->setStretch(0, compact ? 0 : 1);
    }

    QWidget::changeEvent(event);
}

VescInterface *PageCanAnalyzer::vesc() const
{
    return mVesc;
}

void PageCanAnalyzer::setVesc(VescInterface *vesc)
{
    mVesc = vesc;

    if (mVesc) {
        reloadParams();
        connect(mVesc->commands(), SIGNAL(canFrameRx(QByteArray,quint32,bool)),
                this, SLOT(canFrameRx(QByteArray,quint32,bool)));
        connect(mVesc->commands(), SIGNAL(canFrameRx(QByteArray,quint32,bool)),
                ui->dbcEditor, SLOT(canFrameRx(QByteArray,quint32,bool)));
        connect(ui->dbcEditor, SIGNAL(canFrameTx(QByteArray,quint32,bool)),
                mVesc->commands(), SLOT(forwardCanFrame(QByteArray,quint32,bool)));
    }
}

void PageCanAnalyzer::openDbc(QString fileName)
{
    ui->tabWidget->setCurrentWidget(ui->dbcEditor);
    ui->dbcEditor->open(fileName);
}

void PageCanAnalyzer::reloadParams()
{
    if (mVesc) {
        ui->paramTable->clearParams();
        ui->paramTable->addParamRow(mVesc->appConfig(), "can_mode");
        ui->paramTable->addParamRow(mVesc->appConfig(), "can_baud_rate");
    }
}

// Time starts with the first frame, and goes on from the end of a file that was opened
void PageCanAnalyzer::canFrameRx(QByteArray data, quint32 id, bool isExtended)
{
    if (mFrames.isEmpty()) {
        on_clearRxButton_clicked();
    } else if (mLoaded) {
        mLoaded = false;
        mOffset = mLast - mTime.elapsed();
    }

    addFrame(data, id | (isExtended ? 0x80000000 : 0), mTime.elapsed() + mOffset);
}

// The frames are counted and kept here and shown by updateFrames, as there can be thousands of them in a second
void PageCanAnalyzer::addFrame(const QByteArray &data, quint32 key, qint64 time)
{
    Frame &f = mFrames[key];
    quint64 bits = 0;
    memcpy(&bits, data.constData(), qMin(qsizetype(8), data.size()));

    if (f.count == 0) {
        // A new ID is a new change as a whole
        f.fresh = ui->changesButton->isChecked() ? ~quint64(0) : 0;
    } else {
        f.varied |= bits ^ f.bits;
        f.fresh |= (bits ^ f.bits) & ~f.known;
    }

    // The mean of all the times between frames at first, later one that follows a change. The time since frames
    // stopped to come is left out.
    double dt = time - f.last;
    if (f.count == 1 || (f.count > 1 && dt < qMax(2000.0, 3.0 * f.period))) {
        f.period += qMax(0.1, 1.0 / f.count) * (dt - f.period);
    }

    f.changed.resize(data.size());
    for (int i = 0;i < data.size();i++) {
        if (f.count == 0) {
            f.changed[i] = time - 1000;
        } else if (i >= f.data.size() || f.data.at(i) != data.at(i)) {
            f.changed[i] = time;
        }
    }

    // The older half of the frames goes when there are too many
    f.log.append({time, bits, int(qMin(qsizetype(8), data.size()))});
    if (++mLogSize > 2000000) {
        mLogSize = 0;
        for (Frame &other: mFrames) {
            other.log.remove(0, other.log.size() / 2);
            mLogSize += other.log.size();
        }
        mPlotChanged = true;
    }

    f.data = data;
    f.bits = bits;
    f.last = time;
    f.count++;
    f.shown = false;
    mLast = time;
}

// A row for each ID in the order of the IDs, and under it the signals that the open DBC file has for it
void PageCanAnalyzer::updateFrames()
{
    if (!ui->frameTree->isVisible()) {
        return;
    }

    const DbcFile &dbc = ui->dbcEditor->dbc();
    qint64 now = mLoaded ? mLast : mTime.elapsed() + mOffset;
    bool newChanges = ui->changesButton->isChecked();
    const QString filter = ui->frameFilter->text().trimmed();
    int row = 0;

    for (auto it = mFrames.begin();it != mFrames.end();it++, row++) {
        Frame &f = it.value();
        quint32 id = it.key() & 0x7FFFFFFF;
        bool isExtended = it.key() != id;
        QTreeWidgetItem *item = ui->frameTree->topLevelItem(row);

        if (!item || item->data(ColId, Qt::UserRole).toUInt() != it.key()) {
            item = new QTreeWidgetItem;
            item->setData(ColId, Qt::UserRole, it.key());
            item->setText(ColId, "0x" + QString("%1").arg(id, isExtended ? 8 : 3, 16, QLatin1Char('0')).toUpper());
            ui->frameTree->insertTopLevelItem(row, item);
            item->setData(ColName, Qt::UserRole, -1);
            f.shown = false;
        }

        // The message of the file with this ID. Its signals have a box each that puts them in the plot.
        int msg = dbc.messages.size() - 1;
        while (msg >= 0 && (dbc.messages.at(msg).id != id || dbc.messages.at(msg).isExtended != isExtended)) {
            msg--;
        }

        if (mDbcChanged || item->data(ColName, Qt::UserRole).toInt() != msg) {
            int sigs = msg >= 0 ? dbc.messages.at(msg).sigs.size() : 0;
            bool expand = item->childCount() == 0 || item->isExpanded();
            while (item->childCount() > sigs) {
                delete item->child(sigs);
            }
            while (item->childCount() < sigs) {
                item->addChild(new QTreeWidgetItem);
            }
            for (int i = 0;i < sigs;i++) {
                QString name = dbc.messages.at(msg).sigs.at(i).name;
                item->child(i)->setText(ColName, name);
                item->child(i)->setCheckState(ColId, findTrace(it.key(), name) >= 0 ? Qt::Checked : Qt::Unchecked);
            }
            item->setText(ColName, msg >= 0 ? dbc.messages.at(msg).name : QString());
            item->setData(ColName, Qt::UserRole, msg);
            item->setExpanded(expand);
            f.shown = false;
        }

        // The rate goes to zero when frames stop to come
        bool silent = now - f.last > qMax(2000.0, 3.0 * f.period);
        item->setText(ColRate, f.period <= 0.0 ? QString() :
                                                 QString::number(silent ? 0.0 : 1000.0 / f.period, 'f', 1) + " Hz");

        // The bytes that changed in the last second, or the ones with new changes
        QByteArray changed(f.data.size(), 0);
        for (int i = 0;i < f.data.size();i++) {
            changed[i] = newChanges ? i < 8 && ((f.fresh >> (8 * i)) & 0xFF) != 0 : now - f.changed.at(i) < 1000;
        }
        item->setData(ColData, Qt::UserRole, changed);

        const bool hidden = (newChanges && f.fresh == 0) || !matchesFilter(item, filter);
        if (item->isHidden() != hidden) {
            auto *current = ui->frameTree->currentItem();
            if (hidden && current && (current == item || current->parent() == item)) {
                ui->frameTree->setCurrentItem(nullptr);
            }
            item->setHidden(hidden);
        }

        if (!f.shown) {
            f.shown = true;
            item->setText(ColLen, QString::number(f.data.size()));
            item->setText(ColCount, QString::number(f.count));
            item->setText(ColData, QString(f.data.toHex(' ')).toUpper());
            for (int i = 0;i < item->childCount();i++) {
                item->child(i)->setText(ColData, dbc.messages.at(msg).valueText(i, f.data));
            }
        }
    }

    mPlotChanged = mPlotChanged || mDbcChanged;
    mDbcChanged = false;
    updatePlot(now);
}

int PageCanAnalyzer::findTrace(quint32 key, const QString &sig) const
{
    int ind = mTraces.size() - 1;
    while (ind >= 0 && (mTraces.at(ind).key != key || mTraces.at(ind).sig != sig)) {
        ind--;
    }
    return ind;
}

void PageCanAnalyzer::removeTrace(int ind)
{
    QCPAxis *axis = mTraces.at(ind).graph->valueAxis();
    ui->plot->removeGraph(mTraces.at(ind).graph);
    ui->plot->axisRect()->removeAxis(axis);
    mTraces.remove(ind);
}

// The box of a signal puts it in the plot or takes it out
void PageCanAnalyzer::on_frameTree_itemChanged(QTreeWidgetItem *item, int column)
{
    if (column != ColId || !item->parent()) {
        return;
    }

    quint32 key = item->parent()->data(ColId, Qt::UserRole).toUInt();
    int ind = findTrace(key, item->text(ColName));
    bool checked = item->checkState(ColId) == Qt::Checked;

    if (checked && ind < 0) {
        // Each signal has a scale of its own in its color, so that small and large ones can be seen together. The
        // lines across the plot are those of the first one.
        QSet<QRgb> used;
        for (const Trace &t: mTraces) {
            used.insert(t.graph->pen().color().rgb());
        }
        int color = 1;
        while (color < 11 && used.contains(Utility::getAppQColor(QString("plot_graph%1").arg(color)).rgb())) {
            color++;
        }

        QColor c = Utility::getAppQColor(QString("plot_graph%1").arg(color));
        QCPAxis *axis = ui->plot->axisRect()->addAxis(QCPAxis::atLeft);
        axis->setBasePen(Qt::NoPen);
        axis->setTickPen(Qt::NoPen);
        axis->setSubTickPen(Qt::NoPen);
        axis->grid()->setPen(ui->plot->xAxis->grid()->pen());
        axis->grid()->setZeroLinePen(ui->plot->xAxis->grid()->pen());
        axis->setTickLabelColor(c);
        axis->setTickLabelFont(ui->plot->xAxis->tickLabelFont());
        axis->ticker()->setTickCount(3);
        Trace t = {key, item->text(ColName), ui->plot->addGraph(ui->plot->xAxis, axis), 0};
        t.graph->setPen(QPen(c, 1.5));
        mTraces.append(t);
    } else if (!checked && ind >= 0) {
        removeTrace(ind);
    }
}

// The plot has the signals with a checked box over time in seconds. It follows the newest frames until it is
// dragged away from them.
void PageCanAnalyzer::updatePlot(qint64 now)
{
    const DbcFile &dbc = ui->dbcEditor->dbc();

    for (int i = mTraces.size() - 1;i >= 0;i--) {
        Trace &t = mTraces[i];
        int msg = dbc.messages.size() - 1;
        while (msg >= 0 && dbc.messages.at(msg).rawId() != t.key) {
            msg--;
        }
        int sig = msg >= 0 ? dbc.messages.at(msg).sigs.size() - 1 : -1;
        while (sig >= 0 && dbc.messages.at(msg).sigs.at(sig).name != t.sig) {
            sig--;
        }

        // A signal that is not in the file any more
        if (sig < 0) {
            removeTrace(i);
            continue;
        }

        if (mPlotChanged) {
            t.graph->data()->clear();
            t.next = 0;
        }

        const Frame f = mFrames.value(t.key);
        for (;t.next < f.log.size();t.next++) {
            const Sample &s = f.log.at(t.next);
            QByteArray data = QByteArray::fromRawData(reinterpret_cast<const char*>(&s.bits), s.len);
            qint64 raw = 0;
            double val = 0.0;
            if (dbc.messages.at(msg).value(sig, data, raw, val)) {
                t.graph->addData(s.time / 1000.0, val);
            }
        }

        t.graph->setName(t.sig + "   " + dbc.messages.at(msg).valueText(sig, f.data));
        t.graph->rescaleValueAxis(false, true);
        t.graph->valueAxis()->grid()->setVisible(i == 0);
        t.graph->valueAxis()->scaleRange(1.2);
    }

    mPlotChanged = false;
    if (ui->plotFrame->isHidden() != mTraces.isEmpty()) {
        ui->plotFrame->setVisible(!mTraces.isEmpty());
        ui->plotSplitter->setSizes({3000, 2000});
    }
    if (mTraces.isEmpty()) {
        return;
    }

    QCPRange range = ui->plot->xAxis->range();
    double end = now / 1000.0;
    if (end > range.upper && mPlotEnd <= range.upper + 0.1 * range.size()) {
        ui->plot->xAxis->setRange(end - range.size(), end);
    }
    mPlotEnd = end;
    ui->plot->replot(QCustomPlot::rpQueuedReplot);
}

void PageCanAnalyzer::on_sendButton_clicked()
{
    if (mVesc) {
        VByteArray vb;
        QVector<int> bytes;

        bytes.append(ui->sendD0Box->value());
        bytes.append(ui->sendD1Box->value());
        bytes.append(ui->sendD2Box->value());
        bytes.append(ui->sendD3Box->value());
        bytes.append(ui->sendD4Box->value());
        bytes.append(ui->sendD5Box->value());
        bytes.append(ui->sendD6Box->value());
        bytes.append(ui->sendD7Box->value());

        for (auto i: bytes) {
            if (i >= 0) {
                vb.vbAppendUint8(quint8(i));
            } else {
                break;
            }
        }

        QString idTxt = ui->sendIdEdit->text().toLower().replace(" ", "");
        quint32 id = 0;
        bool ok = false;

        if (idTxt.startsWith("0x")) {
            idTxt.remove(0, 2);
            id = idTxt.toUInt(&ok, 16);
        } else {
            id = idTxt.toUInt(&ok, 10);
        }

        if (ok) {
            mVesc->commands()->forwardCanFrame(vb, id, ui->sendExtBox->currentIndex() == 1);
        } else {
            mVesc->emitMessageDialog("Send CAN",
                                     "Unable to parse ID. ID must be a decimal number, or "
                                     "a hexadecimal number starting with 0x",
                                     false);
        }
    }
}

// The signals that are in the plot stay in it
void PageCanAnalyzer::on_clearRxButton_clicked()
{
    mFrames.clear();
    ui->frameTree->clear();
    ui->dbcEditor->clearFrames();
    mEpoch = QDateTime::currentMSecsSinceEpoch();
    mTime.start();
    mOffset = 0;
    mLast = 0;
    mLogSize = 0;
    mLoaded = false;
    mPlotChanged = true;
    mPlotEnd = 0.0;
    ui->plot->xAxis->setRange(0.0, 20.0);
}

// A file as candump writes it, with a line such as (1700000000.123456) can0 123#11223344 for each frame. The
// frames are shown as when they were received with the times that they have in the file.
void PageCanAnalyzer::on_openLogButton_clicked()
{
    QString fileName = QFileDialog::getOpenFileName(this,
                                                    tr("Open CAN Log"), QString(),
                                                    tr("CAN logs (*.log *.txt)"));
    QFile file(fileName);
    if (fileName.isEmpty() || !file.open(QIODevice::ReadOnly)) {
        return;
    }

    on_clearRxButton_clicked();

    while (!file.atEnd()) {
        QList<QByteArray> parts = file.readLine().simplified().split(' ');
        QByteArray frame = parts.value(2);
        int sep = frame.indexOf('#');
        bool okTime = false;
        bool okId = false;
        double time = parts.value(0).mid(1, parts.value(0).size() - 2).toDouble(&okTime) * 1000.0;
        quint32 id = frame.left(sep).toUInt(&okId, 16);
        QByteArray hex = frame.mid(sep + 1);

        // Lines that are something else, remote frames and CAN FD frames are left out
        if (okTime && okId && sep > 0 && !hex.startsWith('R') && !hex.startsWith('#')) {
            if (mLogSize == 0) {
                mEpoch = qint64(time);
            }
            addFrame(QByteArray::fromHex(hex), id | (sep > 3 ? 0x80000000 : 0), qint64(time) - mEpoch);
            ui->dbcEditor->canFrameRx(QByteArray::fromHex(hex), id, sep > 3);
        }
    }

    mLoaded = true;
    mPlotEnd = mLast / 1000.0;
    ui->plot->xAxis->setRange(0.0, qMax(1.0, mPlotEnd));
}

void PageCanAnalyzer::on_saveLogButton_clicked()
{
    QString fileName = QFileDialog::getSaveFileName(this,
                                                    tr("Save CAN Log"), QString(),
                                                    tr("CAN logs (*.log *.txt)"));
    if (fileName.isEmpty()) {
        return;
    }

    QFile file(QFileInfo(fileName).suffix().isEmpty() ? fileName + ".log" : fileName);
    if (!file.open(QIODevice::WriteOnly)) {
        return;
    }

    // The frames of all IDs in the order of their times
    QVector<QPair<qint64, QByteArray>> lines;
    for (auto it = mFrames.begin();it != mFrames.end();it++) {
        QByteArray id = QByteArray::number(it.key() & 0x7FFFFFFF, 16).rightJustified(it.key() >> 31 ? 8 : 3, '0');
        for (const Sample &s: it.value().log) {
            QByteArray data(reinterpret_cast<const char*>(&s.bits), s.len);
            lines.append({s.time, (id + "#" + data.toHex()).toUpper()});
        }
    }
    std::stable_sort(lines.begin(), lines.end(), [](const auto &a, const auto &b) {
        return a.first < b.first;
    });

    for (const auto &line: lines) {
        file.write("(" + QByteArray::number((mEpoch + line.first) / 1000.0, 'f', 6) + ") can0 " + line.second + "\n");
    }
}

// From now on only the bits count that never changed before
void PageCanAnalyzer::on_changesButton_toggled(bool checked)
{
    (void)checked;

    for (Frame &f: mFrames) {
        f.known = f.varied;
        f.fresh = 0;
    }
}

// The frame of the selected row, or of the signal in it, is opened in the DBC editor
void PageCanAnalyzer::on_dbcButton_clicked()
{
    QTreeWidgetItem *item = ui->frameTree->currentItem();
    if (item) {
        QTreeWidgetItem *top = item->parent() ? item->parent() : item;
        quint32 key = top->data(ColId, Qt::UserRole).toUInt();
        ui->tabWidget->setCurrentWidget(ui->dbcEditor);
        ui->dbcEditor->openMessage(key & 0x7FFFFFFF, key & 0x80000000, mFrames.value(key).data.size(),
                                   top->indexOfChild(item));
    }
}

void PageCanAnalyzer::on_updateCanBaudButton_clicked()
{
    if (mVesc) {
        QMessageBox::StandardButton reply;
        reply = QMessageBox::information(this,
                                         tr("Update CAN Baudrate"),
                                         tr("This is going to update the CAN-bus baudrate on all connected "
                                            "VESC-based devices. This is only supported in firmware 6.06 or "
                                            "later. If the update fails the CAN-bus might become unusable until "
                                            "it is reconfigured manually. Do you want to continue?"),
                                         QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);

        if (reply == QMessageBox::Yes) {
            ui->updateCanBaudButton->setEnabled(false);
            Utility::canUpdateBaudAllBlocking(mVesc, ui->canBaudBox->currentText().toInt());
            ui->updateCanBaudButton->setEnabled(true);

            QTimer::singleShot(1000, [this]() {
                if (mVesc->getLastFwRxParams().hwType == HW_TYPE_VESC) {
                    mVesc->commands()->getAppConf();
                } else {
                    mVesc->commands()->customConfigGet(0, false);
                }
            });
        }
    }
}

