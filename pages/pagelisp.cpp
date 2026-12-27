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

#include <QActionGroup>
#include <QDateTime>
#include <QMenu>
#include <QMessageBox>
#include <QProgressDialog>
#include <QShortcut>
#include "pagelisp.h"
#include "ctolisp.h"
#include <QLispCompleter>
#include "ui_pagelisp.h"
#include "utility.h"
#include "virtualdisplay.h"
#include "widgets/helpdialog.h"
#include "widgets/helppanel.h"
#include "widgets/lispprogramdialog.h"
#include "lisptools/lispcheck.h"
#include "lisptools/lispparser.h"
#include "lisptools/lispserver.h"
#include <QTextDocument>
#include <climits>

PageLisp::PageLisp(QWidget *parent) :
    QWidget(parent),
    ui(new Ui::PageLisp)
{
    ui->setupUi(this);
    mVesc = nullptr;
    mUnsavedCode = new UnsavedCode(this);

    Utility::setPlotColors(ui->bindingPlot);

    QPushButton *plusButton = new QPushButton();
    plusButton->setIcon(Utility::getIcon("icons/Plus Math-96.png"));
    ui->runButton->setIcon(Utility::getIcon("icons/Circled Play-96.png"));
    ui->stopButton->setIcon(Utility::getIcon("icons/Shutdown-96.png"));
    ui->infoButton->setIcon(Utility::getIcon("icons/About-96.png"));
    ui->checkButton->setIcon(Utility::getIcon("icons/Checklist-96.png"));
    ui->helpButton->setIcon(Utility::getIcon("icons/Help-96.png"));
    ui->docButton->setIcon(Utility::getIcon("icons/Document-96.png"));
    ui->assistantButton->setIcon(Utility::getIcon("icons/Wizard-96.png"));
    ui->clearConsoleButton->setIcon(Utility::getIcon("icons/Delete-96.png"));
    ui->openRecentButton->setIcon(Utility::getIcon("icons/Open Folder-96.png"));
    ui->removeSelectedButton->setIcon(Utility::getIcon("icons/Delete-96.png"));
    ui->clearRecentButton->setIcon(Utility::getIcon("icons/Delete-96.png"));
    ui->openExampleButton->setIcon(Utility::getIcon("icons/Open Folder-96.png"));
    ui->readExistingButton->setIcon(Utility::getIcon("icons/Upload-96.png"));
    ui->eraseButton->setIcon(Utility::getIcon("icons/Delete-96.png"));
    ui->replHelpButton->setIcon(Utility::getIcon("icons/Help-96.png"));
    ui->streamButton->setIcon(Utility::getIcon("icons/Download-96.png"));
    ui->recentFilterClearButton->setIcon(Utility::getIcon("icons/Cancel-96.png"));
    ui->exampleFilterClearButton->setIcon(Utility::getIcon("icons/Cancel-96.png"));
    ui->rescaleButton->setIcon(Utility::getIcon("icons/size_off.png"));

    QIcon mycon = Utility::getIcon( "icons/expand_off.png");
    mycon.addPixmap(Utility::getIcon("icons/expand_on.png"), QIcon::Normal, QIcon::On);
    mycon.addPixmap(Utility::getIcon("icons/expand_off.png"), QIcon::Normal, QIcon::Off);
    ui->zoomHButton->setIcon(mycon);

    mycon = Utility::getIcon( "icons/expand_v_off.png");
    mycon.addPixmap(Utility::getIcon("icons/expand_v_on.png"), QIcon::Normal, QIcon::On);
    mycon.addPixmap(Utility::getIcon("icons/expand_v_off.png"), QIcon::Normal, QIcon::Off);
    ui->zoomVButton->setIcon(mycon);

    mycon = Utility::getIcon( "icons/size_off.png");
    mycon.addPixmap(Utility::getIcon("icons/size_on.png"), QIcon::Normal, QIcon::On);
    mycon.addPixmap(Utility::getIcon("icons/size_off.png"), QIcon::Normal, QIcon::Off);
    ui->autoscaleButton->setIcon(mycon);

    plusButton->setFlat(true);
    plusButton->setText("New Tab");
    ui->fileTabs->setCornerWidget(ScriptEditor::fileButtons(ui->fileTabs, plusButton));
    ui->tabWidget->setCornerWidget(ui->clearConsoleButton);
    connect(ui->tabWidget, &QTabWidget::currentChanged, [this]() {
        ui->clearConsoleButton->setVisible(ui->tabWidget->currentWidget() == ui->tab);
    });
    connect(plusButton, &QPushButton::clicked, [this]() {
        createEditorTab("", "");
    });

    ui->simulateBox->setVisible(LispTrial::isAvailable());
    mLispServer = new LispServerPort(this);
    mSimulation = new LispTrial(this);
    connect(mSimulation, &LispTrial::printed, this, [this](QString text) {
        // A device sends its lines without the end too
        ui->debugEdit->queueConsoleText((text.endsWith('\n') ? text.chopped(1) : text) + "\n");
    });
    connect(mSimulation, &LispTrial::finished, this, &PageLisp::showSimulated);

    createUploadMenu();
    connect(ui->simulateBox, &QCheckBox::toggled, this, &PageLisp::updateReplPrompt);

    mRecentFiles = recentFiles();
    QSettings set;
    {
        int size = set.beginReadArray("pagelisp/recentopenfiles");
        for (int i = 0; i < size; ++i) {
            set.setArrayIndex(i);
            QString path = set.value("path").toString();
            QFileInfo f(path);
            if (f.exists()) {
                QFile file(path);
                if (file.open(QIODevice::ReadOnly)) {
                    createEditorTab(path, file.readAll());
                }
            }
        }
        set.endArray();
    }

    if (ui->fileTabs->count() == 0) {
        createEditorTab("", "");
    }

    ui->fileTabs->setCurrentIndex(0);
    updateRecentList();

    // Load examples
    foreach (auto &fi, QDir("://res/LispBM/Examples/").entryInfoList(QDir::NoFilter, QDir::Name)) {
        QListWidgetItem *item = new QListWidgetItem;
        item->setText(fi.fileName());
        item->setData(Qt::UserRole, fi.filePath());
        ui->exampleList->addItem(item);
    }

    // The side panel scrolls only up and down: it keeps the width of its content
    ui->sideScroll->setMinimumWidth(ui->layoutWidget2->minimumSizeHint().width() +
                                    ui->sideScroll->verticalScrollBar()->sizeHint().width());
    ui->splitter->setSizes(QList<int>({1000, 300}));
    ui->splitter_2->setSizes(QList<int>({1000, 500}));

    // The REPL has the suggestions and the documentation of the file that is open
    auto completer = [this]() {
        auto e = qobject_cast<ScriptEditor*>(ui->fileTabs->currentWidget());
        return e ? qobject_cast<QLispCompleter*>(e->codeEditor()->completer()) : nullptr;
    };
    connect(ui->replEdit, &QLineEdit::textEdited, this, [this, completer]() {
        if (auto c = completer()) {
            c->completeLine(ui->replEdit);
        }
    });
    auto docShortcut = new QShortcut(QKeySequence(Qt::Key_F1), ui->replEdit);
    docShortcut->setContext(Qt::WidgetShortcut);
    connect(docShortcut, &QShortcut::activated, this, [this, completer]() {
        if (auto c = completer()) {
            c->showDocAtCursor(ui->replEdit);
        }
    });

#ifdef HAS_LISP_ASSISTANT
    // The assistant is between the editor and the side panel, and gets room when it is shown
    mAssistant = new LispAssistant(this);
    mAssistant->setEditorGetter([this]() {
        return qobject_cast<ScriptEditor*>(ui->fileTabs->currentWidget());
    });
    connect(mAssistant, &LispAssistant::openInNewTab, this, [this](QString code) {
        createEditorTab("", code);
        if (auto e = qobject_cast<ScriptEditor*>(ui->fileTabs->currentWidget())) {
            e->codeEditor()->autoIndentLines(0, INT_MAX);
        }
    });
    ui->splitter->insertWidget(1, mAssistant);
    ui->splitter->setCollapsible(1, false);
    mAssistant->setMinimumWidth(290);
    connect(ui->assistantButton, &QPushButton::toggled, this, [this](bool checked) {
        mAssistant->setVisible(checked);
        auto sizes = ui->splitter->sizes();
        if (checked && sizes.size() == 3 && sizes.at(1) < 300) {
            int width = qMin(450, sizes.at(0) / 2);
            ui->splitter->setSizes(QList<int>({sizes.at(0) - width, width, sizes.at(2)}));
        }
    });
    connect(mAssistant, &LispAssistant::closeClicked, this, [this]() {
        ui->assistantButton->setChecked(false);
    });
    mAssistant->setVisible(false);
#else
    ui->assistantButton->setVisible(false);
#endif

    // The experiment plot gets at least half of the height when its tab is opened
    connect(ui->tabWidget, &QTabWidget::currentChanged, [this]() {
        QList<int> sizes = ui->splitter_2->sizes();
        if (ui->tabWidget->currentWidget() == ui->tab_5 && sizes.at(1) < sizes.at(0)) {
            int half = (sizes.at(0) + sizes.at(1)) / 2;
            ui->splitter_2->setSizes(QList<int>({half, half}));
        }
    });

    ui->bindingTable->horizontalHeaderItem(1)->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
    ui->bindingTable->setColumnWidth(0, 200);

    mPollTimer.start(1000 / ui->pollRateBox->value());
    connect(&mPollTimer, &QTimer::timeout, [this]() {
        ui->debugEdit->setConsoleMaxBlocks(QSettings().value("scripting/replMaxLines", 5000).toInt());
        if (!ui->pollOffButton->isChecked()) {
            if (mVesc) {
                mVesc->commands()->lispGetStats(ui->pollAllButton->isChecked());
            }
        }
    });

    connect(ui->pollRateBox, QOverload<int>::of(&QSpinBox::valueChanged), [this](int val) {
        mPollTimer.setInterval(1000 / val);
    });

    auto updateZoom = [this]() {
        Qt::Orientations plotOrientations = Qt::Orientations(
                    ((ui->zoomHButton->isChecked() ? Qt::Horizontal : 0) |
                     (ui->zoomVButton->isChecked() ? Qt::Vertical : 0)));

        ui->bindingPlot->axisRect()->setRangeZoom(plotOrientations);
    };

    connect(ui->zoomHButton, &QPushButton::clicked, updateZoom);
    connect(ui->zoomVButton, &QPushButton::clicked, updateZoom);
    updateZoom();

    ui->bindingPlot->setInteractions(QCP::iRangeDrag | QCP::iRangeZoom);
    Utility::setPlotLegendRow(ui->bindingPlot);
    ui->bindingPlot->xAxis->setLabel("Age (s)");
    ui->bindingPlot->yAxis->setLabel("Value");
    ui->bindingPlot->xAxis->setRangeReversed(true);
}

