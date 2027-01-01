/*
    Copyright 2022 Benjamin Vedder	benjamin@vedder.se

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

#include "pagevescpackage.h"
#include "ui_pagevescpackage.h"
#include "utility.h"
#include "widgets/spellcheck.h"
#include <QMessageBox>
#include <QMenu>
#include <QFileDialog>
#include <QProgressDialog>
#include <QDirIterator>
#include <QDirIterator>
#include <QScrollBar>


PageVescPackage::PageVescPackage(QWidget *parent) :
    QWidget(parent),
    ui(new Ui::PageVescPackage)
{
    ui->setupUi(this);
    mVesc = nullptr;
    layout()->setContentsMargins(0, 0, 0, 0);

    ui->chooseLoadButton->setIcon(Utility::getIcon("icons/Open Folder-96.png"));
    ui->chooseLispButton->setIcon(Utility::getIcon("icons/Open Folder-96.png"));
    ui->chooseOutputButton->setIcon(Utility::getIcon("icons/Open Folder-96.png"));
    ui->chooseQmlButton->setIcon(Utility::getIcon("icons/Open Folder-96.png"));
    ui->writeButton->setIcon(Utility::getIcon("icons/Download-96.png"));
    ui->loadRefreshButton->setIcon(Utility::getIcon("icons/Refresh-96.png"));
    ui->outputRefreshButton->setIcon(Utility::getIcon("icons/Refresh-96.png"));
    ui->saveButton->setIcon(Utility::getIcon("icons/Save-96.png"));
    ui->dlArchiveButton->setIcon(Utility::getIcon("icons/Download-96.png"));
    ui->refreshArchiveButton->setIcon(Utility::getIcon("icons/Refresh-96.png"));
    ui->installButton->setIcon(Utility::getIcon("icons/Download-96.png"));
    ui->uninstallButton->setIcon(Utility::getIcon("icons/Delete-96.png"));
    QFont mono = ui->descriptionEdit->font();
    mono.setFamily("Roboto Mono");
    ui->descriptionEdit->setFont(mono);

    QSettings set;
    ui->loadEdit->setText(set.value("pagevescpackage/lastpkgload", "").toString());
    ui->lispEdit->setText(set.value("pagevescpackage/lastlisp", "").toString());
    ui->qmlEdit->setText(set.value("pagevescpackage/lastqml", "").toString());
    ui->outputEdit->setText(set.value("pagevescpackage/lastoutput", "").toString());

    ui->descriptionEdit->document()->setHtml("Package Description");

    on_loadRefreshButton_clicked();
    on_outputRefreshButton_clicked();

    // The applications are as high as their items, at most two thirds of the height, and the libraries get the rest.
    // The sizes are weights; they stay above the smallest list size.
    ui->applicationList->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Maximum);
    ui->applicationBox->layout()->setSizeConstraint(QLayout::SetMaximumSize);
    ui->splitter->setSizes({2000, 1000});

    reloadArchive();

    mDescriptionUpdated = true;
    connect(ui->descriptionEdit, &QMarkdownTextEdit::textChanged, [this]() {
        mDescriptionUpdated = true;
    });
    connect(ui->outputEdit, &QLineEdit::textChanged, [this]() {
        mDescriptionUpdated = true;
    });

    mSpellCheck = new SpellCheck(ui->descriptionEdit, Spelling::Markdown);
    connect(mSpellCheck, &SpellCheck::markersChanged, this, [this]() {
        ui->descriptionEdit->setExtraSelections(mSpellCheck->markers());
    });
    ui->descriptionEdit->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(ui->descriptionEdit, &QWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        QMenu *menu = ui->descriptionEdit->createStandardContextMenu(pos);
        if (Spelling::mode() != Spelling::NoCheck) {
            mSpellCheck->addToMenu(menu, pos);
        }
        menu->exec(ui->descriptionEdit->viewport()->mapToGlobal(pos));
        delete menu;
    });

    connect(ui->tabWidget, &QTabWidget::currentChanged, [this](int index) {
        ui->installButton->setVisible(index == 0);
    });

    mPreviewTimer = new QTimer(this);
    mPreviewTimer->start(500);
    connect(mPreviewTimer, &QTimer::timeout, [this]() {
        if (mDescriptionUpdated) {
            mDescriptionUpdated = false;
            auto posOld = ui->descriptionBrowser->verticalScrollBar()->value();
            mPreview.description_md = ui->descriptionEdit->document()->toPlainText();
            mPreview.addImages(imageDir(), true);
            showDescription(ui->descriptionBrowser, mPreview);
            ui->descriptionBrowser->verticalScrollBar()->setValue(posOld);
        }
    });
}

PageVescPackage::~PageVescPackage()
{
    saveStateToSettings();
    delete ui;
}

void PageVescPackage::saveStateToSettings()
{
    QSettings set;
    set.setValue("pagevescpackage/lastpkgload", ui->loadEdit->text());
    set.setValue("pagevescpackage/lastlisp", ui->lispEdit->text());
    set.setValue("pagevescpackage/lastqml", ui->qmlEdit->text());
    set.setValue("pagevescpackage/lastoutput", ui->outputEdit->text());
}

VescInterface *PageVescPackage::vesc() const
{
    return mVesc;
}

void PageVescPackage::setVesc(VescInterface *vesc)
{
    mVesc = vesc;
    mLoader.setVesc(vesc);

    if (mVesc) {
        connect(mVesc, &VescInterface::portConnectedChanged, [this]() {
            if (!mVesc->isPortConnected()) {
                reloadArchive();
            }
        });

        connect(mVesc, &VescInterface::customConfigLoadDone, [this]() {
            reloadArchive();
        });
    }
}

void PageVescPackage::reloadParams()
{

}

void PageVescPackage::on_chooseLoadButton_clicked()
{
    QString filename = QFileDialog::getOpenFileName(this,
                                                    tr("Choose Package File"), ui->loadEdit->text(),
                                                    tr("VESC Package Files (*.vescpkg)"));
    if (!filename.isNull()) {
        ui->loadEdit->setText(filename);
        on_loadRefreshButton_clicked();
    }
}

void PageVescPackage::on_chooseLispButton_clicked()
{
    QString filename = QFileDialog::getOpenFileName(this,
                                                    tr("Choose LispBM File"), ui->lispEdit->text(),
                                                    tr("LispBM files (*.lbm *.lisp)"));
    if (!filename.isNull()) {
        ui->lispEdit->setText(filename);
    }
}

void PageVescPackage::on_chooseQmlButton_clicked()
{
    // The UI is either a single QML file or a directory with main.qml
    QMenu menu(this);
    auto fileAction = menu.addAction(tr("Choose Qml File..."));
    auto dirAction = menu.addAction(tr("Choose Directory with main.qml..."));
    auto action = menu.exec(ui->chooseQmlButton->mapToGlobal(
                                QPoint(0, ui->chooseQmlButton->height())));

    QString path;
    if (action == fileAction) {
        path = QFileDialog::getOpenFileName(this,
                                            tr("Choose Qml File"), ui->qmlEdit->text(),
                                            tr("Qml files (*.qml)"));
    } else if (action == dirAction) {
        path = QFileDialog::getExistingDirectory(this,
                                                 tr("Choose Directory with main.qml"),
                                                 ui->qmlEdit->text());
    }

    if (!path.isEmpty()) {
        ui->qmlEdit->setText(path);
    }
}

void PageVescPackage::on_chooseOutputButton_clicked()
{
    QString filename = QFileDialog::getSaveFileName(this,
                                                    tr("Choose Package Output File"), ui->outputEdit->text(),
                                                    tr("VESC Package Files (*.vescpkg)"));

    if (!filename.isNull()) {
        if (!filename.endsWith(".vescpkg", Qt::CaseInsensitive)) {
            filename += ".vescpkg";
        }

        if (QFile::exists(filename)) {
            if (ui->descriptionEdit->toPlainText().size() > 10) {
                QMessageBox::StandardButton reply =
                        QMessageBox::warning(this,
                                             tr("Replace Content"),
                                             tr("Opening an existing package will replace the content "
                                                "in the editor. Do you want to continue?"),
                                             QMessageBox::Ok | QMessageBox::Cancel);

                if (reply == QMessageBox::Ok) {
                    ui->outputEdit->setText(filename);
                    on_outputRefreshButton_clicked();
                }
            } else {
                ui->outputEdit->setText(filename);
                on_outputRefreshButton_clicked();
            }
        } else {
            ui->outputEdit->setText(filename);
            on_saveButton_clicked();
        }
    }
}

void PageVescPackage::on_saveButton_clicked()
{
    if (!mVesc) {
        return;
    }

    if (ui->outputEdit->text().isEmpty()) {
        on_chooseOutputButton_clicked();
    }

    VescPackage pkg;

    if (ui->lispBox->isChecked()) {
        QFile f(ui->lispEdit->text());
        if (!f.open(QIODevice::ReadOnly)) {
            mVesc->emitMessageDialog(tr("Save Package"),
                                     tr("Could not open LispBM file for reading."),
                                     false, false);
            return;
        }

        QFileInfo fi(f);
        QSettings set;
        pkg.lispData = mLoader.lispPackImports(
            f.readAll(), fi.canonicalPath(), set.value("reduceLisp", false).toBool());
        f.close();

        if (pkg.lispData.isEmpty()) {
            return;
        }
    }

    if (ui->qmlBox->isChecked()) {
        QString error;
        if (!CodeLoader::readPackageQml(ui->qmlEdit->text(), pkg, &error)) {
            mVesc->emitMessageDialog(tr("Save Package"), error, false, false);
            return;
        }

        pkg.qmlIsFullscreen = ui->qmlFullscreenBox->isChecked();
    }

    pkg.name = ui->nameEdit->text();
    pkg.description_md = ui->descriptionEdit->document()->toPlainText();
    pkg.images = mPreview.images;
    pkg.addImages(imageDir());

    QFile file(ui->outputEdit->text());

    if (!file.open(QIODevice::WriteOnly)) {
        mVesc->emitMessageDialog(tr("Save Package"),
                                 tr("Could not open %1 for writing.").arg(ui->outputEdit->text()),
                                 false, false);
        return;
    }

    file.write(mLoader.packVescPackage(pkg));
    file.close();

    mVesc->emitStatusMessage(tr("Package Saved"), true);
}

void PageVescPackage::on_loadRefreshButton_clicked()
{
    QFile f(ui->loadEdit->text());
    if (!f.open(QIODevice::ReadOnly)) {
        return;
    }

    auto pkg = mLoader.unpackVescPackage(f.readAll());

    if (!pkg.loadOk && mVesc) {
        mVesc->emitMessageDialog(tr("Open Package"), tr("Package is not valid."), false);
        return;
    }

    showDescription(ui->loadBrowser, pkg);
}

void PageVescPackage::on_writeButton_clicked()
{
    if (!mVesc) {
        return;
    }

    if (!mVesc->isPortConnected()) {
        mVesc->emitMessageDialog(tr("Write Package"), tr("Not Connected"), false);
        return;
    }

    QProgressDialog dialog(tr("Writing..."), tr("Cancel"), 0, 0, this);
    dialog.setWindowModality(Qt::WindowModal);
    dialog.setAutoReset(false);
    dialog.show();

    QTimer closeStopTimer;
    closeStopTimer.start(100);
    auto conn1 = connect(&closeStopTimer, &QTimer::timeout, [&dialog, this]() {
        if (dialog.wasCanceled()) {
            mLoader.abortDownloadUpload();
        } else if (!dialog.isVisible()) {
            dialog.show();
        }
    });

    auto conn2 = connect(&mLoader, &CodeLoader::pkgInstallProgress,
                         [&dialog](qint64 bytes, qint64 bytesTotal) {
                             if (!dialog.wasCanceled()) {
                                 dialog.setMaximum(bytesTotal);
                                 dialog.setValue(bytes);
                             }
                         });

    auto pkg = mLoader.unpackVescPackageFromPath(ui->loadEdit->text());

    if (!pkg.loadOk) {
        disconnect(conn1);
        disconnect(conn2);
        return;
    }

    if (mLoader.shouldShowPackage(pkg)) {
        mLoader.installVescPackage(pkg);
    } else {
        QMessageBox::StandardButton reply =
            QMessageBox::warning(this,
                                 tr("Incompatible Package"),
                                 tr("The selected package reports that it is not compatible with "
                                    "the connected device. Do you want to install it anyway?"),
                                 QMessageBox::Yes | QMessageBox::Cancel);

        if (reply == QMessageBox::Yes) {
            mLoader.installVescPackage(pkg);
        }
    }

    disconnect(conn1);
    disconnect(conn2);
}

void PageVescPackage::on_outputRefreshButton_clicked()
{
    QFile f(ui->outputEdit->text());
    if (!f.open(QIODevice::ReadOnly)) {
        return;
    }

    auto pkg = mLoader.unpackVescPackage(f.readAll());

    if (!pkg.loadOk) {
        if (mVesc) {
            mVesc->emitMessageDialog(tr("Open Package"), tr("Package is not valid."), false);
        }
        return;
    }

    if (!pkg.description_md.isEmpty()) {
        ui->descriptionEdit->document()->setPlainText(pkg.description_md);
    } else {
        QString line1 = QTextStream(&pkg.description).readLine();
        if (line1.contains("<!DOCTYPE HTML PUBLIC", Qt::CaseInsensitive)) {
            ui->descriptionEdit->document()->setHtml(pkg.description);
            QString md = ui->descriptionEdit->document()->toMarkdown();
            ui->descriptionEdit->document()->setPlainText(md);
        } else {
            ui->descriptionEdit->document()->setPlainText(pkg.description);
        }
    }

    mPreview.images = pkg.images;
    mDescriptionUpdated = true;

    ui->nameEdit->setText(pkg.name);
}

void PageVescPackage::on_dlArchiveButton_clicked()
{
    ui->dlArchiveButton->setEnabled(false);
    ui->displayDl->setText("Preparing download...");

    auto conn = connect(&mLoader, &CodeLoader::downloadProgress, [this](qint64 bytesReceived, qint64 bytesTotal) {
        ui->displayDl->setText("Downloading...");
        ui->displayDl->setValue(100.0 * (double)bytesReceived / (double)bytesTotal);
    });

    bool ok = mLoader.downloadPackageArchive();
    disconnect(conn);

    if (ok) {
        ui->displayDl->setText("Download Finished");
        mVesc->emitStatusMessage("Downloads OK", true);
    } else {
        ui->displayDl->setText("Download Failed");
        mVesc->emitStatusMessage("Downloads Failed", false);
    }

    ui->dlArchiveButton->setEnabled(true);

    reloadArchive();
}

void PageVescPackage::on_refreshArchiveButton_clicked()
{
    const bool ok = CodeLoader::loadPackageArchiveResource();

    // Stay at the package that is shown, and at the place in its text
    const QString name = mCurrentPkg.loadOk ? mCurrentPkg.name : QString();
    const int pos = ui->storeBrowser->verticalScrollBar()->value();
    reloadArchive();
    for (auto list: {ui->applicationList, ui->libraryList}) {
        for (auto item: list->findItems(name, Qt::MatchExactly | Qt::MatchCaseSensitive)) {
            list->setCurrentItem(item);
            ui->storeBrowser->verticalScrollBar()->setValue(pos);
        }
    }

    if (mVesc) {
        mVesc->emitStatusMessage(ok ? tr("Package archive loaded") : tr("Could not load the package archive"), ok);
    }
}

void PageVescPackage::on_uninstallButton_clicked()
{
    if (!mVesc) {
        return;
    }

    if (!mVesc->isPortConnected()) {
        mVesc->emitMessageDialog(tr("Uninstall Package"), tr("Not Connected"), false);
        return;
    }

    QProgressDialog dialog(tr("Erasing..."), QString(), 0, 0, this);
    dialog.setWindowModality(Qt::WindowModal);
    dialog.show();

    bool ok = mLoader.qmlErase(16);
    ok = mLoader.lispErase(16) && ok;

    Utility::sleepWithEventLoop(500);
    mVesc->reloadFirmware();

    if (ok) {
        mVesc->emitMessageDialog(tr("Uninstall Package"),
                                 tr("Uninstallation Done!"),
                                 true);
    }
}

void PageVescPackage::on_installButton_clicked()
{
    if (!mVesc) {
        return;
    }

    if (!mVesc->isPortConnected()) {
        mVesc->emitMessageDialog(tr("Install Package"), tr("Not Connected"), false);
        return;
    }

    if (mCurrentPkg.loadOk) {
        QProgressDialog dialog(tr("Writing..."), tr("Cancel"), 0, 0, this);
        dialog.setWindowModality(Qt::WindowModal);
        dialog.setAutoReset(false);
        dialog.show();

        QTimer closeStopTimer;
        closeStopTimer.start(100);
        auto conn1 = connect(&closeStopTimer, &QTimer::timeout, [&dialog, this]() {
            if (dialog.wasCanceled()) {
                mLoader.abortDownloadUpload();
            } else if (!dialog.isVisible()) {
                dialog.show();
            }
        });

        auto conn2 = connect(&mLoader, &CodeLoader::pkgInstallProgress,
                             [&dialog](qint64 bytes, qint64 bytesTotal) {
                                 if (!dialog.wasCanceled()) {
                                     dialog.setMaximum(bytesTotal);
                                     dialog.setValue(bytes);
                                 }
                             });

        bool res = mLoader.installVescPackage(mCurrentPkg);

        disconnect(conn1);
        disconnect(conn2);

        // Not hide(), as the minimum duration timer would show the dialog again on top of the message
        bool canceled = dialog.wasCanceled();
        dialog.reset();

        if (res) {
            mVesc->emitMessageDialog(tr("Install Package"),
                                     tr("Installation Done!"),
                                     true);
        } else {
            if (!canceled) {
                mVesc->emitMessageDialog(tr("Install Package"),
                                     tr("Installation Failed"),
                                     false);
            }
        }
    } else {
        mVesc->emitMessageDialog(tr("Install Package"),
                                 tr("No package selected."),
                                 false, false);
    }
}

void PageVescPackage::reloadArchive()
{
    auto pList = mLoader.reloadPackageArchive();

    ui->applicationList->clear();
    ui->libraryList->clear();

    QString filter = ui->filterEdit->text();

    foreach (auto p, pList) {
        auto pVal = p.value<VescPackage>();

        if (pVal.isLibrary) {
            if (filter.isEmpty() || pVal.name.contains(filter, Qt::CaseInsensitive)) {
                QListWidgetItem *item = new QListWidgetItem;
                item->setText(pVal.name);
                item->setData(Qt::UserRole, p);
                ui->libraryList->insertItem(ui->libraryList->count(), item);
            }
        } else {
            if (filter.isEmpty() || pVal.name.contains(filter, Qt::CaseInsensitive)) {
                if (mLoader.shouldShowPackage(pVal)) {
                    QListWidgetItem *item = new QListWidgetItem;
                    item->setText(pVal.name);
                    item->setData(Qt::UserRole, p);
                    ui->applicationList->insertItem(ui->applicationList->count(), item);
                }
            }
        }
    }

    mCurrentPkg.loadOk = false;
    ui->storeBrowser->clear();
}

void PageVescPackage::showDescription(VTextBrowser *browser, VescPackage pkg)
{
    const int width = browser->contentsRect().width() - browser->verticalScrollBar()->sizeHint().width() -
            2 * qRound(browser->document()->documentMargin());
    browser->setHtml(Utility::prepareDescription(browser->document(), pkg, width, browser->devicePixelRatioF(), false));
}

QString PageVescPackage::imageDir() const
{
    return QFileInfo(ui->outputEdit->text()).absolutePath();
}

void PageVescPackage::packageSelected(VescPackage pkg)
{
    mCurrentPkg = pkg;

    showDescription(ui->storeBrowser, pkg);

    ui->installButton->setEnabled(!pkg.isLibrary);
    if (ui->installButton->isEnabled()) {
        ui->installButton->setToolTip(tr("Uninstall current package and install the selected package to the connected device"));
    } else {
        ui->installButton->setToolTip("This is a library, so it is not supposed to be installed. You can use "
                                      "it from your own LispBM scripts without installing it.");
    }
}

void PageVescPackage::on_applicationList_currentItemChanged(QListWidgetItem *current, QListWidgetItem *previous)
{
    (void)previous;
    if (current != nullptr) {
        packageSelected(current->data(Qt::UserRole).value<VescPackage>());
        ui->libraryList->setCurrentItem(nullptr);
    }
}

void PageVescPackage::on_libraryList_currentItemChanged(QListWidgetItem *current, QListWidgetItem *previous)
{
    (void)previous;
    if (current != nullptr) {
        packageSelected(current->data(Qt::UserRole).value<VescPackage>());
        ui->applicationList->setCurrentItem(nullptr);
    }
}

void PageVescPackage::on_filterEdit_textChanged(const QString &arg1)
{
    (void)arg1;
    reloadArchive();
}

