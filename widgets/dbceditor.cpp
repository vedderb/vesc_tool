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

#include "dbceditor.h"
#include "ui_dbceditor.h"
#include "utility.h"
#include <QApplication>
#include <QFileDialog>
#include <QFileInfo>
#include <QHelpEvent>
#include <QLocale>
#include <QMenu>
#include <QPainter>
#include <QPdfWriter>
#include <QRegularExpression>
#include <QScrollBar>
#include <QSet>
#include <QSettings>
#include <QShortcut>
#include <QTextDocument>
#include <QToolTip>

namespace {
enum {
    MsgId = 0,
    MsgType,
    MsgName,
    MsgDlc,
    MsgCycle,
    MsgSender
};

enum {
    SigName = 0,
    SigValue,
    SigStart,
    SigBits,
    SigOrder,
    SigSign,
    SigFactor,
    SigOffset,
    SigUnit,
    SigMin,
    SigMax,
    SigMux,
    SigReceivers
};

void setRow(QTableWidget *table, int row, const QStringList &texts, const QList<int> &fixed = {})
{
    QSignalBlocker blocker(table);
    for (int i = 0;i < texts.size();i++) {
        QTableWidgetItem *item = table->item(row, i);
        if (!item) {
            item = new QTableWidgetItem;
            if (fixed.contains(i)) {
                item->setFlags(item->flags() & ~Qt::ItemIsEditable);
            }
            table->setItem(row, i, item);
        }
        item->setText(texts.at(i));
    }
}

QString number(double d)
{
    return QString::number(d, 'g', QLocale::FloatingPointShortest);
}

// The number in a text that was typed, with a point or a comma, or the old value when it is not a number
double number(QString text, double old)
{
    bool ok = false;
    double res = text.replace(',', '.').toDouble(&ok);
    return ok ? res : old;
}

// Names in a DBC file have letters, digits and underscores only
QString identifier(QString text)
{
    static const QRegularExpression other("\\W");
    return text.replace(other, "_");
}
}

DbcBitView::DbcBitView(QWidget *parent) : QWidget(parent)
{
    mSelected = -1;
    mVaried = 0;
    mMarkFrom = -1;
    mMarkTo = -1;
}

void DbcBitView::setVaried(quint64 varied)
{
    if (varied != mVaried) {
        mVaried = varied;
        update();
    }
}

void DbcBitView::setMessage(const DbcMessage &msg, int selected)
{
    mMessage = msg;
    mSelected = selected;
    mark(-1, -1);
}

QSize DbcBitView::sizeHint() const
{
    return QSize(200, window()->property("compact").toBool() ? 136 : 184);
}

QSize DbcBitView::minimumSizeHint() const
{
    return QSize(150, 110);
}

// Byte 0 is the top row and bit 7 the left column, with the numbers of the bits above and of the bytes at the left
QRectF DbcBitView::cellRect(int byte, int bit) const
{
    double w = (width() - 16) / 8.0;
    double h = (height() - 16) / 8.0;
    return QRectF(16 + (7 - bit) * w, 16 + byte * h, w, h);
}

// The signal that each of the 64 bits belongs to, or -1. Of the multiplexed signals only the ones that are sent
// together with the selected signal are there, or the first group.
QVector<int> DbcBitView::owners(QVector<bool> *clash) const
{
    QVector<int> res(64, -1);
    QString mux = mSelected >= 0 && mSelected < mMessage.sigs.size() ? mMessage.sigs.at(mSelected).mux : QString();

    for (int i = 0;i < mMessage.sigs.size();i++) {
        const DbcSignal &sig = mMessage.sigs.at(i);
        if (sig.mux.startsWith('m')) {
            if (!mux.startsWith('m')) {
                mux = sig.mux;
            } else if (sig.mux != mux) {
                continue;
            }
        }

        for (int j = 0;j < sig.length;j++) {
            int pos = sig.bitPos(j);
            if (pos >= 0 && pos < 64) {
                if (clash && res.at(pos) >= 0) {
                    (*clash)[pos] = true;
                }
                if (res.at(pos) < 0 || res.at(pos) != mSelected) {
                    res[pos] = i;
                }
            }
        }
    }

    return res;
}

int DbcBitView::bitAt(const QPoint &pos) const
{
    for (int i = 0;i < 64;i++) {
        if (cellRect(i / 8, i % 8).contains(pos)) {
            return i;
        }
    }

    return -1;
}

int DbcBitView::markedStart() const
{
    return qMin(mMarkFrom, mMarkTo);
}

int DbcBitView::markedLength() const
{
    return mMarkFrom >= 0 ? qAbs(mMarkFrom - mMarkTo) + 1 : 0;
}

void DbcBitView::mark(int from, int to)
{
    mMarkFrom = from;
    mMarkTo = to;
    update();
}