PageLisp::~PageLisp()
{
    saveStateToSettings();
    delete ui;
}

QStringList PageLisp::recentFiles()
{
    QStringList res;
    QSettings set;
    int size = set.beginReadArray("pagelisp/recentfiles");
    for (int i = 0; i < size; ++i) {
        set.setArrayIndex(i);
        QString path = set.value("path").toString();
        if (QFileInfo::exists(path)) {
            res.append(path);
        }
    }
    set.endArray();
    return res;
}

void PageLisp::saveStateToSettings()
{
    QSettings set;
    {
        set.remove("pagelisp/recentfiles");
        set.beginWriteArray("pagelisp/recentfiles");
        int ind = 0;
        foreach (auto f, mRecentFiles) {
            set.setArrayIndex(ind);
            set.setValue("path", f);
            ind++;
        }
        set.endArray();
    }
    {
        set.remove("pagelisp/recentopenfiles");
        set.beginWriteArray("pagelisp/recentopenfiles");
        for (int i = 0;i < ui->fileTabs->count();i++) {
            auto e = qobject_cast<ScriptEditor*>(ui->fileTabs->widget(i));
            set.setArrayIndex(i);
            set.setValue("path", e->fileNow());
        }
        set.endArray();
    }
}

VescInterface *PageLisp::vesc() const
{
    return mVesc;
}

