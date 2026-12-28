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

#ifndef LOGFILES_H
#define LOGFILES_H

#include <QTimer>
#include <QWidget>
#include <functional>

class QLabel;
class QPushButton;

// How many files a log has and how large they are, in the preferences, with buttons for exporting and removing them
class LogFiles : public QWidget
{
    Q_OBJECT

public:
    // Asks for a file and writes the log to it. Returns false when that failed, and message is what to tell the user, or
    // nothing when it was canceled.
    using Export = std::function<bool(QWidget *parent, QString *message)>;

    LogFiles(const QString &name, const std::function<QStringList()> &files, const QString &exportText,
             const Export &exportFiles, QWidget *parent = nullptr);

protected:
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private:
    const QString mName;
    const std::function<QStringList()> mFiles;
    const Export mExport;

    QLabel *mText;
    QPushButton *mExportButton;
    QPushButton *mClearButton;
    QLabel *mMessage;
    // Entries are added while the window is open
    QTimer mTimer;

    void refresh();
    void exportFiles();
    void clear();
    void showMessage(const QString &text, bool isError);
};

#endif // LOGFILES_H