// A click on a signal selects it. A click or a drag over free bits marks them, and the menu of the right button adds
// a signal with them.
bool DbcBitView::event(QEvent *event)
{
    if (event->type() == QEvent::StyleChange) {
        updateGeometry();
    } else if (event->type() == QEvent::ToolTip) {
        int bit = bitAt(static_cast<QHelpEvent*>(event)->pos());
        int ind = bit >= 0 ? owners().at(bit) : -1;
        QString tip = ind >= 0 ? mMessage.sigs.at(ind).name :
                                 tr("Click or drag to mark free bits. Right click or Add makes a signal of them.");
        QToolTip::showText(static_cast<QHelpEvent*>(event)->globalPos(), bit >= 0 ? tip : QString(), this);
        return true;
    } else if (event->type() == QEvent::MouseButtonPress) {
        int bit = bitAt(static_cast<QMouseEvent*>(event)->pos());
        int ind = bit >= 0 ? owners().at(bit) : -1;
        bool isMarked = bit >= markedStart() && bit < markedStart() + markedLength();
        if (ind >= 0) {
            mark(-1, -1);
            emit signalClicked(ind);
        } else if (static_cast<QMouseEvent*>(event)->button() == Qt::LeftButton || !isMarked) {
            mark(bit, bit);
        }
    } else if (event->type() == QEvent::MouseMove && mMarkFrom >= 0 &&
               static_cast<QMouseEvent*>(event)->buttons() == Qt::LeftButton) {
        // The marked bits end before the first one that a signal has
        int bit = bitAt(static_cast<QMouseEvent*>(event)->pos());
        const QVector<int> own = owners();
        int to = mMarkFrom;
        while (bit >= 0 && to != bit && own.at(to + (bit > to ? 1 : -1)) < 0) {
            to += bit > to ? 1 : -1;
        }
        if (bit >= 0) {
            mark(mMarkFrom, to);
        }
    } else if (event->type() == QEvent::ContextMenu && mMarkFrom >= 0) {
        QMenu menu(this);
        menu.addAction(tr("Add Signal"), this, &DbcBitView::addRequested);
        menu.exec(static_cast<QContextMenuEvent*>(event)->globalPos());
        return true;
    }

    return QWidget::event(event);
}

void DbcBitView::paintEvent(QPaintEvent *event)
{
    (void)event;

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    QFont f = font();
    f.setPointSize(9);
    painter.setFont(f);

    QVector<bool> clash(64, false);
    QVector<int> own = owners(&clash);
    QColor blue = Utility::getAppQColor("lightAccent");

    painter.setPen(Utility::getAppQColor("mutedText"));
    for (int i = 0;i < 8;i++) {
        painter.drawText(QRectF(cellRect(0, i).left(), 0, cellRect(0, i).width(), 16), Qt::AlignCenter, QString::number(i));
        painter.drawText(QRectF(0, cellRect(i, 0).top(), 16, cellRect(i, 0).height()), Qt::AlignCenter, QString::number(i));
    }

    // The bits of a signal that are side by side in a byte are one bar with its name
    for (int byte = 0;byte < 8;byte++) {
        for (int bit = 7;bit >= 0;bit--) {
            int pos = byte * 8 + bit;
            int ind = own.at(pos);
            int last = bit;
            while (ind >= 0 && last > 0 && own.at(pos - 1 - bit + last) == ind && clash.at(pos - 1 - bit + last) == clash.at(pos)) {
                last--;
            }

            QRectF rect = cellRect(byte, bit).united(cellRect(byte, last)).adjusted(1, 1, -1, -1);
            QString text = QString::number(pos);
            QColor color = Utility::getAppQColor("line");
            painter.setPen(Qt::NoPen);

            // Free bits that were seen to change have a tint, and the ones that are marked an outline
            bool varied = (mVaried >> pos) & 1;
            if (ind < 0 && varied) {
                color = Utility::getAppQColor("accent");
                color.setAlpha(70);
            }
            if (pos >= markedStart() && pos < markedStart() + markedLength()) {
                painter.setPen(QPen(Utility::getAppQColor("accent"), 1));
            }

            if (ind >= 0) {
                text = mMessage.sigs.at(ind).name;
                color = clash.at(pos) ? Utility::getAppQColor("danger") : ind == mSelected ? Utility::getAppQColor("accent") : blue;
                painter.setPen(QPen(color, 1));
                color.setAlpha(ind == mSelected ? 90 : 50);
                if (painter.fontMetrics().horizontalAdvance(text) > rect.width() - 6) {
                    text = last < bit ? painter.fontMetrics().elidedText(text, Qt::ElideRight, rect.width() - 6) : QString::number(pos);
                }
            }

            painter.setBrush(color);
            painter.drawRoundedRect(rect.adjusted(0.5, 0.5, -0.5, -0.5), 4, 4);
            painter.setPen(Utility::getAppQColor(ind >= 0 ? "titleText" : varied ? "lightText" : "disabledText"));
            painter.drawText(rect, Qt::AlignCenter, text);
            bit = last;
        }
    }
}