void PageLisp::setVesc(VescInterface *vesc)
{
    mVesc = vesc;
    mLoader.setVesc(vesc);
#ifdef HAS_LISP_ASSISTANT
    mAssistant->setVesc(vesc);
#endif
    ui->experimentPlot->setVesc(vesc);

    auto target = [this]() {
        for (int i = 0;i < ui->fileTabs->count();i++) {
            updateTarget(qobject_cast<ScriptEditor*>(ui->fileTabs->widget(i)));
        }
    };
    connect(mVesc, &VescInterface::fwRxChanged, this, target);
    target();
    updateLispServer(false);

    connect(mVesc->commands(), &Commands::lispPrintReceived, this, [this](QString str) {
        ui->debugEdit->queueConsoleText(str + "\n");
    });

    connect(mVesc->commands(), &Commands::lispRunningResRx, [this](bool ok) {
        if (!ok) {
            mVesc->emitMessageDialog(tr("Start/Stop LispBM"),
                                     tr("Start/Stop LispBM failed. Did you forget to upload the code?"), false);
        }
    });

    connect(mVesc->commands(), &Commands::lispStatsRx, [this](LISP_STATS stats) {
        ui->cpuBar->setValue(stats.cpu_use * 10);
        ui->cpuBar->setFormat(QString("%1 %").arg(stats.cpu_use, 0, 'f', 1));
        ui->heapBar->setValue(stats.heap_use);
        ui->memBar->setValue(stats.mem_use);

        ui->bindingTable->setColumnCount(2);
        ui->bindingTable->setRowCount(stats.number_bindings.size());

        QStringList selectedBindings;
        qint64 maxAgeMs = 5000;
        auto timeNow = QDateTime::currentMSecsSinceEpoch();

        int ind = 0;
        for (auto b: stats.number_bindings) {
            auto name = new QTableWidgetItem(b.first);
            name->setFont(ui->debugEdit->font());
            ui->bindingTable->setItem(ind, 0, name);
            auto data = new QTableWidgetItem(QString::number(b.second, 'f'));
            data->setData(Qt::UserRole, b.second);
            data->setFont(ui->debugEdit->font());
            data->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            ui->bindingTable->setItem(ind, 1, data);

            if (ui->bindingTable->item(ind, 1)->isSelected()) {
                selectedBindings.append(b.first);
                if (!mBindingData.contains(b.first)) {
                    mBindingData.insert(b.first, QVector<QPair<qint64, double>>());
                }

                mBindingData[b.first].append(qMakePair(timeNow, b.second));

                // Remove old data points
                while (!mBindingData[b.first].isEmpty() && mBindingData[b.first].at(0).first < (timeNow - maxAgeMs)) {
                    mBindingData[b.first].removeFirst();
                }
            }

            ind++;
        }

        // Remove bindings not selected
        for (auto it = mBindingData.begin(); it != mBindingData.end();) {
            if (!selectedBindings.contains(it.key())) {
                it = mBindingData.erase(it);
            } else {
                ++it;
            }
        }

        // Add graphs
        ui->bindingPlot->clearGraphs();
        int graphInd = 0;
        for (auto it = mBindingData.begin(); it != mBindingData.end();++it) {
            auto name = it.key();
            QVector<double> xAxis, yAxis;
            for (auto p: it.value()) {
                xAxis.append(double(timeNow - p.first) / 1000.0);
                yAxis.append(p.second);
            }

            ui->bindingPlot->addGraph();
            ui->bindingPlot->graph()->setPen(QPen(Utility::getAppQColor(QString("plot_graph%1").arg(graphInd + 1))));
            ui->bindingPlot->graph()->setName(name);
            ui->bindingPlot->graph()->setData(xAxis, yAxis);
            graphInd++;
        }

        if (ui->autoscaleButton->isChecked()) {
            ui->bindingPlot->rescaleAxes();
        }

        ui->bindingPlot->replotWhenVisible();
    });
}

void PageLisp::reloadParams()
{

}

bool PageLisp::hasUnsavedTabs()
{
    for (int i = 0; i < ui->fileTabs->count(); i++) {
        auto e = qobject_cast<ScriptEditor*>(ui->fileTabs->widget(i));
        if (e->hasUnsavedContent()) {
            return true;
        }
    }

    return false;
}

void PageLisp::disablePolling()
{
    ui->pollOffButton->setChecked(true);
}

bool PageLisp::openFileTab(QString fileName)
{
    QFileInfo f(fileName);
    if (f.exists()) {
        QFile file(fileName);
        if (file.open(QIODevice::ReadOnly)) {
            createEditorTab(fileName, file.readAll());

            mRecentFiles.removeAll(fileName);
            mRecentFiles.prepend(fileName);
            updateRecentList();
            ui->recentList->setCurrentRow(0);

            return true;
        }
    }

    return false;
}

