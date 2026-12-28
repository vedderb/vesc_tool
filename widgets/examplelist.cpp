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

#include "examplelist.h"
#include "utility.h"

#include <QFileInfo>
#include <QKeyEvent>

ExampleList::ExampleList(QWidget *parent) : QListWidget(parent)
{
    connect(this, &QListWidget::itemDoubleClicked, this, &ExampleList::openCurrent);
}

void ExampleList::load(const QString &root)
{
    mRoot = root;
    if (!QFileInfo(mRoot + "/" + mFolder).isDir()) {
        mFolder.clear();
    }
    updateList();
}

void ExampleList::setFilter(const QString &filter)
{
    mFilter = filter;
    updateList();
}

void ExampleList::openCurrent()
{
    if (auto item = currentItem()) {
        const auto entry = item->data(Qt::UserRole).toMap();
        if (entry.value("isDir").toBool()) {
            openFolder(entry.value("path").toString());
        } else {
            emit fileOpened(mRoot + "/" + entry.value("path").toString());
        }
    }
}

void ExampleList::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
        openCurrent();
    } else if (event->key() == Qt::Key_Backspace && mFilter.isEmpty() && !mFolder.isEmpty()) {
        openFolder(item(0)->data(Qt::UserRole).toMap().value("path").toString());
    } else {
        QListWidget::keyPressEvent(event);
    }
}

void ExampleList::openFolder(const QString &folder)
{
    const QString before = mFolder;
    mFolder = folder;
    updateList();

    // The folder that was left, or the first entry after the one that goes up
    const int first = folder.isEmpty() ? 0 : 1;
    setCurrentRow(first);
    for (int i = first;i < count();i++) {
        if (item(i)->data(Qt::UserRole).toMap().value("path") == before) {
            setCurrentRow(i);
        }
    }
}

void ExampleList::updateList()
{
    clear();
    if (!QFileInfo::exists(mRoot)) {
        auto item = new QListWidgetItem(tr("Help > Update Documentation downloads the examples"), this);
        item->setFlags(Qt::NoItemFlags);
        return;
    }
    for (const auto &v: Utility::listExamples(mRoot, mFolder, mFilter)) {
        const auto entry = v.toMap();
        auto item = new QListWidgetItem(entry.value("name").toString(), this);
        item->setData(Qt::UserRole, entry);
        item->setIcon(Utility::getIcon(entry.value("isDir").toBool() ? "icons/Open Folder-96.png" :
                                                                       "icons/ic_insert_drive_file_black_48dp.png"));
    }
}