DbcEditor::DbcEditor(QWidget *parent) :
    QWidget(parent),
    ui(new Ui::DbcEditor)
{
    ui->setupUi(this);
    mShown = false;

    ui->newButton->setIcon(Utility::getIcon("icons/Plus Math-96.png"));
    ui->openButton->setIcon(Utility::getIcon("icons/Open Folder-96.png"));
    ui->recentButton->setIcon(Utility::getIcon("icons/History-96.png"));
    ui->saveButton->setIcon(Utility::getIcon("icons/Save-96.png"));
    ui->saveAsButton->setIcon(Utility::getIcon("icons/Save as-96.png"));
    ui->pdfButton->setIcon(Utility::getIcon("icons/Download-96.png"));
    ui->msgAddButton->setIcon(Utility::getIcon("icons/Plus Math-96.png"));
    ui->sigAddButton->setIcon(Utility::getIcon("icons/Plus Math-96.png"));
    ui->msgRemoveButton->setIcon(Utility::getIcon("icons/Delete-96.png"));
    ui->sigRemoveButton->setIcon(Utility::getIcon("icons/Delete-96.png"));
    ui->sigSendButton->setIcon(Utility::getIcon("icons/Send File-96.png"));
    ui->repeatButton->setIcon(Utility::getIcon("icons/Refresh-96.png"));

    QMenu *recentMenu = new QMenu(this);
    ui->recentButton->setMenu(recentMenu);
    connect(recentMenu, &QMenu::aboutToShow, this, [this, recentMenu]() {
        QStringList recent;
        for (const auto &f: QSettings().value("dbceditor/recentfiles").toStringList()) {
            if (QFileInfo::exists(f)) {
                recent.append(f);
            }
        }
        QSettings().setValue("dbceditor/recentfiles", recent);

        recentMenu->clear();
        for (const auto &f: recent) {
            recentMenu->addAction(f, this, [this, f]() { open(f); });
        }
        if (recent.isEmpty()) {
            recentMenu->addAction(tr("No recent files"))->setEnabled(false);
        }
    });

    ui->msgTable->horizontalHeaderItem(MsgType)->setToolTip(tr("Double click to change. An ID above 0x7FF is always extended."));
    ui->sigTable->horizontalHeader()->setSectionResizeMode(SigValue, QHeaderView::Fixed);
    ui->sigTable->setColumnWidth(SigValue, 110);
    ui->sigTable->horizontalHeaderItem(SigValue)->setToolTip(tr("The value in the frame that came last. A value can be typed to send it."));
    ui->sigTable->horizontalHeaderItem(SigOrder)->setToolTip(tr("Double click to change. The signal keeps its bytes."));
    ui->sigTable->horizontalHeaderItem(SigSign)->setToolTip(tr("Double click to change. A float has 32 or 64 bits."));
    connect(ui->textFontBox, &QSpinBox::valueChanged, [this](int size) {
        QFont f = ui->textEdit->font();
        f.setPointSize(size);
        ui->textEdit->setFont(f);
        ui->textEdit->setTabStopDistance(4 * ui->textEdit->fontMetrics().horizontalAdvance(' '));
        QSettings().setValue("dbceditor/textfontsize", size);
    });
    ui->textFontBox->setValue(QSettings().value("dbceditor/textfontsize", 9).toInt());
    emit ui->textFontBox->valueChanged(ui->textFontBox->value());

    // The search wraps around the end of the text, and typing searches from the start of the current match
    auto find = [this](QTextDocument::FindFlags flags, int from) {
        QTextDocument *doc = ui->textEdit->document();
        QString text = ui->textSearchEdit->text();
        QTextCursor found = doc->find(text, from, flags);
        if (found.isNull()) {
            found = doc->find(text, flags & QTextDocument::FindBackward ? doc->characterCount() : 0, flags);
        }
        if (!found.isNull()) {
            ui->textEdit->setTextCursor(found);
        }
    };
    connect(ui->textSearchEdit, &QLineEdit::textEdited, [this, find]() {
        find({}, ui->textEdit->textCursor().selectionStart());
    });
    connect(ui->textSearchEdit, &QLineEdit::returnPressed, ui->textNextButton, &QPushButton::click);
    connect(ui->textNextButton, &QPushButton::clicked, [this, find]() {
        find({}, ui->textEdit->textCursor().selectionEnd());
    });
    connect(ui->textPrevButton, &QPushButton::clicked, [this, find]() {
        find(QTextDocument::FindBackward, ui->textEdit->textCursor().selectionStart());
    });
    new QShortcut(QKeySequence::Find, ui->textPage, [this]() {
        ui->textSearchEdit->setFocus();
        ui->textSearchEdit->selectAll();
    }, Qt::WidgetWithChildrenShortcut);

    ui->lispEdit->setModeLisp();
    ui->lispEdit->codeEditor()->setReadOnly(true);

    connect(ui->bitView, &DbcBitView::signalClicked, ui->sigTable, &QTableWidget::selectRow);
    connect(ui->bitView, &DbcBitView::addRequested, this, &DbcEditor::on_sigAddButton_clicked);
    connect(&mRepeatTimer, &QTimer::timeout, this, &DbcEditor::on_sigSendButton_clicked);

    QList<QAbstractButton*> views = {ui->tableButton, ui->textButton, ui->lispButton};
    for (int i = 0;i < views.size();i++) {
        connect(views.at(i), &QAbstractButton::clicked, [this, i]() {
            setView(i);
        });
    }

    connect(ui->textEdit, &QPlainTextEdit::modificationChanged, [this](bool changed) {
        if (changed) {
            Utility::setStyleProperty(ui->saveButton, "primary", true);
        }
    });

    ui->tableSplitter->setSizes({1000, 1000});
    updateMessages(0);
}