// Offers the code that was not saved when VESC Tool crashed. Returns true if it was opened.
bool PageLisp::openUnsavedCode()
{
    const auto copies = mUnsavedCode->findOld();
    if (copies.isEmpty()) {
        mUnsavedCode->removeOld();
        return false;
    }

    QStringList names;
    for (const auto &c: copies) {
        QFileInfo fi(c.fileName);
        if (c.fileName.isEmpty()) {
            names.append(tr("Unnamed: %1").arg(c.code.trimmed().section('\n', 0, 0).left(50)));
        } else if (fi.exists() && fi.lastModified() > c.time) {
            names.append(tr("%1 (the file has changed since then)").arg(fi.fileName()));
        } else {
            names.append(fi.fileName());
        }
    }

    const auto answer = QMessageBox::question(this, tr("Unsaved LispBM Code"),
                                              tr("VESC Tool was not closed properly. This code was not saved:\n\n%1\n\n"
                                                 "Do you want to open it?").arg(names.join('\n')),
                                              QMessageBox::Open | QMessageBox::Discard, QMessageBox::Open);
    if (answer == QMessageBox::Discard) {
        mUnsavedCode->removeOld();
    }
    if (answer != QMessageBox::Open) {
        return false;
    }

    for (const auto &c: copies) {
        ScriptEditor *editor = nullptr;
        for (int i = 0; !editor && i < ui->fileTabs->count(); i++) {
            auto e = qobject_cast<ScriptEditor*>(ui->fileTabs->widget(i));
            if (!c.fileName.isEmpty() && e->fileNow() == c.fileName && !e->isDirty) {
                editor = e;
            }
        }
        if (!editor && openFileTab(c.fileName)) {
            editor = qobject_cast<ScriptEditor*>(ui->fileTabs->currentWidget());
        }

        if (editor) {
            // Undo goes back to what is in the file
            QTextCursor cursor(editor->codeEditor()->document());
            cursor.select(QTextCursor::Document);
            cursor.insertText(c.code);
            ui->fileTabs->setCurrentWidget(editor);
        } else {
            createEditorTab(c.fileName, c.code);
            editor = qobject_cast<ScriptEditor*>(ui->fileTabs->currentWidget());
            editor->codeEditor()->document()->setModified(true);
        }
    }

    // The code is still not saved, so it needs new copies before the old ones are removed
    if (mUnsavedCode->update()) {
        mUnsavedCode->removeOld();
    }
    return true;
}

// The device that the code is for, as it decides which functions the check of the code finds
void PageLisp::updateTarget(ScriptEditor *editor)
{
    auto device = mVesc && mVesc->isPortConnected() ? mVesc->getLastFwRxParams() : FW_RX_PARAMS();
    if (mUploadDash >= 0) {
        const auto fw = Utility::configLatestSupported();
        device.major = fw.first;
        device.minor = fw.second;
        device.hwType = HW_TYPE_CUSTOM_MODULE;
    }
    mLispServer->setTarget(LispCheck::platform(device), LispCheck::firmware(device));
    if (editor) {
        editor->setLispTarget(LispCheck::platform(device), LispCheck::firmware(device),
                              VirtualVesc::dashNames().value(mUploadDash));
    }
}

void PageLisp::updateLispServer(bool tell)
{
    QSettings set;
    const int port = set.value("scripting/lispServerPort", 65103).toInt();
    const QString error = mLispServer->setPort(set.value("scripting/lispServer", false).toBool() ? port : 0);
    if (!error.isEmpty() && tell) {
        mVesc->emitMessageDialog(tr("Language Server"),
                                 tr("The language server cannot use port %1: %2").arg(port).arg(error), false);
    }
}

void PageLisp::updateRecentList()
{
    ui->recentList->clear();
    foreach (auto f, mRecentFiles) {
        ui->recentList->addItem(f);
    }

    on_recentFilterEdit_textChanged(ui->recentFilterEdit->text());
}

void PageLisp::makeEditorConnections(ScriptEditor *editor)
{
    updateTarget(editor);
    mUnsavedCode->watch(editor);
    editor->setOtherFiles([this]() {
        QStringList files;
        for (int i = 0; i < ui->fileTabs->count(); i++) {
            files.append(qobject_cast<ScriptEditor*>(ui->fileTabs->widget(i))->fileNow());
        }
        return files + mRecentFiles;
    });
    connect(editor, &ScriptEditor::runPartTriggered, this, [this](const LispPart &part) {
        if (!part.example) {
            simulate(part.code, part.setupEnd);
            return;
        }

        // The arguments are only a suggestion, so the call goes to the REPL with them selected
        ui->tabWidget->setCurrentWidget(ui->tab);
        ui->simulateBox->setChecked(true);
        ui->replEdit->setText(part.code);
        ui->replEdit->setFocus();
        const auto args = part.code.indexOf(' ') + 1;
        ui->replEdit->setSelection(args, part.code.size() - 1 - args);
    });
    // Not textChanged, as the highlighter also emits it when it colors the text again
    connect(editor->codeEditor()->document(), &QTextDocument::modificationChanged, [editor, this](bool modified) {
        if (modified) {
            setEditorDirty(editor);
        } else {
            setEditorClean(editor);
        }
    });
    connect(editor->codeEditor(), &QCodeEditor::clearConsoleTriggered, [this]() {
        ui->debugEdit->clear();
    });
    connect(editor, &ScriptEditor::fileOpened, [editor, this](QString fileName) {
        mRecentFiles.removeAll(fileName);
        mRecentFiles.prepend(fileName);
        updateRecentList();
        setEditorClean(editor);
    });
    connect(editor, &ScriptEditor::openInNewTab, [this](QString fileName) {
        openFileTab(fileName);
    });
    connect(editor, &ScriptEditor::gotoDefinitionInFile, [this](QString fileName, QString symbol) {
        if (auto e = editorOf(fileName)) {
            ui->fileTabs->setCurrentWidget(e);
            e->gotoDefinition(symbol);
        }
    });
    connect(editor, &ScriptEditor::navigatedFrom, [editor, this](int position) {
        mNavBack.append({editor, position});
        mNavForward.clear();
    });
    connect(editor->codeEditor(), &QCodeEditor::navigateBackTriggered, [this]() {
        navigate(mNavBack, mNavForward);
    });
    connect(editor->codeEditor(), &QCodeEditor::navigateForwardTriggered, [this]() {
        navigate(mNavForward, mNavBack);
    });
    connect(editor->codeEditor(), &QCodeEditor::showDocTriggered, [this]() {
        on_docButton_clicked();
    });
    connect(editor, &ScriptEditor::fileSaved, [editor, this](QString fileName) {
        if (mVesc) {
            mVesc->emitStatusMessage("Saved " + fileName, true);
        }

        mRecentFiles.removeAll(fileName);
        mRecentFiles.prepend(fileName);
        updateRecentList();

        setEditorClean(editor);
    });
    connect(editor->codeEditor(), &QCodeEditor::runEmbeddedTriggered, [this]() {
        on_uploadButton_clicked();
    });
    connect(editor->codeEditor(), &QCodeEditor::runWindowTriggered, [this]() {
        if (mUploadDash >= 0) {
            runOnDash();
        } else {
            on_streamButton_clicked();
        }
    });
    connect(editor->codeEditor(), &QCodeEditor::stopTriggered, [this]() {
        on_stopButton_clicked();
    });
    connect(editor->codeEditor(), &QCodeEditor::runBlockTriggered, [this](QString text) {
        evalCode(text, text.length() > 400);
    });
}

