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

#include "logfiles.h"
#include "helplog.h"
#include "utility.h"
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>

LogFiles::LogFiles(const QString &name, const std::function<QStringList()> &files, const QString &exportText,
                   const Export &exportFiles, QWidget *parent) :
    QWidget(parent), mName(name), mFiles(files), mExport(exportFiles)
{
    mText = new QLabel;
    mExportButton = new QPushButton(exportText);
    mClearButton = new QPushButton(tr("Clear"));
    mMessage = new QLabel;
    mMessage->setProperty("hint", true);
    mMessage->setWordWrap(true);
    mMessage->setTextInteractionFlags(Qt::TextSelectableByMouse);
    mMessage->hide();

    auto row = new QHBoxLayout;
    row->addWidget(mText, 1);
    row->addWidget(mExportButton);
    row->addWidget(mClearButton);
    auto layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addLayout(row);
    layout->addWidget(mMessage);

    connect(mExportButton, &QPushButton::clicked, this, &LogFiles::exportFiles);
    connect(mClearButton, &QPushButton::clicked, this, &LogFiles::clear);

    connect(&mTimer, &QTimer::timeout, this, &LogFiles::refresh);
    mTimer.setInterval(2000);
}

void LogFiles::showEvent(QShowEvent *event)
{
    refresh();
    mTimer.start();
    QWidget::showEvent(event);
}

void LogFiles::hideEvent(QHideEvent *event)
{
    mTimer.stop();
    QWidget::hideEvent(event);
}

void LogFiles::refresh()
{
    const QStringList names = mFiles();
    const qint64 bytes = HelpLog::size(names);
    const QString size = bytes < 1000000 ? tr("%1 kB").arg((bytes + 999) / 1000) :
                                           tr("%1 MB").arg(QLocale().toString(bytes / 1.0e6, 'f', 1));
    mText->setText(tr("%1: ").arg(mName) + (names.isEmpty() ? tr("no files") :
                                            names.size() == 1 ? tr("1 file with %1").arg(size) :
                                                                tr("%1 files with %2").arg(names.size()).arg(size)));
    mExportButton->setEnabled(!names.isEmpty());
    mClearButton->setEnabled(!names.isEmpty());
}

void LogFiles::exportFiles()
{
    QString message;
    const bool ok = mExport(this, &message);
    showMessage(message, !ok);
}

void LogFiles::clear()
{
    QString text = tr("Remove these files from this computer?");
    int questions = 0, reports = 0;
    HelpLog::count(&questions, &reports);
    if (reports > 0 && !mFiles().filter(HelpLog::ending).isEmpty()) {
        text += "\n\n" + tr("What you wrote with Feedback in the help is in them.");
    }
    if (QMessageBox::question(this, tr("Clear %1").arg(mName), text) == QMessageBox::Yes) {
        // There can be another one since the question
        HelpLog::remove(mFiles());
        showMessage(QString(), false);
        refresh();
    }
}

void LogFiles::showMessage(const QString &text, bool isError)
{
    mMessage->setText(isError ? QString("<span style=\"color:%1\">%2</span>").arg(Utility::getAppHexColor("dangerText"),
                                                                                 text.toHtmlEscaped()) :
                                text.toHtmlEscaped());
    mMessage->setVisible(!text.isEmpty());
}