DbcEditor::~DbcEditor()
{
    delete ui;
}

// The file that was open last is read when the editor is shown for the first time.
// The values are not written while the editor is hidden, so they are when it is shown
void DbcEditor::showEvent(QShowEvent *event)
{
    openLast();
    for (int i = 0;currentMessage() && i < currentMessage()->sigs.size();i++) {
        updateSignalRow(i);
    }
    ui->bitView->setVaried(currentMessage() ? mVaried.value(currentMessage()->rawId()) : 0);
    QWidget::showEvent(event);
}

// Nothing is sent from an editor that is not seen
void DbcEditor::hideEvent(QHideEvent *event)
{
    ui->repeatButton->setChecked(false);
    QWidget::hideEvent(event);
}

// The values of the signals of the open message are from the frame of it that came last. They stay as they are
// while a cell of the table is edited, as writing them would take away what is typed.
void DbcEditor::canFrameRx(QByteArray data, quint32 id, bool isExtended)
{
    quint32 key = id | (isExtended ? 0x80000000 : 0);
    QByteArray &last = mFrames[key];
    quint64 bits = 0;
    quint64 lastBits = 0;
    memcpy(&bits, data.constData(), qMin(qsizetype(8), data.size()));
    memcpy(&lastBits, last.constData(), qMin(qsizetype(8), last.size()));
    if (!last.isEmpty()) {
        mVaried[key] |= bits ^ lastBits;
    }
    last = data;

    DbcMessage *msg = currentMessage();
    if (isVisible() && msg && msg->rawId() == key) {
        ui->bitView->setVaried(mVaried.value(key));
        bool isEdited = ui->sigTable->viewport()->isAncestorOf(QApplication::focusWidget());
        for (int i = 0;i < msg->sigs.size() && !isEdited;i++) {
            updateSignalRow(i);
        }
    }
}

DbcMessage *DbcEditor::currentMessage()
{
    int row = ui->msgTable->currentRow();
    return row >= 0 && row < mDbc.messages.size() ? &mDbc.messages[row] : nullptr;
}

DbcSignal *DbcEditor::currentSignal()
{
    DbcMessage *msg = currentMessage();
    int row = ui->sigTable->currentRow();
    return msg && row >= 0 && row < msg->sigs.size() ? &msg->sigs[row] : nullptr;
}

void DbcEditor::open(const QString &fileName)
{
    mShown = true;

    DbcFile dbc;
    if (!dbc.load(fileName)) {
        ui->fileLabel->setText(tr("Could not open %1").arg(fileName));
        return;
    }

    mDbc = dbc;
    mFileName = fileName;
    QSettings set;
    set.setValue("dbceditor/lastfile", fileName);
    QStringList recent = set.value("dbceditor/recentfiles").toStringList();
    recent.removeAll(fileName);
    recent.prepend(fileName);
    set.setValue("dbceditor/recentfiles", recent.mid(0, 10));
    setChanged(false);
    updateMessages(0);
}

// The file of last time is opened when the editor is first shown or asked for its file
void DbcEditor::openLast()
{
    if (!mShown) {
        mShown = true;
        QString last = QSettings().value("dbceditor/lastfile").toString();
        if (QFileInfo::exists(last)) {
            open(last);
        }
    }
}

// The frames that were received, and with them the bits that were seen to change, are forgotten
void DbcEditor::clearFrames()
{
    mFrames.clear();
    mVaried.clear();
}

const DbcFile &DbcEditor::dbc()
{
    openLast();
    return mDbc;
}

// Opens the message with an ID, and a signal of it when sig is not negative. A message that is not in the file is
// added to it.
void DbcEditor::openMessage(quint32 id, bool isExtended, int dlc, int sig)
{
    openLast();
    ui->tableButton->click();
    ui->filterEdit->clear();

    int row = 0;
    while (row < mDbc.messages.size() &&
           (mDbc.messages.at(row).id != id || mDbc.messages.at(row).isExtended != isExtended)) {
        row++;
    }

    if (row == mDbc.messages.size()) {
        DbcMessage msg;
        msg.id = id;
        msg.isExtended = isExtended;
        msg.dlc = dlc;
        msg.name = "Msg_" + QString::number(id, 16).toUpper();
        mDbc.messages.append(msg);
        setChanged(true);
        updateMessages(row);
    } else {
        ui->msgTable->setCurrentCell(row, 0);
        ui->sigTable->setCurrentCell(sig, 0);
    }
}