void PageLisp::createEditorTab(QString fileName, QString content)
{
    if (ui->fileTabs->count() > 0 && !content.isEmpty()) {
        auto e = qobject_cast<ScriptEditor*>(ui->fileTabs->widget(ui->fileTabs->currentIndex()));

        if (e != nullptr && e->codeEditor()->toPlainText().isEmpty()) {
            e->codeEditor()->setPlainText(content);
            e->setFileNow(fileName);
            return;
        }
    }

    ScriptEditor *editor = new ScriptEditor();
    editor->setModeLisp();
    int tabIndex = ui->fileTabs->addTab(editor, "");
    ui->fileTabs->setCurrentIndex(tabIndex);

    makeEditorConnections(editor);

    connect(editor, &ScriptEditor::fileNameChanged, [this, editor](QString fileName) {
        QFileInfo f(fileName);
        QString txt = "Unnamed";

        if (f.exists()) {
            txt = f.fileName();
        } else if (!fileName.isEmpty()) {
            txt = fileName;
        }

        ui->fileTabs->setTabText(ui->fileTabs->indexOf(editor), txt);
    });

    editor->setFileNow(fileName);
    editor->codeEditor()->setPlainText(content);

    QPushButton *closeButton = new QPushButton();
    closeButton->setIcon(Utility::getIcon("icons/Cancel-96.png"));
    closeButton->setFlat(true);
    ui->fileTabs->tabBar()->setTabButton(tabIndex, QTabBar::RightSide, closeButton);

    connect(closeButton, &QPushButton::clicked, [this, editor]() {
       removeEditor(editor);
    });

    // Do this at the end to make sure to account for the changes from loading the initial text
    setEditorClean(editor);
}

void PageLisp::showLine(ScriptEditor *editor, QString fileName, int line)
{
    if (!editor) {
        editor = editorOf(fileName);
    }
    if (editor) {
        ui->fileTabs->setCurrentWidget(editor);
        QTextCursor c(editor->codeEditor()->document()->findBlockByNumber(line - 1));
        c.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
        editor->codeEditor()->setTextCursor(c);
        editor->codeEditor()->centerCursor();
    }
}

void PageLisp::navigate(NavHistory &from, NavHistory &to)
{
    auto current = qobject_cast<ScriptEditor*>(ui->fileTabs->currentWidget());

    while (!from.isEmpty()) {
        auto entry = from.takeLast();

        // The tab can be closed since then
        if (!entry.first || ui->fileTabs->indexOf(entry.first) < 0) {
            continue;
        }

        if (current) {
            to.append({current, current->codeEditor()->textCursor().position()});
        }

        ui->fileTabs->setCurrentWidget(entry.first);
        entry.first->jumpTo(entry.second, entry.second);
        return;
    }
}

void PageLisp::removeEditor(ScriptEditor *editor)
{
    bool shouldCloseTab = false;

    // Check if tab is dirty
    if (editor->hasUnsavedContent()) {
        // Ask user for confirmation
        QMessageBox::StandardButton answer = QMessageBox::question(
             this,
             tr("Delete the tab"),
             tr("Do you want to delete the tab contents?"),
             QMessageBox::Yes | QMessageBox::No
        );

        if (answer == QMessageBox::Yes) {
           shouldCloseTab = true;
        } else {
           shouldCloseTab = false;
        }

    } else {
        shouldCloseTab = true;
    }

    if (shouldCloseTab) {
        mUnsavedCode->remove(editor);
        if (ui->fileTabs->count() == 1) {
            editor->codeEditor()->clear();
            editor->setFileNow("");
        } else {
            ui->fileTabs->removeTab(ui->fileTabs->indexOf(editor));
            editor->deleteLater();
        }
    }
}

void PageLisp::setEditorDirty(ScriptEditor *editor)
{
    // Check if the editor is not already dirty
    if (editor->isDirty == false) {
        // Set editor as dirty
        editor->isDirty = true;

        // Get editor index
        int tabIdx = ui->fileTabs->indexOf(editor);

        // Append a `*` to signify a dirty editor
        QString tabText = ui->fileTabs->tabText(tabIdx);
        ui->fileTabs->setTabText(tabIdx, tabText + "*");
    }
}

void PageLisp::setEditorClean(ScriptEditor *editor)
{
    mUnsavedCode->remove(editor);

    // Check if the editor is not already clean
    if (editor->isDirty == true) {
        // Set editor as clean
        editor->isDirty = false;
        editor->codeEditor()->document()->setModified(false);

        // Get editor index
        int tabIdx = ui->fileTabs->indexOf(editor);

        // Get the tab's label
        QString tabText = ui->fileTabs->tabText(tabIdx);

        // Check if the final character is a `*`, which indicated it was a dirty file
        if (tabText.back() == "*") {
            // Remove the terminal `*`
            tabText.chop(1);
            ui->fileTabs->setTabText(tabIdx, tabText);
        }
    }
}

void PageLisp::openExample()
{
    QListWidgetItem *item = ui->exampleList->currentItem();

    if (item) {
        QFile file(item->data(Qt::UserRole).toString());

        if (!file.open(QIODevice::ReadOnly)) {
            QMessageBox::critical(this, "Open LispBM File",
                                  "Could not open example for reading");
            return;
        }

        createEditorTab("", file.readAll());

        file.close();
    } else {
        QMessageBox::critical(this, "Open Example",
                              "Please select one example.");
    }
}

