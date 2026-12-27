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

#include "cachemanager.h"
#include <QVBoxLayout>
#include <QDialogButtonBox>
#include <QPushButton>
#include <QHeaderView>
#include <QMessageBox>
#include <QStandardPaths>
#include <QFileInfo>
#include <QLocale>
#include <QDesktopServices>
#include <QUrl>

CacheManager::CacheManager(VescInterface *vesc, QWidget *parent) : QDialog(parent), mVesc(vesc)
{
    setWindowTitle(tr("Cached Files"));
    resize(900, 450);

    mTree = new QTreeWidget;
    mTree->setHeaderLabels({tr("Content"), tr("Size"), tr("Updated"), tr("Location")});
    mTree->setRootIsDecorated(false);
    mTree->setSelectionMode(QAbstractItemView::ExtendedSelection);
    mTree->header()->setSectionResizeMode(QHeaderView::ResizeToContents);
    mTotal = new QLabel;

    auto buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    auto del = buttons->addButton(tr("Delete Selected"), QDialogButtonBox::ActionRole);
    auto clear = buttons->addButton(tr("Clear All"), QDialogButtonBox::ActionRole);
    auto open = buttons->addButton(tr("Open in File Browser"), QDialogButtonBox::ActionRole);
    del->setEnabled(false);

    auto layout = new QVBoxLayout(this);
    layout->addWidget(mTree);
    layout->addWidget(mTotal);
    layout->addWidget(buttons);

    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(mTree, &QTreeWidget::itemSelectionChanged, this, [this, del]() {
        del->setEnabled(!mTree->selectedItems().isEmpty());
        updateTotal();
    });
    connect(open, &QPushButton::clicked, this, [this]() {
        QString path = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
        if (auto item = mTree->currentItem(); item && item->isSelected()) {
            QFileInfo fi(item->data(0, Qt::UserRole).toString());
            path = fi.isDir() ? fi.absoluteFilePath() : fi.absolutePath();
        }
        QDesktopServices::openUrl(QUrl::fromLocalFile(path));
    });
    connect(del, &QPushButton::clicked, this, [this]() { remove(mTree->selectedItems()); });
    connect(clear, &QPushButton::clicked, this, [this]() {
        QList<QTreeWidgetItem*> all;
        for (int i = 0; i < mTree->topLevelItemCount(); i++) {
            all.append(mTree->topLevelItem(i));
        }
        remove(all);
    });

    refresh();
}

void CacheManager::refresh()
{
    mTree->clear();

    for (const auto &v: mVesc->cachedFiles()) {
        auto f = v.toMap();
        auto item = new QTreeWidgetItem(mTree, {f["description"].toString(), f["sizeText"].toString(),
                                                f["updated"].toString(), f["location"].toString()});
        item->setTextAlignment(1, Qt::AlignRight | Qt::AlignVCenter);
        item->setData(0, Qt::UserRole, f["path"]);
        item->setData(1, Qt::UserRole, f["size"]);
    }

    updateTotal();
}

void CacheManager::updateTotal()
{
    qint64 total = 0;
    qint64 selected = 0;
    for (int i = 0; i < mTree->topLevelItemCount(); i++) {
        auto item = mTree->topLevelItem(i);
        qint64 size = item->data(1, Qt::UserRole).toLongLong();
        total += size;
        if (item->isSelected()) {
            selected += size;
        }
    }

    QString text = tr("Total: %1").arg(QLocale().formattedDataSize(total));
    if (!mTree->selectedItems().isEmpty()) {
        text += tr(", selected: %1").arg(QLocale().formattedDataSize(selected));
    }
    mTotal->setText(text);
}

void CacheManager::remove(const QList<QTreeWidgetItem*> &items)
{
    if (items.isEmpty()) {
        return;
    }

    QStringList names;
    bool downloadedAgain = false;
    bool builtIn = false;
    for (auto item: items) {
        names.append(item->text(0));
        QString file = QFileInfo(item->data(0, Qt::UserRole).toString()).fileName();
        if (file == "documentation" || file == "knowledge_base") {
            builtIn = true;
        } else if (file != "lispbm_doc") { // Nothing uses the one of earlier versions
            downloadedAgain = true;
        }
    }

    QString text = tr("Delete the following?") + "\n\n" + names.join("\n");
    if (builtIn) {
        text += "\n\n" + tr("The documentation and FAQ that came with VESC Tool will be used until the next Update Documentation.");
    }
    if (downloadedAgain) {
        text += "\n\n" + (builtIn ? tr("The rest will be downloaded again when needed.") :
                                    tr("They will be downloaded again when needed."));
    }

    if (QMessageBox::question(this, tr("Delete Cached Files"), text) != QMessageBox::Yes) {
        return;
    }

    for (auto item: items) {
        if (!mVesc->removeCachedFile(item->data(0, Qt::UserRole).toString())) {
            QMessageBox::warning(this, tr("Delete Cached Files"), tr("Could not delete %1").arg(item->text(3)));
        }
    }

    refresh();
}