// The messages that the filter shows
QList<int> DbcEditor::shownMessages() const
{
    QList<int> inds;

    for (int i = 0;i < mDbc.messages.size();i++) {
        if (!ui->msgTable->isRowHidden(i)) {
            inds.append(i);
        }
    }

    return inds;
}

void DbcEditor::save(const QString &fileName)
{
    applyText();
    if (!mDbc.save(fileName)) {
        ui->fileLabel->setText(tr("Could not write %1").arg(fileName));
        return;
    }

    mFileName = fileName;
    QSettings().setValue("dbceditor/lastfile", fileName);
    setChanged(false);
}

// The save button is lit while there are changes to save
void DbcEditor::setChanged(bool changed)
{
    Utility::setStyleProperty(ui->saveButton, "primary", changed);
    ui->fileLabel->setText((mFileName.isEmpty() ? tr("No file opened") : QFileInfo(mFileName).fileName()) +
                           (mDbc.badLines > 0 ? tr(" (%1 lines not understood)").arg(mDbc.badLines) : QString()));
    ui->fileLabel->setToolTip(mFileName);
    if (!changed) {
        ui->textEdit->document()->setModified(false);
    }
    emit dbcChanged();
}

void DbcEditor::setView(int view)
{
    applyText();
    ui->viewStack->setCurrentIndex(view);
    ui->filterEdit->setEnabled(ui->viewStack->currentWidget() != ui->textPage);
    updateText();
}

// The text of the file is read when it was changed in the text view
void DbcEditor::applyText()
{
    if (ui->viewStack->currentWidget() == ui->textPage && ui->textEdit->document()->isModified()) {
        QString text = ui->textEdit->toPlainText();
        mDbc.parse(mDbc.toString().contains('\r') ? text.replace("\n", "\r\n") : text);
        setChanged(true);
        updateMessages(ui->msgTable->currentRow());
    }
}

// The text views are written when they are open: the file as it is now, and LispBM code for the messages that
// the filter shows. The text of the file stays at the place where it was.
void DbcEditor::updateText()
{
    if (ui->viewStack->currentWidget() == ui->textPage) {
        QSignalBlocker blocker(ui->textEdit);
        int pos = ui->textEdit->verticalScrollBar()->value();
        ui->textEdit->setPlainText(mDbc.toString().remove('\r'));
        ui->textEdit->verticalScrollBar()->setValue(pos);
    } else if (ui->viewStack->currentWidget() == ui->lispPage) {
        ui->lispEdit->codeEditor()->setPlainText(mDbc.toLisp(shownMessages()));
    }
}

void DbcEditor::updateMessages(int select)
{
    {
        QSignalBlocker blocker(ui->msgTable);
        ui->msgTable->setRowCount(mDbc.messages.size());
        for (int i = 0;i < mDbc.messages.size();i++) {
            updateMessageRow(i);
        }
        ui->msgTable->setCurrentCell(qMax(0, qMin(select, mDbc.messages.size() - 1)), 0);
        ui->msgTable->resizeColumnsToContents();
    }

    on_filterEdit_textChanged(ui->filterEdit->text());
    updateSignals();
}

// An extended ID is written with eight digits and a standard one with three
void DbcEditor::updateMessageRow(int row)
{
    const DbcMessage &msg = mDbc.messages.at(row);
    setRow(ui->msgTable, row, {"0x" + QString("%1").arg(msg.id, msg.isExtended ? 8 : 3, 16, QLatin1Char('0')).toUpper(),
                               msg.isExtended ? tr("Extended") : tr("Standard"), msg.name, QString::number(msg.dlc),
                               msg.cycleTime > 0 ? QString::number(msg.cycleTime) : QString(), msg.sender}, {MsgType});
}

// An ID that another message has is not taken, as the comments and values in the file go by the ID
void DbcEditor::setMessageId(int row, quint32 id, bool isExtended)
{
    DbcMessage &msg = mDbc.messages[row];
    DbcMessage old = msg;
    msg.id = id;
    msg.isExtended = isExtended || id > 0x7FF;
    for (int i = 0;i < mDbc.messages.size();i++) {
        if (i != row && mDbc.messages.at(i).rawId() == msg.rawId()) {
            msg = old;
        }
    }
    mDbc.updateOther(old, QString(), QString::number(msg.rawId()));
    updateMessageRow(row);
    ui->msgTable->resizeColumnToContents(MsgId);
    ui->msgTable->resizeColumnToContents(MsgType);
}

void DbcEditor::updateSignals()
{
    DbcMessage *msg = currentMessage();
    ui->repeatButton->setChecked(false);

    {
        QSignalBlocker blocker(ui->sigTable);
        ui->sigTable->setRowCount(msg ? msg->sigs.size() : 0);
        ui->sigTable->clearSelection();
        ui->sigTable->setCurrentItem(nullptr);
    }

    for (int i = 0;msg && i < msg->sigs.size();i++) {
        updateSignalRow(i);
    }
    ui->sigTable->resizeColumnsToContents();
    ui->sigTable->setColumnWidth(SigValue, 110);

    updateDetails();
}