void PageLisp::openRecentList()
{
    auto *item = ui->recentList->currentItem();

    if (item) {
        const QString fileName = item->text();
        auto e = QFileInfo::exists(fileName) ? editorOf(fileName) : nullptr;
        if (!e) {
            QMessageBox::critical(this, "Open LispBM File",
                                  "Could not open\n " + fileName + " for reading");
            return;
        }

        ui->fileTabs->setCurrentWidget(e);
        mRecentFiles.removeAll(fileName);
        mRecentFiles.prepend(fileName);
        updateRecentList();
        ui->recentList->setCurrentRow(0);
    } else {
        QMessageBox::critical(this, "Open Recent",
                              "Please select a file.");
    }
}

bool PageLisp::eraseCode(int size)
{
    QProgressDialog dialog("Erasing old script...", QString(), 0, 0, this);
    dialog.setWindowModality(Qt::WindowModal);
    dialog.show();
    auto res = mLoader.lispErase(size);
    dialog.close();
    return res;
}

void PageLisp::on_openRecentButton_clicked()
{
    openRecentList();
}

void PageLisp::on_removeSelectedButton_clicked()
{
    auto *item = ui->recentList->currentItem();

    if (item) {
        QString fileName = item->text();
        mRecentFiles.removeOne(fileName);
        updateRecentList();
    }
}

void PageLisp::on_clearRecentButton_clicked()
{
    auto res = QMessageBox::question(this, "Clear Recent Files",
                                     "This will clear the list with recent files. Are you sure?");

    if (res == QMessageBox::Yes) {
        mRecentFiles.clear();
        updateRecentList();
    }
}

void PageLisp::on_recentList_doubleClicked()
{
    openRecentList();
}

void PageLisp::on_openExampleButton_clicked()
{
    openExample();
}

void PageLisp::on_exampleList_doubleClicked()
{
    openExample();
}

void PageLisp::on_runButton_clicked()
{
    setRunning(true);
}

void PageLisp::on_stopButton_clicked()
{
    setRunning(false);
}

void PageLisp::setRunning(bool running)
{
    if (mUploadDash < 0) {
        mVesc->commands()->lispSetRunning(running);
    } else if (auto v = runningDash()) {
        v->dashSetRunning(running);
    }
}

// An expression as in the REPL, or a program with any number of them
void PageLisp::evalCode(const QString &code, bool program)
{
    if (mUploadDash >= 0) {
        const auto expanded = CToLisp::expandBlocks(code); // As lispStreamString does
        if (!expanded.error.isEmpty()) {
            printNote(tr("C code, line %1: %2").arg(expanded.errorLine).arg(expanded.error));
        } else if (auto v = runningDash()) {
            v->dashEval(expanded.lisp, program);
        }
    } else if (program) {
        mLoader.lispStreamString(code, 0);
    } else {
        mVesc->commands()->lispSendReplCmd(code);
    }
}

// The simulated display that the Upload button is set to, nullptr with a note when it does not run
VirtualVesc *PageLisp::runningDash()
{
    auto v = VirtualVesc::withDash();
    if (v && v->dashRunning() == mUploadDash) {
        return v;
    }
    printNote(tr("The simulated %1 is not running. Start it with the %1 button.")
              .arg(VirtualVesc::dashNames().value(mUploadDash)));
    return nullptr;
}

// Where the Upload button runs the code, and what the REPL and Run and Stop are for. It stays selected, so that the code
// can be run again with one click.
void PageLisp::createUploadMenu()
{
    const QStringList names = VirtualVesc::dashNames();
    ui->uploadMenuButton->setVisible(!names.isEmpty());
    Utility::setStyleProperty(ui->uploadButton, "split", !names.isEmpty());
    Utility::setStyleProperty(ui->uploadMenuButton, "splitMenu", true);

    auto menu = new QMenu(this);
    auto group = new QActionGroup(menu);
    auto add = [this, menu, group](const QString &text, int dash) {
        auto action = menu->addAction(text);
        action->setCheckable(true);
        action->setData(dash);
        group->addAction(action);
    };
    add(tr("Upload to Connected Device"), -1);
    menu->addSeparator();
    for (int i = 0;i < names.size();i++) {
        add(tr("Run on Simulated %1").arg(names.at(i)), i);
    }
    ui->uploadMenuButton->setMenu(menu);

    connect(group, &QActionGroup::triggered, this, [this, names](QAction *action) {
        setUploadDash(action->data().toInt());
        QSettings().setValue("pagelisp/uploadTo", names.value(mUploadDash));
    });

    setUploadDash(int(names.indexOf(QSettings().value("pagelisp/uploadTo").toString())));
    group->actions().at(mUploadDash + 1)->setChecked(true);
}

void PageLisp::setUploadDash(int dash)
{
    mUploadDash = dash;
    const QString name = VirtualVesc::dashNames().value(dash);
    ui->uploadButton->setText(dash < 0 ? tr("Upload") : name);
    ui->uploadButton->setIcon(Utility::getIcon(dash < 0 ? "icons/Download-96.png" : "icons/Circled Play-96.png"));
    ui->uploadButton->setToolTip(dash < 0 ?
        tr("Upload code to flash. This is persistent and starts the code on every boot.") :
        tr("Run the code on a simulated %1 in a window of its own. Nothing is sent to the connected device.").arg(name));
    for (auto b: {ui->eraseButton, ui->streamButton, ui->readExistingButton}) {
        b->setEnabled(dash < 0); // Only for a connected device
    }
    updateReplPrompt();

    for (int i = 0;i < ui->fileTabs->count();i++) {
        updateTarget(qobject_cast<ScriptEditor*>(ui->fileTabs->widget(i)));
    }
}

// The editor of the open tab, with a message when there is none
ScriptEditor *PageLisp::currentEditor()
{
    auto e = qobject_cast<ScriptEditor*>(ui->fileTabs->currentWidget());
    if (!e) {
        mVesc->emitMessageDialog(tr("No tab is open"), "", false);
    }
    return e;
}