void DbcEditor::updateSignalRow(int row)
{
    const DbcMessage *msg = currentMessage();
    const DbcSignal &sig = msg->sigs.at(row);
    setRow(ui->sigTable, row,
           {sig.name, msg->valueText(row, mFrames.value(msg->rawId())),
            QString::number(sig.startBit), QString::number(sig.length), sig.bigEndian ? tr("Big") : tr("Little"),
            sig.isFloat() ? tr("Float") : sig.isSigned ? tr("Signed") : tr("Unsigned"),
            number(sig.factor), number(sig.offset), sig.unit, number(sig.min), number(sig.max), sig.mux, sig.receivers},
           {SigOrder, SigSign});
}

// The comment is the one of the signal that is selected, or of the message when none is
void DbcEditor::updateDetails()
{
    DbcMessage *msg = currentMessage();
    DbcSignal *sig = currentSignal();
    QSignalBlocker commentBlocker(ui->commentEdit);
    QSignalBlocker valuesBlocker(ui->valuesEdit);
    QStringList values;

    for (int i = 0;sig && i < sig->values.size();i++) {
        values.append(QString::number(sig->values.at(i).first) + " " + sig->values.at(i).second);
    }

    ui->commentBox->setTitle(sig ? tr("Signal Comment") : tr("Message Comment"));
    ui->commentEdit->setPlainText(sig ? sig->comment : msg ? msg->comment : QString());
    ui->commentEdit->setEnabled(msg != nullptr);
    ui->valuesEdit->setPlainText(values.join('\n'));
    ui->valuesEdit->setEnabled(sig != nullptr);
    ui->sigSendButton->setEnabled(msg != nullptr);
    ui->repeatButton->setEnabled(msg != nullptr);
    ui->bitView->setMessage(msg ? *msg : DbcMessage(), ui->sigTable->currentRow());
    ui->bitView->setVaried(msg ? mVaried.value(msg->rawId()) : 0);
}

void DbcEditor::on_newButton_clicked()
{
    mDbc = DbcFile();
    mFileName.clear();
    setChanged(false);
    updateMessages(0);
}

void DbcEditor::on_openButton_clicked()
{
    QString fileName = QFileDialog::getOpenFileName(this,
                                                    tr("Open DBC File"), mFileName,
                                                    tr("DBC files (*.dbc *.DBC)"));

    if (!fileName.isEmpty()) {
        open(fileName);
    }
}

void DbcEditor::on_saveButton_clicked()
{
    if (mFileName.isEmpty()) {
        on_saveAsButton_clicked();
    } else {
        save(mFileName);
    }
}

void DbcEditor::on_saveAsButton_clicked()
{
    QString fileName = QFileDialog::getSaveFileName(this,
                                                    tr("Save DBC File"), mFileName,
                                                    tr("DBC files (*.dbc *.DBC)"));

    if (!fileName.isEmpty()) {
        save(fileName.endsWith(".dbc", Qt::CaseInsensitive) ? fileName : fileName + ".dbc");
    }
}

// A document about the messages that the filter shows
void DbcEditor::on_pdfButton_clicked()
{
    QFileInfo file(mFileName);
    QString title = mFileName.isEmpty() ? tr("CAN Messages") : file.completeBaseName();
    QString fileName = QFileDialog::getSaveFileName(this,
                                                    tr("Export PDF"),
                                                    (mFileName.isEmpty() ? QString() : file.path() + "/") + title + ".pdf",
                                                    tr("PDF files (*.pdf *.PDF)"));

    if (fileName.isEmpty()) {
        return;
    }

    applyText();

    QPdfWriter pdf(fileName.endsWith(".pdf", Qt::CaseInsensitive) ? fileName : fileName + ".pdf");
    pdf.setTitle(title);

    QTextDocument doc;
    doc.setDefaultFont(QFont(font().family(), 9));
    doc.setHtml(mDbc.toHtml(shownMessages(), title));
#ifndef QT_NO_PRINTER
    doc.print(&pdf);
#endif
}

// A message is shown when the text is in its ID, name, sender or comment or in the name of one of its signals.
// When the open message is not shown any more, the first one that is shown is opened.
void DbcEditor::on_filterEdit_textChanged(const QString &filter)
{
    int first = -1;

    for (int i = 0;i < mDbc.messages.size();i++) {
        const DbcMessage &msg = mDbc.messages.at(i);
        bool show = (ui->msgTable->item(i, MsgId)->text() + " " + msg.name + " " + msg.sender + " " +
                     msg.comment).contains(filter, Qt::CaseInsensitive);
        for (const DbcSignal &sig: msg.sigs) {
            show = show || sig.name.contains(filter, Qt::CaseInsensitive);
        }
        ui->msgTable->setRowHidden(i, !show);
        first = show && first < 0 ? i : first;
    }

    if (ui->msgTable->currentRow() < 0 || ui->msgTable->isRowHidden(ui->msgTable->currentRow())) {
        ui->msgTable->setCurrentCell(first, 0);
    }

    updateText();
}

// A new message gets the first ID that is free
void DbcEditor::on_msgAddButton_clicked()
{
    DbcMessage msg;
    msg.name = "New_Message";
    QSet<quint32> ids;
    for (const DbcMessage &m: mDbc.messages) {
        ids.insert(m.rawId());
    }
    while (ids.contains(msg.id)) {
        msg.id++;
    }
    ui->filterEdit->clear();
    mDbc.messages.append(msg);
    setChanged(true);
    updateMessages(mDbc.messages.size() - 1);
}

void DbcEditor::on_msgRemoveButton_clicked()
{
    int row = ui->msgTable->currentRow();
    if (currentMessage()) {
        mDbc.updateOther(*currentMessage(), QString(), QString());
        mDbc.messages.remove(row);
        setChanged(true);
        updateMessages(row);
    }
}

// A new signal has the free bits that are marked in the frame, or starts after the last bit that is in use
void DbcEditor::on_sigAddButton_clicked()
{
    if (ui->bitView->markedLength() > 0) {
        addSignal(ui->bitView->markedStart(), ui->bitView->markedLength());
        return;
    }

    int start = 0;
    for (int i = 0;currentMessage() && i < currentMessage()->sigs.size();i++) {
        const DbcSignal &s = currentMessage()->sigs.at(i);
        for (int j = 0;j < s.length;j++) {
            start = qMax(start, s.bitPos(j) + 1);
        }
    }
    addSignal(start, 8);
}

// The name is one that is not there yet
void DbcEditor::addSignal(int start, int length)
{
    DbcMessage *msg = currentMessage();
    if (msg) {
        DbcSignal sig;
        sig.startBit = start;
        sig.length = length;
        QSet<QString> names;
        for (const DbcSignal &s: msg->sigs) {
            names.insert(s.name);
        }
        sig.name = "New_Signal";
        for (int i = 2;names.contains(sig.name);i++) {
            sig.name = QString("New_Signal_%1").arg(i);
        }
        msg->sigs.append(sig);
        setChanged(true);
        updateSignals();
        ui->sigTable->selectRow(msg->sigs.size() - 1);
    }
}

void DbcEditor::on_sigRemoveButton_clicked()
{
    if (currentSignal()) {
        mDbc.updateOther(*currentMessage(), currentSignal()->name, QString());
        currentMessage()->sigs.remove(ui->sigTable->currentRow());
        setChanged(true);
        updateSignals();
    }
}

// The frame with the values that were typed is sent, or the one that came last when none were
void DbcEditor::on_sigSendButton_clicked()
{
    DbcMessage *msg = currentMessage();
    if (msg) {
        QByteArray frame = mTxFrames.value(msg->rawId(), mFrames.value(msg->rawId()));
        emit canFrameTx(frame.leftJustified(qMin(msg->dlc, 8), 0, true), msg->id, msg->isExtended);
    }
}

// The open message is sent at its cycle time, or every 100 ms when it has none, until another one is opened
void DbcEditor::on_repeatButton_toggled(bool checked)
{
    DbcMessage *msg = currentMessage();
    Utility::setStyleProperty(ui->repeatButton, "primary", checked);

    if (checked && msg) {
        on_sigSendButton_clicked();
        mRepeatTimer.start(qMax(10, msg->cycleTime > 0 ? msg->cycleTime : 100));
    } else {
        mRepeatTimer.stop();
    }
}

void DbcEditor::on_msgTable_itemChanged(QTableWidgetItem *item)
{
    DbcMessage &msg = mDbc.messages[item->row()];
    QString text = item->text().trimmed();

    if (item->column() == MsgId) {
        bool ok = false;
        quint32 id = text.toUInt(&ok, 16);
        if (ok && id <= 0x1FFFFFFF) {
            setMessageId(item->row(), id, msg.isExtended);
        }
    } else if (item->column() == MsgName) {
        msg.name = identifier(text).isEmpty() ? msg.name : identifier(text);
    } else if (item->column() == MsgDlc) {
        msg.dlc = qBound(0, text.toInt(), 64);
    } else if (item->column() == MsgCycle) {
        msg.cycleTime = qMax(0, text.toInt());
    } else {
        msg.sender = identifier(text);
    }

    setChanged(true);
    updateMessageRow(item->row());
    updateSignals();
}

void DbcEditor::on_msgTable_currentCellChanged(int row, int column, int previousRow, int previousColumn)
{
    (void)column;
    (void)previousColumn;

    if (row != previousRow) {
        updateSignals();
    }
}

// A double click changes between a standard and an extended ID, when the ID fits in both
void DbcEditor::on_msgTable_cellDoubleClicked(int row, int column)
{
    const DbcMessage msg = mDbc.messages.at(row);
    if (column == MsgType && msg.id <= 0x7FF) {
        setMessageId(row, msg.id, !msg.isExtended);
        setChanged(true);
        updateSignals();
    }
}