// The tab of a file, which is opened when needed
ScriptEditor *PageLisp::editorOf(const QString &fileName)
{
    for (int i = 0;i < ui->fileTabs->count();i++) {
        auto e = qobject_cast<ScriptEditor*>(ui->fileTabs->widget(i));
        if (e && QFileInfo(e->fileNow()) == QFileInfo(fileName)) {
            return e;
        }
    }
    return openFileTab(fileName) ? qobject_cast<ScriptEditor*>(ui->fileTabs->currentWidget()) : nullptr;
}

// The code of a tab with its imports, empty when that is not possible
QByteArray PageLisp::packCode(ScriptEditor *editor, bool reduce)
{
    return mLoader.lispPackImports(editor->contentAsText(), editor->importDir(), reduce);
}

// The code of the open tab as it is uploaded
QByteArray PageLisp::uploadCode(bool compile)
{
    auto e = currentEditor();
    const QByteArray res = e ? packCode(e, QSettings().value("reduceLisp", false).toBool()) : QByteArray();
    return compile && !res.isEmpty() ? mLoader.lispCompile(res) : res;
}

// The display starts again with the code, and its window stays where it is
void PageLisp::runOnDash()
{
    const QByteArray code = uploadCode(mVesc->compileLisp());
    if (code.isEmpty()) {
        return;
    }
    const QString name = VirtualVesc::dashNames().value(mUploadDash);
    connect(mVesc->virtualVesc(), &VirtualVesc::lispPrint, this, &PageLisp::dashPrint, Qt::UniqueConnection);
    if (!mVesc->virtualVesc()->dashRun(mUploadDash, code)) {
        mVesc->emitMessageDialog(tr("Run on Simulated %1").arg(name), tr("The code does not fit on the display."), false);
        return;
    }

    ui->tabWidget->setCurrentWidget(ui->tab);
    auto e = qobject_cast<ScriptEditor*>(ui->fileTabs->currentWidget());
    const QString file = QFileInfo(e->fileNow()).fileName();
    printNote(tr("Running %1 on a simulated %2").arg(file.isEmpty() ? tr("the code") : file, name));
    VirtualDisplay::openWindow(window()->windowHandle());
}

// With a connection to the Virtual VESC it comes with the packets, as from other devices
void PageLisp::dashPrint(int canId, const QString &str)
{
    if (canId == VirtualVesc::DASH_CAN_ID && mVesc->virtualVesc()->dashRunning() >= 0 && !mVesc->isVirtualConnected()) {
        ui->debugEdit->queueConsoleText(str + "\n");
    }
}

void PageLisp::on_uploadButton_clicked()
{
    if (mUploadDash >= 0) {
        runOnDash();
        return;
    }

    QProgressDialog dialog(tr("Erasing..."), tr("Cancel"), 0, 0, this);
    dialog.setWindowModality(Qt::WindowModal);
    dialog.show();

    VByteArray vb = uploadCode(mLoader.lispCompileOnUpload());
    if (vb.isEmpty() || !mLoader.lispCheckSize(vb.size())) {
        return;
    }

    QTimer closeStopTimer;
    closeStopTimer.start(100);
    auto conn1 = connect(&closeStopTimer, &QTimer::timeout, [&dialog, this]() {
        if (!dialog.isVisible() && dialog.value() > 0) {
            dialog.show();
        }

        if (dialog.wasCanceled()) {
            mLoader.abortDownloadUpload();
        }
    });

    if (!eraseCode(vb.size() + 100)) {
        disconnect(conn1);
        return;
    }

    auto conn2 = connect(&mLoader, &CodeLoader::lispUploadProgress, [&dialog](qint64 bytes, qint64 bytesTotal) {
        dialog.setMaximum(bytesTotal);
        dialog.setValue(bytes);
    });

    dialog.setLabelText("Uploading");
    bool ok = mLoader.lispUpload(vb);

    disconnect(conn1);
    disconnect(conn2);

    if (ok && ui->autoRunBox->isChecked()) {
        on_runButton_clicked();
    }
}

void PageLisp::on_readExistingButton_clicked()
{
    QProgressDialog dialog(tr("Reading Code..."), tr("Cancel"), 0, 0, this);
    dialog.setWindowModality(Qt::WindowModal);
    dialog.show();

    QTimer closeStopTimer;
    closeStopTimer.start(100);
    auto conn1 = connect(&closeStopTimer, &QTimer::timeout, [&dialog, this]() {
        if (!dialog.isVisible() && dialog.value() > 0) {
            dialog.show();
        }

        if (dialog.wasCanceled()) {
            mLoader.abortDownloadUpload();
        }
    });

    auto conn2 = connect(&mLoader, &CodeLoader::lispUploadProgress, [&dialog](qint64 bytes, qint64 bytesTotal) {
        dialog.setMaximum(bytesTotal);
        dialog.setValue(bytes);
    });

    QString lispPath = "From VESC";
    auto code = mLoader.lispRead(this, lispPath);

    if (!code.isEmpty()) {
        createEditorTab(lispPath, code);
    }

    disconnect(conn1);
    disconnect(conn2);
}

void PageLisp::on_eraseButton_clicked()
{
    eraseCode(16);
}

void PageLisp::on_rescaleButton_clicked()
{
    ui->bindingPlot->rescaleAxes();
    ui->bindingPlot->replotWhenVisible();
}

void PageLisp::on_helpButton_clicked()
{
    if (auto p = HelpPanel::find()) {
        p->showPage("doc:/lispbm/README.md");
    }
}

void PageLisp::on_docButton_clicked()
{
    auto e = qobject_cast<ScriptEditor*>(ui->fileTabs->currentWidget());
    if (e) {
        if (auto c = qobject_cast<QLispCompleter*>(e->codeEditor()->completer())) {
            c->showDocAtCursor(e->codeEditor());
        }
    }
}

void PageLisp::on_replEdit_returnPressed()
{
    if (ui->simulateBox->isChecked()) {
        simulate(ui->replEdit->text(), INT_MAX);
    } else {
        evalCode(ui->replEdit->text(), false);
    }
    ui->replEdit->clear();
}