// A click on a message takes the selection off its signals, so that the comment of the message is shown
void DbcEditor::on_msgTable_cellClicked(int row, int column)
{
    (void)row;
    (void)column;
    ui->sigTable->clearSelection();
    ui->sigTable->setCurrentItem(nullptr);
}

void DbcEditor::on_sigTable_itemChanged(QTableWidgetItem *item)
{
    static const QRegularExpression mux("^(M|m\\d+M?)?$");
    DbcMessage *msg = currentMessage();
    DbcSignal &sig = msg->sigs[item->row()];
    QString text = item->text().trimmed();

    // A value that is typed goes into the frame of the message that is sent, which does not change the file. That
    // frame stays as it is when frames of the message come in.
    if (item->column() == SigValue) {
        double value = number(text.section(' ', 0, 0), qQNaN());
        if (!qIsNaN(value)) {
            QByteArray frame = mTxFrames.value(msg->rawId(), mFrames.value(msg->rawId())).leftJustified(msg->dlc, 0);
            sig.setRaw(frame, sig.numberToRaw((value - sig.offset) / (sig.factor != 0.0 ? sig.factor : 1.0)));
            for (int i = 0;i < msg->sigs.size();i++) {
                // The multiplexor is set to the group of the signal, so that the value is the one that is sent
                if (sig.mux.startsWith('m') && msg->sigs.at(i).mux == "M") {
                    msg->sigs.at(i).setRaw(frame, QString(sig.mux).remove('m').remove('M').toLongLong());
                }
            }
            mTxFrames[msg->rawId()] = frame;
            mFrames[msg->rawId()] = frame;
        }
        for (int i = 0;i < msg->sigs.size();i++) {
            updateSignalRow(i);
        }
        return;
    }

    switch (item->column()) {
    case SigName: {
        // Not a name that another signal of the message has
        bool free = !identifier(text).isEmpty();
        for (const DbcSignal &s: msg->sigs) {
            free = free && (&s == &sig || s.name != identifier(text));
        }
        if (free) {
            mDbc.updateOther(*msg, sig.name, identifier(text));
            sig.name = identifier(text);
        }
    } break;
    case SigStart: sig.startBit = qBound(0, text.toInt(), 511); break;
    case SigBits: {
        bool isFloat = sig.isFloat();
        sig.length = qBound(1, text.toInt(), 64);
        if (isFloat) {
            sig.setFloat(true);
        }
    } break;
    case SigFactor: sig.factor = number(text, sig.factor); break;
    case SigOffset: sig.offset = number(text, sig.offset); break;
    case SigUnit: sig.unit = text; break;
    case SigMin: sig.min = number(text, sig.min); break;
    case SigMax: sig.max = number(text, sig.max); break;
    case SigMux: sig.mux = mux.match(text).hasMatch() ? text : QString(); break;
    case SigReceivers: sig.receivers = text.remove(' '); break;
    default: break;
    }

    setChanged(true);
    updateSignalRow(item->row());
    ui->sigTable->resizeColumnToContents(SigSign);
    updateDetails();
}

void DbcEditor::on_sigTable_currentCellChanged(int row, int column, int previousRow, int previousColumn)
{
    (void)column;
    (void)previousColumn;

    if (row != previousRow) {
        updateDetails();
    }
}

// A double click changes the byte order, or goes from unsigned to signed and, with 32 or 64 bits, to float
void DbcEditor::on_sigTable_cellDoubleClicked(int row, int column)
{
    DbcSignal &sig = currentMessage()->sigs[row];

    if (column == SigOrder) {
        sig.setBigEndian(!sig.bigEndian);
    } else if (column == SigSign) {
        sig.setFloat(sig.isSigned && !sig.isFloat());
        sig.isSigned = sig.isFloat() || !sig.isSigned;
    } else {
        return;
    }

    setChanged(true);
    updateSignalRow(row);
    ui->sigTable->resizeColumnToContents(column);
    updateDetails();
}

void DbcEditor::on_commentEdit_textChanged()
{
    if (DbcSignal *sig = currentSignal()) {
        sig->comment = ui->commentEdit->toPlainText();
    } else if (DbcMessage *msg = currentMessage()) {
        msg->comment = ui->commentEdit->toPlainText();
    }

    setChanged(true);
}

// Each line has a number and the name of that value
void DbcEditor::on_valuesEdit_textChanged()
{
    DbcSignal *sig = currentSignal();
    if (sig) {
        sig->values.clear();
        for (const QString &line: ui->valuesEdit->toPlainText().split('\n')) {
            bool ok = false;
            qint64 value = line.trimmed().section(' ', 0, 0).toLongLong(&ok);
            if (ok) {
                sig->values.append({value, line.trimmed().section(' ', 1).trimmed()});
            }
        }
        setChanged(true);
    }
}