// Shows where what is typed runs
void PageLisp::updateReplPrompt()
{
    const bool simulation = ui->simulateBox->isChecked();
    const QString dash = VirtualVesc::dashNames().value(mUploadDash);
    ui->replPromptLabel->setText(simulation ? "sim>" : dash + ">");
    ui->replEdit->setPlaceholderText(simulation ? tr("Type an expression for the simulation · ↑ ↓ history") :
                                                  tr("Type an expression · ↑ ↓ history"));
}

void PageLisp::printNote(const QString &text)
{
    ui->debugEdit->queueConsoleText(QString("<span style=\"color:%1;\">%2</span><br>")
                                    .arg(Utility::getAppHexColor("infoText"), text.toHtmlEscaped()), true);
}

// Runs an expression in a simulation, after what the file in the editor defines and prepares until setupEnd
void PageLisp::simulate(const QString &expression, int setupEnd)
{
    if (expression.trimmed().isEmpty()) {
        return;
    }

    auto e = qobject_cast<ScriptEditor*>(ui->fileTabs->currentWidget());
    const QString file = e ? e->codeEditor()->toPlainText() : QString();

    ui->tabWidget->setCurrentWidget(ui->tab);
    printNote(tr("Simulation: %1").arg(expression.simplified()));
    if (LispParser::formsOf(expression).size() != 1) {
        printNote(tr("This is not one expression. Do the brackets match?"));
        return;
    }
    const QString setup = LispPart::setup(file, setupEnd);
    if (setup.isEmpty() && !file.trimmed().isEmpty()) {
        printNote(tr("The brackets of the file do not match, so it runs without what the file defines."));
    }

    mSimulation->stop();
    if (!mSimulation->start(setup, {{"seconds", 5.0}}, expression, e ? e->importDir() : QDir::currentPath())) {
        printNote(tr("The simulation could not start. Either an import was not found or the assistant uses it."));
    }
}

void PageLisp::showSimulated(const LispTrial::Result &res)
{
    for (const auto &c: LispTrial::commands(res, 10)) {
        printNote(tr("Sent: %1").arg(c));
    }

    if (!res.screen.isNull()) {
        // Each picture needs a name of its own, as the console keeps the earlier ones
        static int num = 0;
        const QString name = "simulation:" + QString::number(num++);
        auto doc = ui->debugEdit->document();
        doc->addResource(QTextDocument::ImageResource, QUrl(name), res.screen);
        // All of them would take a lot of memory after some hundred runs, so older ones become empty
        QImage empty(1, 1, QImage::Format_ARGB32);
        empty.fill(Qt::transparent);
        doc->addResource(QTextDocument::ImageResource, QUrl("simulation:" + QString::number(num - 51)), empty);
        ui->debugEdit->queueConsoleText("<img src=\"" + name + "\"><br>", true);
    }

    if (!res.ended) {
        printNote(tr("Stopped after 5 seconds."));
    }
    if (res.incomplete) {
        printNote(tr("The code uses functions that the simulation does not have, so a device can give another result."));
    }
}

void PageLisp::on_replHelpButton_clicked()
{
    evalCode(":help", false);
}

void PageLisp::on_streamButton_clicked()
{
    QProgressDialog dialog(tr("Streaming..."), QString(), 0, 0, this);
    dialog.setWindowModality(Qt::WindowModal);
    dialog.show();

    if (auto e = currentEditor()) {
        mLoader.lispStreamString(e->contentAsText(), ui->streamModeBox->currentIndex());
    }
}

void PageLisp::on_recentFilterEdit_textChanged(const QString &filter)
{
    for (int row = 0; row < ui->recentList->count(); ++row) {
        if (filter.isEmpty()) {
            ui->recentList->item(row)->setHidden(false);
        } else {
            ui->recentList->item(row)->setHidden(!ui->recentList->item(row)->text().
                                                 contains(filter, Qt::CaseInsensitive));
        }
    }
}

void PageLisp::on_exampleFilterEdit_textChanged(const QString &filter)
{
    for (int row = 0; row < ui->exampleList->count(); ++row) {
        if (filter.isEmpty()) {
            ui->exampleList->item(row)->setHidden(false);
        } else {
            ui->exampleList->item(row)->setHidden(!ui->exampleList->item(row)->text().
                                                 contains(filter, Qt::CaseInsensitive));
        }
    }
}

void PageLisp::on_infoButton_clicked()
{
    auto e = currentEditor();
    if (!e) {
        return;
    }

    const QByteArray plain = packCode(e, false);
    if (plain.isEmpty()) {
        return;
    }
    const QByteArray reduced = packCode(e, true);

    QString html = HelpDialog::tableStyle() +
                   QString(
                       "<table>"
                       "<tr><th></th><th><span>Size</span></th><th><span>After reduction</span></th></tr>"
                       "<tr><th><span>Source</span></th><td>%1</td><td>%2</td></tr>"
                       "<tr><th><span>Bytecode</span></th><td>%3</td><td>%4</td></tr>"
                       "</table>"
                       "<br><br>"
                       "Reduction enabled: %5<br>"
                       "Bytecode on upload: %6<br><br>"
                       "The sizes are in bytes and include the size of all imports. All "
                       "imports that end with .lbm or .lisp are also reduced. "
                       "Both options can be enabled in the preferences, and bytecode is "
                       "only used when the firmware supports it."
                       ).arg(plain.size()).
                   arg(reduced.size()).
                   arg(mLoader.lispCompile(plain).size()).
                   arg(mLoader.lispCompile(reduced).size()).
                   arg(QSettings().value("reduceLisp", false).toBool() ? tr("Yes") : tr("No")).
                   arg(mLoader.lispCompileOnUpload() ? tr("Yes") : tr("No"));

    // Not the help panel, as this is about the open file rather than help
    auto d = new HelpDialog("File Info", html, this);
    d->exec();
}

void PageLisp::on_checkButton_clicked()
{
    if (auto e = currentEditor()) {
        // Not modal, so that the lines can be looked at in the editor with the dialog open
        auto dialog = new LispProgramDialog(e, &mLoader, this);
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        connect(dialog, &LispProgramDialog::lineTriggered, this, &PageLisp::showLine);
        dialog->show();
    }
}
