/*
    Copyright 2022 - 2025 Benjamin Vedder	benjamin@vedder.se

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

#include "codeloader.h"
#include "ctolisp.h"
#include "lispBM/lispBM/include/lbm_bc_format.h"
#include "qqmlcontext.h"
#include "qmlbundle.h"
#include "utility.h"
#include "urls.h"
#include <QEventLoop>
#include <QFileDialog>
#include <QMessageBox>
#include <QUrl>
#include <QEventLoop>
#include <QQmlEngine>
#include <QQmlComponent>
#include <QQuickItem>
#include <QScopeGuard>
#include <QSaveFile>

CodeLoader::CodeLoader(QObject *parent) : QObject(parent)
{
    mVesc = nullptr;
    mAbortDownloadUpload = false;
    mQmlEngine = nullptr;

    static bool resourceLoaded = false;
    if (!resourceLoaded) {
        if (loadPackageArchiveResource()) {
            qDebug() << "Loaded package archive resource";
        } else {
            qWarning() << "Could not load package archive resource. Please update the archive in order to use VESC packages.";
        }

        resourceLoaded = true;
    }
}

VescInterface *CodeLoader::vesc() const
{
    return mVesc;
}

void CodeLoader::setVesc(VescInterface *vesc)
{
    mVesc = vesc;
}

bool CodeLoader::lispErase(int size)
{
    if (!mVesc) {
        return false;
    }

    if (!mVesc->isPortConnected()) {
        mVesc->emitMessageDialog(tr("Erase old code"), tr("Not Connected"), false);
        return false;
    }

    auto waitEraseRes = [this]() {
        int res = -10;

        QEventLoop loop;
        QTimer timeoutTimer;
        timeoutTimer.setSingleShot(true);
        timeoutTimer.start(8000);
        auto conn = connect(mVesc->commands(), &Commands::lispEraseCodeRx,
                            [&res,&loop](bool erRes) {
            res = erRes ? 1 : -1;
            loop.quit();
        });

        connect(&timeoutTimer, SIGNAL(timeout()), &loop, SLOT(quit()));
        loop.exec();

        disconnect(conn);
        return res;
    };

    mVesc->commands()->lispEraseCode(size);

    int erRes = waitEraseRes();
    if (erRes != 1) {
        QString msg = tr("Unknown failure");

        if (erRes == -10) {
            msg = tr("Erase timed out");
        } else if (erRes == -1) {
            msg = tr("Erasing LispBM Code failed");
        }

        mVesc->emitMessageDialog(tr("Erase LispBM"), msg, false);
        return false;
    }

    return true;
}

QString CodeLoader::reduceLispFile(QString fileData)
{
    QString res;
    auto lines = fileData.split("\n");

    foreach (auto line, lines) {
        // The bytecode compiler reads it after the reduction
        if (LispBytecode::isNoCompileFlag(line)) {
            res.append(line.trimmed() + "\n");
            continue;
        }

        bool insideString = false;
        int indComment = -1;

        // Find the earliest unquoted semicolon
        for (int i = 0; i < line.length(); ++i) {
            if (line[i] == '\\') {
                // Skip escaped character, or the character of a \# literal
                i += (!insideString && i + 1 < line.length() && line[i + 1] == '#') ? 2 : 1;
            } else if (line[i] == '"') {
                insideString = !insideString;
            } else if (line[i] == ';' && !insideString) {
                indComment = i;
                break;
            }
        }

        if (indComment >= 0) {
            line.truncate(indComment);
        }

        while (line.startsWith(" ") || line.startsWith("\t")) {
            line.remove(0, 1);
        }

        while (line.endsWith(" ") || line.endsWith("\t")) {
            line.chop(1);
        }

        if (!line.isEmpty()) {
            res.append(line + "\n");
        }
    }

    // Print files before and after reduction
#if 0
    QDir().mkpath("lispReduceBefore");
    QDir().mkpath("lispReduceAfter");
    int fileNum = QDir("lispReduceBefore").
                  entryInfoList(QDir::NoFilter, QDir::Name).size();

    QFile fBefore(QString("lispReduceBefore/lispBeforeReduce%1.lbm").arg(fileNum));
    if (fBefore.open(QIODevice::WriteOnly | QIODevice::Text)) {
        fBefore.write(fileData.toUtf8());
        fBefore.close();
    }

    QFile fAfter(QString("lispReduceAfter/lispAfterReduce%1.lbm").arg(fileNum));
    if (fAfter.open(QIODevice::WriteOnly | QIODevice::Text)) {
        fAfter.write(res.toUtf8());
        fAfter.close();
    }
#endif

    return res;
}

bool CodeLoader::lispBytecodeSupported()
{
    return mVesc && mVesc->getLastFwRxParams().lbmBcVersion == LBM_BC_FORMAT_VERSION;
}

bool CodeLoader::lispCompileOnUpload()
{
    return lispBytecodeSupported() && mVesc->compileLisp();
}

QByteArray CodeLoader::lispPackImports(QString codeStr, QString editorPath, bool reduceLisp,
                                       QHash<QString, QString> *importFiles)
{
    auto dbg = [this](QString title, QString msg, bool isGood) {
        if (mVesc) {
            mVesc->emitMessageDialog(title, msg, isGood);
        } else {
            if (isGood) {
                qDebug() << title << ":" << msg;
            } else {
                qWarning() << title << ":" << msg;
            }
        }
    };

    auto expanded = CToLisp::expandBlocks(codeStr);
    if (!expanded.error.isEmpty()) {
        dbg(tr("C Code"), tr("Line %1: %2").arg(expanded.errorLine).arg(expanded.error), false);
        return QByteArray();
    }
    codeStr = expanded.lisp;

    QList<QPair<QString, QByteArray> > files;
    {
        auto lines = codeStr.split("\n");
        int line_num = 0;

        foreach (auto line, lines) {
            line_num++;

            QString path;
            QString tag;
            bool isInvalid;

            if (getImportFromLine(line, path, tag, isInvalid)) {
                if (isInvalid) {
                    dbg(tr("Append Imports"),
                        tr("Line: %1: Invalid import tag.").arg(line_num),
                        false);
                    return QByteArray();
                }

                auto pkgErrorMsg = "If you are importing from a package downloaded from the package store, "
                                   "you might need to update the package archive. That can be done from "
                                   "the VESC Packages page.";

                bool isPkgImport = false;
                QString pkgImportName;
                if (path.startsWith("pkg::")) {
                    path.remove(0, 5);

                    auto atInd = path.indexOf("@");
                    if (atInd > 0) {
                        pkgImportName = path.mid(0, atInd);
                        path.remove(0, atInd + 1);
                    } else {
                        dbg(tr("Append Imports"),
                            tr("Line: %1: Invalid import tag.").arg(line_num),
                            false);
                        return QByteArray();
                    }

                    isPkgImport = true;
                } else if (path.startsWith("pkg@")) {
                    path.remove(0, 4);
                    isPkgImport = true;
                }

                QFileInfo fi(editorPath + "/" + path);
                if (!fi.exists()) {
                    fi = QFileInfo(path);
                }

                if (fi.exists()) {
                    QFile f(fi.absoluteFilePath());
                    if (f.open(QIODevice::ReadOnly)) {
                        auto fileData = f.readAll();

                        if (isPkgImport) {
                            auto pkg = unpackVescPackage(fileData);
                            auto imports = lispUnpackImports(pkg.lispData);

                            if (pkgImportName.isEmpty()) {
                                auto importData = imports.first.toUtf8();
                                importData.append('\0'); // Pad with 0 in case it is a text file
                                files.append(qMakePair(tag, importData));
                            } else {
                                bool found = false;
                                foreach (auto i, imports.second) {
                                    if (i.first == pkgImportName) {
                                        auto importData = i.second;
                                        importData.append('\0'); // Pad with 0 in case it is a text file
                                        files.append(qMakePair(tag, importData));
                                        found = true;
                                        break;
                                    }
                                }

                                if (!found) {
                                    dbg(tr("Append Imports"),
                                        tr("Tag %1 not found in package %2. %3").
                                        arg(pkgImportName).arg(path).arg(pkgErrorMsg),
                                        false);
                                    return QByteArray();
                                }
                            }
                        } else {
                            if (importFiles) {
                                importFiles->insert(tag, fi.canonicalFilePath());
                            }
                            bool hasExtension = fi.absoluteFilePath().endsWith(".lbm", Qt::CaseInsensitive)
                                || fi.absoluteFilePath().endsWith(".lisp", Qt::CaseInsensitive);
                            if (hasExtension) {
                                auto imported = CToLisp::expandBlocks(QString::fromUtf8(fileData));
                                if (!imported.error.isEmpty()) {
                                    dbg(tr("C Code"), tr("%1, line %2: %3").arg(fi.fileName()).
                                        arg(imported.errorLine).arg(imported.error), false);
                                    return QByteArray();
                                }
                                fileData = imported.lisp.toUtf8();
                            }
                            if (reduceLisp && hasExtension) {
                                fileData = reduceLispFile(QString::fromUtf8(fileData)).toUtf8();
                            }
                            fileData.append('\0'); // Pad with 0 in case it is a text file
                            files.append(qMakePair(tag, fileData));
                        }
                    } else {
                        dbg(tr("Append Imports"),
                            tr("Line: %1: Imported file cannot be opened.").arg(line_num),
                            false);
                        return QByteArray();
                    }
                } else {
                    dbg(tr("Append Imports"),
                        tr("Line: %1: Imported file not found: %2. %3").
                        arg(line_num).arg(fi.absoluteFilePath()).arg(pkgErrorMsg),
                        false);
                    return QByteArray();
                }
            }
        }

    }

    return lispPack(reduceLisp ? reduceLispFile(codeStr) : codeStr, files);
}

QByteArray CodeLoader::lispPack(QString codeStr, QList<QPair<QString, QByteArray> > files)
{
    VByteArray vb;
    vb.vbAppendUint16(0); // Flags: 0
    vb.append(codeStr.toUtf8());

    if (vb.at(vb.size() - 1) != '\0') {
        vb.append('\0');
    }

    int file_table_size = 0;
    for (auto f: files) {
        file_table_size += f.first.length() + 9;
    }

    vb.vbAppendInt16(files.size());

    int file_offset = vb.size() + file_table_size - 2;

    for (auto f: files) {
        // Align on 4 bytes in case this is loaded as code
        while (file_offset % 4 != 0) {
            file_offset++;
        }

        vb.vbAppendString(f.first);
        vb.vbAppendInt32(file_offset);
        vb.vbAppendInt32(f.second.size());
        file_offset += f.second.size();
    }

    for (auto f: files) {
        while ((vb.size() - 2) % 4 != 0) {
            vb.append('\0');
        }
        vb.append(f.second);
    }

    return std::move(vb);
}

QByteArray CodeLoader::lispCompile(QByteArray packed, QList<QPair<QString, LispBytecode> > *units)
{
    auto unpacked = lispUnpackImports(packed);

    // One blob that the program imports, as reading the code back only finds the imports of the program.
    // Code that was read back already imports it, then new code is appended so that the old offsets stay.
    const QString tag = "lbmc-main";
    QByteArray lbc;
    bool imported = false;
    for (const auto &i: unpacked.second) {
        if (i.first == tag) {
            lbc = i.second;
            imported = true;
        }
    }

    bool compiled = false;
    QList<QPair<QString, QByteArray> > files;
    for (const auto &i: unpacked.second) {
        if (i.first == tag) {
            continue;
        }

        // Imports are also images, fonts and other data, which are not valid UTF-8 or Lisp
        LispBytecode bc;
        if (!i.second.contains('\0') && QString::fromUtf8(i.second).toUtf8() == i.second) {
            bc = LispBytecode::compile(QString::fromUtf8(i.second), tag, lbc, false);
        }

        if (units && bc.error.isEmpty() && !bc.functions.isEmpty()) {
            units->append(qMakePair(i.first, bc));
        }

        if (bc.error.isEmpty() && bc.compiledNum() > 0) {
            files.append(qMakePair(i.first, bc.lisp.toUtf8() + '\0'));
            lbc = bc.lbc;
            compiled = true;
        } else {
            files.append(qMakePair(i.first, i.second + '\0'));
        }
    }

    auto prog = LispBytecode::compile(unpacked.first, tag, lbc, !imported);
    if (units) {
        units->prepend(qMakePair(tr("Program"), prog));
    }

    // Without the import of the program the compiled imports cannot run either
    if (!prog.error.isEmpty() || (!compiled && prog.compiledNum() == 0)) {
        return packed;
    }

    files.append(qMakePair(tag, prog.lbc + '\0'));
    return lispPack(prog.lisp, files);
}

QPair<QString, QList<QPair<QString, QByteArray> > > CodeLoader::lispUnpackImports(QByteArray data)
{
    // In case the import starts with a flag it is removed here. Note: The flag is a
    // bit confusing and there is a slightly more consistent way of handling it, but
    // I left it as is to not break compatibility.
    if (data.size() > 2 && data[0] == '\0' && data[1] == '\0') {
        data.remove(0, 2);
    }

    QList<QPair<QString, QByteArray> > imports;
    int end = data.indexOf(QByteArray("\0", 1));

    if (end > 0) {
        VByteArray vb = data.mid(end + 1);

        if (vb.size() > 3) {
            auto num_imports = vb.vbPopFrontInt16();
            if (num_imports > 0 && num_imports < 500) {
                for (int i = 0;i < num_imports;i++) {
                    auto name = vb.vbPopFrontString();
                    auto offset = vb.vbPopFrontInt32();
                    auto len = vb.vbPopFrontInt32() - 1; // Remove 1 as the files are padded with one 0
                    imports.append(qMakePair(name, data.mid(offset, len)));
                }
            }
        }

        data = data.left(end);
    }

    return qMakePair(QString::fromUtf8(data), imports);
}

bool CodeLoader::lispUpload(VByteArray vb)
{
    quint16 crc = Packet::crc16((const unsigned char*)vb.constData(), uint32_t(vb.size()));
    VByteArray data;
    data.vbAppendUint32(vb.size() - 2);
    data.vbAppendUint16(crc);
    data.append(vb);

    if (!lispCheckSize(vb.size())) {
        return false;
    }

    auto waitWriteRes = [this](quint32 expectedOffset) {
        int res = -10;

        QEventLoop loop;
        QTimer timeoutTimer;
        timeoutTimer.setSingleShot(true);
        timeoutTimer.start(1000);
        auto conn = connect(mVesc->commands(), &Commands::lispWriteCodeRx,
                            [&res,&loop,expectedOffset](bool erRes, quint32 offset) {
            if (offset == expectedOffset) {
                res = erRes ? 1 : -1;
                loop.quit();
            }
        });

        connect(&timeoutTimer, SIGNAL(timeout()), &loop, SLOT(quit()));
        loop.exec();

        disconnect(conn);
        return res;
    };

    auto writeChunk = [this, waitWriteRes](QByteArray data, quint32 offset) {
        int tries = 5;
        int res = -10;
        while (tries > 0) {
            mVesc->commands()->lispWriteCode(data, offset);
            if ((res = waitWriteRes(offset)) >= 0) {
                return res;
            }
            tries--;
        }

        return res;
    };

    mVesc->holdBleHighPriority();
    auto releaseBleGuard = qScopeGuard([this] { mVesc->releaseBleHighPriority(); });

    auto sizeTotal = data.size();
    quint32 offset = 0;
    bool ok = true;
    mAbortDownloadUpload = false;
    while (data.size() > 0 && !mAbortDownloadUpload) {
        const int chunkSize = 384;
        int sz = data.size() > chunkSize ? chunkSize : data.size();

        if (writeChunk(data.mid(0, sz), offset) < 0) {
            mVesc->emitMessageDialog(tr("Upload Code"), tr("Write failed"), false);
            ok = false;
            break;
        }

        emit lispUploadProgress(sizeTotal - data.size(), sizeTotal);

        offset += sz;
        data.remove(0, sz);
    }

    if (mAbortDownloadUpload) {
        ok = false;
    }

    emit lispUploadProgress(sizeTotal, sizeTotal);

    return ok;
}

bool CodeLoader::lispCheckSize(int size)
{
    // Some ESP32s have very large partition sizes. The STM32
    // has one 128k flash page. Subtract 6 bytes for fw size and crc.
    // TODO: Implement a proper size check.
    auto fwParams = mVesc->getLastFwRxParams();
    int max_size = 1024 * 1024 * 8 - 6;
    if (fwParams.hwType == HW_TYPE_VESC) {
        max_size = 1024 * 128 - 6;
    }

    if (size + 6 > max_size) {
        mVesc->emitMessageDialog(tr("Upload Code"), tr("Not enough space"), false);
        return false;
    }

    return true;
}

bool CodeLoader::lispUploadString(QString codeStr, QString editorPath, bool reduceLisp)
{
    VByteArray vb = lispPackImports(codeStr, editorPath, reduceLisp);
    if (lispCompileOnUpload()) {
        vb = lispCompile(vb);
    }

    if (vb.isEmpty() || !lispCheckSize(vb.size())) {
        return false;
    }

    return lispErase(vb.size() + 100) && lispUpload(vb);
}

bool CodeLoader::lispUploadFromPath(QString path, bool reduceLisp)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        return false;
    }

    return lispUploadString(f.readAll(), QFileInfo(f).canonicalPath(), reduceLisp);
}

bool CodeLoader::lispStream(VByteArray vb, qint8 mode)
{
    if (!mVesc->isPortConnected()) {
        mVesc->emitMessageDialog(tr("Stream code"), tr("Not Connected"), false);
        return false;
    }

    auto waitWriteRes = [this]() {
        int res = -10;

        QEventLoop loop;
        QTimer timeoutTimer;
        timeoutTimer.setSingleShot(true);
        timeoutTimer.start(4000);
        auto conn = connect(mVesc->commands(), &Commands::lispStreamCodeRx,
                            [&res,&loop](qint32 offset, qint16 result) {
            (void)offset;
            res = result;
            loop.quit();
        });

        connect(&timeoutTimer, SIGNAL(timeout()), &loop, SLOT(quit()));
        loop.exec();

        disconnect(conn);
        return res;
    };

    mVesc->holdBleHighPriority();
    auto releaseBleGuard = qScopeGuard([this] { mVesc->releaseBleHighPriority(); });

    qint32 offset = 0;
    qint32 size_tot = vb.size();
    bool ok = true;
    while (vb.size() > 0) {
        const int chunkSize = 384;
        int sz = vb.size() > chunkSize ? chunkSize : vb.size();

        mVesc->commands()->lispStreamCode(vb.mid(0, sz), offset, size_tot, mode);
        auto writeRes = waitWriteRes();
        if (writeRes != 0) {
            mVesc->emitMessageDialog(tr("Stream Code"), tr("Stream failed. Result: %1").arg(writeRes), false);
            ok = false;
            break;
        }

        offset += sz;
        vb.remove(0, sz);
    }

    return ok;
}

bool CodeLoader::lispStreamString(QString str, qint8 mode)
{
    auto expanded = CToLisp::expandBlocks(str);
    if (!expanded.error.isEmpty()) {
        if (mVesc) {
            mVesc->emitMessageDialog(tr("C Code"), tr("Line %1: %2").arg(expanded.errorLine).arg(expanded.error), false);
        }
        return false;
    }
    return lispStream(expanded.lisp.toUtf8(), mode);
}

QString CodeLoader::lispRead(QWidget *parent, QString &lispPath)
{
    if (!mVesc->isPortConnected()) {
        mVesc->emitMessageDialog(tr("Read code"), tr("Not Connected"), false);
        return "";
    }

    QByteArray lispData;
    int lenLispLast = 0;
    auto conn = connect(mVesc->commands(), &Commands::lispReadCodeRx,
                        [&](int lenLisp, int ofsLisp, QByteArray data) {
        if (lispData.size() <= ofsLisp) {
            lispData.append(data);
        }
        lenLispLast = lenLisp;
    });

    auto getLispChunk = [&](int size, int offset, int tries, int timeout) {
        bool res = false;

        for (int j = 0;j < tries;j++) {
            mVesc->commands()->lispReadCode(size, offset);
            res = Utility::waitSignal(mVesc->commands(), SIGNAL(lispReadCodeRx(int,int,QByteArray)), timeout);
            if (res) {
                break;
            }
        }
        return res;
    };

    QString res = "";
    mAbortDownloadUpload = false;

    if (getLispChunk(10, 0, 5, 1500)) {
        while (lispData.size() < lenLispLast && !mAbortDownloadUpload) {
            int dataLeft = lenLispLast - lispData.size();
            if (!getLispChunk(dataLeft > 400 ? 400 : dataLeft, lispData.size(), 5, 1500)) {
                break;
            }

            emit lispUploadProgress(lispData.size(), lenLispLast);
        }

        if (mAbortDownloadUpload) {
            disconnect(conn);
            return res;
        }

        if (lispData.size() == lenLispLast) {
            auto unpacked = lispUnpackImports(lispData);

            res = unpacked.first;
            auto num_imports = unpacked.second.length();

            if (num_imports > 0) {
                auto reply = QMessageBox::warning(parent,
                                                  tr("Imports"),
                                                  tr("%1 imports found. Do you want to save them as files?").arg(num_imports),
                                                  QMessageBox::Yes | QMessageBox::No);

                QMap<QString, QString> importPaths;
                foreach (auto line, res.split('\n')) {
                    QString path;
                    QString tag;
                    bool isInvalid;
                    if (getImportFromLine(line, path, tag, isInvalid)) {
                        if (!isInvalid) {
                            importPaths.insert(tag, path);
                        }
                    }
                }

                if (reply == QMessageBox::Yes) {
                    QString dirName = QFileDialog::getExistingDirectory(parent, tr("Choose Directory"));

                    if (!dirName.isEmpty()) {
                        QFile fileLisp(dirName + "/From VESC.lbm");
                        if (!fileLisp.exists()) {
                            if (fileLisp.open(QIODevice::WriteOnly)) {
                                fileLisp.write(res.toUtf8());
                                fileLisp.close();
                                lispPath = QFileInfo(fileLisp).canonicalFilePath();
                            }
                        }

                        foreach (auto i, unpacked.second) {
                            QString fileName = dirName + "/" + i.first + ".bin";

                            if (importPaths.contains(i.first)) {
                                const auto &path = importPaths[i.first];

                                if (!path.startsWith("/") &&
                                        !path.startsWith("\\") &&
                                        !path.startsWith("pkg::") &&
                                        !path.startsWith("pkg@")) {
                                    fileName = dirName + "/" + path;
                                }
                            }

                            QFile file(fileName);
                            QFileInfo fi(file);
                            QDir().mkpath(fi.path());

                            if (file.exists()) {
                                auto reply = QMessageBox::question(parent,
                                                                   tr("Replace File"),
                                                                   tr("File %1 exists. Do you want to replace it?").arg(i.first));

                                if (reply != QMessageBox::Yes) {
                                    continue;
                                }
                            }

                            if (!file.open(QIODevice::WriteOnly)) {
                                QMessageBox::critical(parent, tr("Save Import"),
                                                      "Could not open\n" + file.fileName() + "\nfor writing");
                                disconnect(conn);
                                return QByteArray();
                            }

                            file.write(i.second);
                            file.close();
                        }
                    }
                }
            }

            return res;
        }
    }

    mVesc->emitMessageDialog(tr("Get LispBM"),
                             tr("Could not read LispBM code"),
                             false);

    disconnect(conn);

    return "";
}

QVariantMap CodeLoader::lispReadWithPath()
{
    QVariantMap res;
    QString path = "From VESC";
    QString code = lispRead(nullptr, path);
    res.insert("path", path);
    res.insert("code", code);
    return res;
}

bool CodeLoader::qmlErase(int size)
{
    if (!mVesc) {
        return false;
    }

    if (!mVesc->isPortConnected()) {
        mVesc->emitMessageDialog(tr("Erase Qml"), tr("Not Connected"), false);
        return false;
    }

    auto waitEraseRes = [this]() {
        int res = -10;

        QEventLoop loop;
        QTimer timeoutTimer;
        timeoutTimer.setSingleShot(true);
        timeoutTimer.start(6000);
        auto conn = connect(mVesc->commands(), &Commands::eraseQmluiResReceived,
                            [&res,&loop](bool erRes) {
            res = erRes ? 1 : -1;
            loop.quit();
        });

        connect(&timeoutTimer, SIGNAL(timeout()), &loop, SLOT(quit()));
        loop.exec();

        disconnect(conn);
        return res;
    };

    mVesc->commands()->qmlUiErase(size);

    int erRes = waitEraseRes();
    if (erRes != 1) {
        QString msg = "Unknown failure";

        if (erRes == -10) {
            msg = "Erase timed out";
        } else if (erRes == -1) {
            msg = "Erasing QMLUI failed";
        }

        mVesc->emitMessageDialog(tr("Erase Qml"), msg, false);
        return false;
    }

    return true;
}

QByteArray CodeLoader::qmlCompress(QString script)
{
    script.prepend("import \"qrc:/mobile\";");
    script.prepend("import Vedder.vesc.vescinterface 1.0;");
    return qCompress(script.toUtf8(), 9);
}

bool CodeLoader::qmlCheckSize(int size)
{
    // Add 2 bytes for the flags and 6 bytes for size and crc
    if (size + 8 > (1024 * 120)) {
        mVesc->emitMessageDialog(tr("Upload Qml"), tr("Not enough space"), false);
        return false;
    }

    return true;
}

bool CodeLoader::qmlUpload(QByteArray script, bool isFullscreen)
{
    auto waitWriteRes = [this](quint32 expectedOffset) {
        int res = -10;

        QEventLoop loop;
        QTimer timeoutTimer;
        timeoutTimer.setSingleShot(true);
        timeoutTimer.start(1000);
        auto conn = connect(mVesc->commands(), &Commands::writeQmluiResReceived,
                            [&res,&loop,expectedOffset](bool erRes, quint32 offset) {
            if (offset == expectedOffset) {
                res = erRes ? 1 : -1;
                loop.quit();
            }
        });

        connect(&timeoutTimer, SIGNAL(timeout()), &loop, SLOT(quit()));
        loop.exec();

        disconnect(conn);
        return res;
    };

    auto writeChunk = [this, waitWriteRes](QByteArray data, quint32 offset) {
        int tries = 5;
        int res = -10;
        while (tries > 0) {
            mVesc->commands()->qmlUiWrite(data, offset);
            if ((res = waitWriteRes(offset)) >= 0) {
                return res;
            }
            tries--;
        }

        return res;
    };

    VByteArray vb;
    vb.vbAppendUint16(isFullscreen ? 2 : 1);
    vb.append(script);
    quint16 crc = Packet::crc16((const unsigned char*)vb.constData(),
                                uint32_t(vb.size()));
    VByteArray data;
    data.vbAppendUint32(vb.size() - 2);
    data.vbAppendUint16(crc);
    data.append(vb);

    if (!qmlCheckSize(script.size())) {
        return false;
    }

    mVesc->holdBleHighPriority();
    auto releaseBleGuard = qScopeGuard([this] { mVesc->releaseBleHighPriority(); });

    quint32 offset = 0;
    bool ok = true;
    auto sizeTotal = data.size();
    mAbortDownloadUpload = false;
    while (data.size() > 0 && !mAbortDownloadUpload) {
        const int chunkSize = 384;
        int sz = data.size() > chunkSize ? chunkSize : data.size();

        if (writeChunk(data.mid(0, sz), offset) < 0) {
            mVesc->emitMessageDialog(tr("Upload Qml"), tr("Qml write failed"), false);
            ok = false;
            break;
        }

        emit qmlUploadProgress(sizeTotal - data.size(), sizeTotal);

        offset += sz;
        data.remove(0, sz);
    }

    emit qmlUploadProgress(sizeTotal, sizeTotal);

    if (mAbortDownloadUpload) {
        ok = false;
    }

    return ok;
}

/**
 * @brief CodeLoader::qmlUploadSize
 * The size of the QML UI of a package when uploaded to the VESC.
 *
 * @return
 * The size in bytes, 0 if the package has no QML UI.
 */
int CodeLoader::qmlUploadSize(const VescPackage &pkg)
{
    if (!pkg.qmlBundle.isEmpty()) {
        return pkg.qmlBundle.size();
    }

    if (!pkg.qmlFile.isEmpty()) {
        return qmlCompress(pkg.qmlFile).size();
    }

    return 0;
}

/**
 * @brief CodeLoader::readPackageQml
 * Reads the QML UI of a package.
 *
 * @param path
 * A QML file, which is stored as a single-file UI, or a directory, which is
 * packed into a QML bundle with main.qml as the UI that gets loaded.
 *
 * @param pkg
 * The package to store the UI in.
 *
 * @param error
 * Set to the reason of the failure, if any.
 *
 * @return
 * True on success.
 */
bool CodeLoader::readPackageQml(const QString &path, VescPackage &pkg, QString *error)
{
    if (QFileInfo(path).isDir()) {
        pkg.qmlFile.clear();
        pkg.qmlBundle = QmlBundle::pack(path, error);
        return !pkg.qmlBundle.isEmpty();
    }

    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error) {
            *error = tr("Could not open QML file \"%1\" for reading.").arg(path);
        }
        return false;
    }

    pkg.qmlBundle.clear();
    pkg.qmlFile = QString::fromUtf8(f.readAll());
    return true;
}

QByteArray CodeLoader::packVescPackage(VescPackage pkg)
{
    VByteArray data;

    data.vbAppendString("VESC Packet");

    if (!pkg.name.isEmpty()) {
        auto dataRaw = pkg.name.toUtf8();
        data.vbAppendString("name");
        data.vbAppendInt32(dataRaw.size());
        data.append(dataRaw);
    }

    if (!pkg.description.isEmpty()) {
        auto dataRaw = pkg.description.toUtf8();
        data.vbAppendString("description");
        data.vbAppendInt32(dataRaw.size());
        data.append(dataRaw);
    }

    if (!pkg.description_md.isEmpty()) {
        auto dataRaw = pkg.description_md.toUtf8();
        data.vbAppendString("description_md");
        data.vbAppendInt32(dataRaw.size());
        data.append(dataRaw);
    }

    if (!pkg.lispData.isEmpty()) {
        data.vbAppendString("lispData");
        data.vbAppendInt32(pkg.lispData.size());
        data.append(pkg.lispData);
    }

    if (!pkg.qmlFile.isEmpty()) {
        auto dataRaw = pkg.qmlFile.toUtf8();
        data.vbAppendString("qmlFile");
        data.vbAppendInt32(dataRaw.size());
        data.append(dataRaw);
    }

    if (!pkg.qmlBundle.isEmpty()) {
        data.vbAppendString("qmlBundle");
        data.vbAppendInt32(pkg.qmlBundle.size());
        data.append(pkg.qmlBundle);
    }

    if (!pkg.pkgDescQml.isEmpty()) {
        auto dataRaw = pkg.pkgDescQml.toUtf8();
        data.vbAppendString("pkgDescQml");
        data.vbAppendInt32(dataRaw.size());
        data.append(dataRaw);
    }

    if (!pkg.icon.isEmpty()) {
        data.vbAppendString("icon");
        data.vbAppendInt32(pkg.icon.size());
        data.append(pkg.icon);
    }

    if (!pkg.iconLight.isEmpty()) {
        data.vbAppendString("iconLight");
        data.vbAppendInt32(pkg.iconLight.size());
        data.append(pkg.iconLight);
    }

    if (!pkg.images.isEmpty()) {
        VByteArray images;
        for (auto it = pkg.images.constBegin(); it != pkg.images.constEnd(); ++it) {
            const auto address = it.key().toUtf8();
            images.vbAppendInt32(address.size());
            images.append(address);
            images.vbAppendInt32(it.value().size());
            images.append(it.value());
        }
        data.vbAppendString("images");
        data.vbAppendInt32(images.size());
        data.append(images);
    }

    data.vbAppendString("qmlIsFullscreen");
    data.vbAppendInt32(1);
    data.vbAppendInt8(pkg.qmlIsFullscreen);

    return qCompress(data, 9);
}

VescPackage CodeLoader::unpackVescPackage(QByteArray data)
{
    VescPackage pkg;
    VByteArray vb(qUncompress(data));

    // Yes, packet is a typo and should say package...
    // That does not matter in practice and changing that now breaks
    // compatibility.
    if (vb.vbPopFrontString() != "VESC Packet") {
        qWarning() << "Invalid VESC Package";
        return pkg;
    }

    pkg.compressedData = data;

    while (!vb.isEmpty()) {
        QString name = vb.vbPopFrontString();

        if (name.isEmpty()) {
            qWarning() << "Empty name";
            break;
        }

        if (name == "name") {
            auto len = vb.vbPopFrontInt32();
            auto dataRaw = vb.left(len);
            vb.remove(0, len);
            pkg.name = QString::fromUtf8(dataRaw);
            pkg.loadOk = true;
        } else if (name == "description") {
            auto len = vb.vbPopFrontInt32();
            auto dataRaw = vb.left(len);
            vb.remove(0, len);
            pkg.description = QString::fromUtf8(dataRaw);
            pkg.loadOk = true;
        } else if (name == "description_md") {
            auto len = vb.vbPopFrontInt32();
            auto dataRaw = vb.left(len);
            vb.remove(0, len);
            pkg.description_md = QString::fromUtf8(dataRaw);
            pkg.loadOk = true;
        } else if (name == "lispData") {
            auto len = vb.vbPopFrontInt32();
            auto dataRaw = vb.left(len);
            vb.remove(0, len);
            pkg.lispData = dataRaw;
            pkg.loadOk = true;
        } else if (name == "qmlFile") {
            auto len = vb.vbPopFrontInt32();
            auto dataRaw = vb.left(len);
            vb.remove(0, len);
            pkg.qmlFile = QString::fromUtf8(dataRaw);
            pkg.loadOk = true;
        } else if (name == "qmlBundle") {
            auto len = vb.vbPopFrontInt32();
            pkg.qmlBundle = vb.left(len);
            vb.remove(0, len);
            pkg.loadOk = true;
        } else if (name == "qmlIsFullscreen") {
            vb.vbPopFrontInt32(); // Discard length
            pkg.qmlIsFullscreen = vb.vbPopFrontInt8();
        } else if (name == "pkgDescQml") {
            auto len = vb.vbPopFrontInt32();
            auto dataRaw = vb.left(len);
            vb.remove(0, len);
            pkg.pkgDescQml = QString::fromUtf8(dataRaw);
            pkg.loadOk = true;
        } else if (name == "icon") {
            auto len = vb.vbPopFrontInt32();
            auto dataRaw = vb.left(len);
            vb.remove(0, len);
            pkg.icon = dataRaw;
            pkg.loadOk = true;
        } else if (name == "iconLight") {
            auto len = vb.vbPopFrontInt32();
            auto dataRaw = vb.left(len);
            vb.remove(0, len);
            pkg.iconLight = dataRaw;
            pkg.loadOk = true;
        } else if (name == "images") {
            auto len = vb.vbPopFrontInt32();
            VByteArray images(vb.left(len));
            vb.remove(0, len);
            auto next = [&images]() {
                const auto size = images.size() < 4 ? 0 : qBound(0, images.vbPopFrontInt32(), int(images.size()));
                const QByteArray res = images.left(size);
                images.remove(0, size);
                return res;
            };
            while (images.size() >= 8) {
                const auto address = QString::fromUtf8(next());
                pkg.images.insert(address, next());
            }
            pkg.loadOk = true;
        } else {
            // Unknown identifier, skip
            auto len = vb.vbPopFrontInt32();
            vb.remove(0, len);
        }
    }

    return pkg;
}

VescPackage CodeLoader::unpackVescPackageFromPath(QString path)
{
    if (path.startsWith("file:/")) {
        path.remove(0, 6);
    }

    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (mVesc) {
            mVesc->emitMessageDialog(tr("Unpack VESC Package"),
                                     tr("Could not open package file for reading."),
                                     false, false);
        }

        return VescPackage();
    }

    auto pkg = unpackVescPackage(f.readAll());

    if (!pkg.loadOk) {
        if (mVesc) {
            mVesc->emitMessageDialog(tr("Unpack VESC Package"),
                                     tr("Invalid package file."),
                                     false, false);
        }
    }

    return pkg;
}

bool CodeLoader::installVescPackage(VescPackage pkg)
{
    if (!pkg.loadOk) {
        mVesc->emitMessageDialog(tr("Write Package"), tr("Package is not valid."), false);
        return false;
    }

    mVesc->holdBleHighPriority();
    auto releaseBleGuard = qScopeGuard([this] { mVesc->releaseBleHighPriority(); });

    if (!pkg.lispData.isEmpty() && lispCompileOnUpload()) {
        pkg.lispData = lispCompile(pkg.lispData);
    }

    bool res = true;
    QByteArray qmlData;

    // A bundle is uploaded as is. When a package has both, which packages built
    // by VESC Tool never do, the bundle is preferred.
    if (!pkg.qmlBundle.isEmpty()) {
        qmlData = pkg.qmlBundle;
    } else if (!pkg.qmlFile.isEmpty()) {
        qmlData = qmlCompress(pkg.qmlFile);
    }

    qint64 lispSize = pkg.lispData.size();
    qint64 qmlSize  = qmlData.size();
    qint64 totalBytes = lispSize + qmlSize;

    if ((qmlSize > 0 && !qmlCheckSize(qmlSize)) || (lispSize > 0 && !lispCheckSize(lispSize))) {
        return false;
    }

    emit pkgInstallProgress(0, totalBytes);

    auto connQml = connect(this, &CodeLoader::qmlUploadProgress,
                           [this, totalBytes](qint64 bytes, qint64) {
                               emit pkgInstallProgress(bytes, totalBytes);
                           });

    if (!qmlData.isEmpty()) {
        res = qmlErase(qmlData.size() + 100);

        if (res) {
            res = qmlUpload(qmlData, pkg.qmlIsFullscreen);
        }
    } else {
        if (mVesc && mVesc->isPortConnected() && mVesc->getLastFwRxParams().hasQmlApp) {
            res = qmlErase(16);
        }
    }

    disconnect(connQml);

    if (!res) {
        emit pkgInstallProgress(totalBytes, totalBytes);
        return res;
    }

    auto connLisp = connect(this, &CodeLoader::lispUploadProgress,
                            [this, qmlSize, totalBytes](qint64 bytes, qint64) {
                                emit pkgInstallProgress(qmlSize + bytes, totalBytes);
                            });

    if (!pkg.lispData.isEmpty()) {
        res = lispErase(pkg.lispData.size() + 100);

        if (res) {
            res = lispUpload(VByteArray(pkg.lispData));

            if (res) {
                mVesc->commands()->lispSetRunning(1);
            }
        }
    } else {
        res = lispErase(16);
    }

    disconnect(connLisp);
    emit pkgInstallProgress(totalBytes, totalBytes);

    Utility::sleepWithEventLoop(500);
    mVesc->reloadFirmware();

    return res;
}

bool CodeLoader::installVescPackage(QByteArray data)
{
    return installVescPackage(unpackVescPackage(data));
}

bool CodeLoader::installVescPackageFromPath(QString path)
{
    if (path.startsWith("file:/")) {
        path.remove(0, 6);
    }

    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        mVesc->emitMessageDialog(tr("Write Package"),
                                 tr("Could not open package file for reading."),
                                 false, false);
        return false;
    }

    return installVescPackage(f.readAll());
}

int CodeLoader::mPackageArchiveLoads = 0;

bool CodeLoader::loadPackageArchiveResource()
{
    QString appDataLoc = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QString path = appDataLoc + "/vesc_pkg_all.rcc";
    // Not there when update_packages.sh was not run before the build
    QString builtIn = ":/vesc_pkg_all.rcc";

    if(!QDir(appDataLoc).exists()) {
            QDir().mkpath(appDataLoc);
    }

    // Never both, as packages that the newer one no longer has would still be found in the other one
    QResource::unregisterResource(path);
    QResource::unregisterResource(builtIn);
    mPackageArchiveLoads++;

    bool isNewer = QFileInfo(path).lastModified() > QFileInfo(builtIn).lastModified();
    return (isNewer && QResource::registerResource(path)) || QResource::registerResource(builtIn);
}

QVariantList CodeLoader::reloadPackageArchive()
{
    QList<VescPackage> resList;
    QString pkgDir = "://vesc_packages";

    if (QDir(pkgDir).exists()) {
        QDirIterator it(pkgDir);
        while (it.hasNext()) {
            QFileInfo fi(it.next());

            QDirIterator it2(fi.absoluteFilePath());
            while (it2.hasNext()) {
                QFileInfo fi2(it2.next());

                if (fi2.absoluteFilePath().toLower().endsWith(".vescpkg")) {
                    QString name = fi2.fileName();
                    QFile f(fi2.absoluteFilePath());
                    if (f.open(QIODevice::ReadOnly)) {
                        auto pkg = unpackVescPackage(f.readAll());
                        name = pkg.name;
                        pkg.isLibrary = fi2.absoluteFilePath().startsWith("://vesc_packages/lib_");
                        resList.append(pkg);
                    }
                }
            }
        }
    }

    std::sort(resList.begin(), resList.end(), [](const VescPackage& a, const VescPackage& b) {
        return a.name.toLower() < b.name.toLower();
    });

    QVariantList res;
    foreach (auto pkg, resList) {
        res.append(QVariant::fromValue(pkg));
    }

    return res;
}

bool CodeLoader::downloadPackageArchive()
{
    QString appDataLoc = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QString error = Utility::downloadResource(Urls::packages, appDataLoc + "/vesc_pkg_all.rcc",
                                              [this](qint64 bytesReceived, qint64 bytesTotal) {
        emit downloadProgress(bytesReceived, bytesTotal);
    });

    return loadPackageArchiveResource() && error.isEmpty();
}

/**
 * @brief CodeLoader::installPackageArchive
 * Use a package archive that was built on this computer, until the archive is downloaded again.
 *
 * @param path
 * The archive. It is only used when all packages in it can be read.
 *
 * @param packages
 * Gets the number of packages in it.
 *
 * @return
 * What went wrong, or an empty string when the archive is installed.
 */
QString CodeLoader::installPackageArchive(QString path, int *packages)
{
    QFile archive(path);
    if (!archive.open(QIODevice::ReadOnly)) {
        return tr("Could not open %1").arg(path);
    }
    const QByteArray data = archive.readAll();
    archive.close();

    // Loaded in a place of its own first, so that the archive from before stays when something is wrong with this one
    const QString root = "/install_package_archive";
    if (!QResource::registerResource(path, root)) {
        return tr("%1 is not a resource file that this VESC Tool can read").arg(path);
    }
    int num = 0;
    QStringList bad;
    QDirIterator it(":" + root + "/vesc_packages", {"*.vescpkg"}, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        QFile f(it.next());
        if (f.open(QIODevice::ReadOnly) && unpackVescPackage(f.readAll()).loadOk) {
            num++;
        } else {
            bad.append(f.fileName().mid(root.size() + 2));
        }
    }
    QResource::unregisterResource(path, root);

    if (!bad.isEmpty()) {
        return tr("Could not read %1").arg(bad.join(", "));
    }
    if (num == 0) {
        return tr("There are no packages in %1").arg(path);
    }
    if (packages) {
        *packages = num;
    }

    QString appDataLoc = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(appDataLoc);
    QSaveFile file(appDataLoc + "/vesc_pkg_all.rcc");
    if (!file.open(QIODevice::WriteOnly)) {
        return tr("Could not open local file");
    }
    file.write(data);
    QString error = Utility::replaceResource(file);
#ifdef Q_OS_WIN
    if (!error.isEmpty()) {
        error += ". " + tr("Close VESC Tool first if it is open.");
    }
#endif
    return error;
}

QStringList CodeLoader::lispDocPaths()
{
    // Earlier files take priority when several document the same name
    const QString reference = "documentation:reference/lispbm";
    QStringList names({"README.md", "lbmref.md", "dynref.md", "displayref.md", "ttfref.md"});
    names += QDir(reference).entryList({"*.md"}, QDir::Files, QDir::Name);
    names.removeDuplicates();

    QStringList res;
    for (const auto &name: names) {
        res.append(reference + "/" + name);
    }

    // The pages about controllers have the functions that only those have, in the same format. The one about the pins of
    // the VESC Express has none, and is only for the help.
    const QString pages = "documentation:controllers";
    for (const auto &name: QDir(pages).entryList({"*.md"}, QDir::Files, QDir::Name)) {
        if (name != "README.md" && name != "vesc-express-pins.md") {
            res.append(pages + "/" + name);
        }
    }
    return res;
}

void CodeLoader::abortDownloadUpload()
{
    mAbortDownloadUpload = true;
}

bool CodeLoader::createPackageFromDescription(QString path, VescPackage *pkgRes, bool reduceLisp)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        qWarning() << "Could not open package description file.";
        return false;
    }

    QString qmlData = QString::fromUtf8(f.readAll());
    f.close();

    QQmlEngine *engine = new QQmlEngine(this);
    QQmlComponent component(engine);
    component.setData(qmlData.toUtf8(), QUrl());
    QQuickItem *qmlItem = qobject_cast<QQuickItem*>(component.create());

    if (!qmlItem) {
        qWarning() << "Loading QML package description failed";
        qWarning() << component.errorString();
        engine->deleteLater();
        return false;
    }

    VescPackage pkg;
    pkg.pkgDescQml = qmlData;

    bool result = true;
    QString pkgOutput = "";

    auto prop = qmlItem->property("pkgName");
    if (prop.isValid()) {
        pkg.name = prop.toString();
        qDebug() << "Package name found:" << pkg.name;
    }

    prop = qmlItem->property("pkgDescriptionMd");
    if (prop.isValid()) {
        auto mdPath = prop.toString();

        if (!mdPath.isEmpty()) {
            QFile f(mdPath);
            if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
                qWarning() << "Could not open markdown file.";
                result = false;
            }

            QString desc = QString::fromUtf8(f.readAll());
            f.close();

            qDebug() << "Package description found!";
            pkg.description_md = desc;
            pkg.addImages(QFileInfo(mdPath).absolutePath());
        }
    }

    prop = qmlItem->property("pkgLisp");
    if (prop.isValid()) {
        auto lispPath = prop.toString();

        if (!lispPath.isEmpty()) {
            QFile f(lispPath);
            if (f.open(QIODevice::ReadOnly)) {
                QFileInfo fi(f);
                pkg.lispData = lispPackImports(f.readAll(), fi.canonicalPath(), reduceLisp);

                // Empty array means an error. Otherwise, lispPackImports() always returns data.
                if (pkg.lispData.isEmpty()) {
                    qWarning() << "Errors when processing LispBM imports.";
                    result = false;
                }

                f.close();

                qDebug() << "Package LispBM found and parsed!";
            } else {
                qWarning() << "Could not open LispBM file.";
                result = false;
            }
        }
    }

    prop = qmlItem->property("pkgQml");
    if (prop.isValid()) {
        auto qmlPath = prop.toString();

        if (!qmlPath.isEmpty()) {
            QString error;
            if (readPackageQml(qmlPath, pkg, &error)) {
                qDebug() << "Package qml found!";
            } else {
                qWarning().noquote() << "Could not read qml:" << error;
                result = false;
            }
        }
    }

    prop = qmlItem->property("icon");
    if (prop.isValid()) {
        auto iconPath = prop.toString();

        if (!iconPath.isEmpty()) {
            QFile f(iconPath);
            if (f.open(QIODevice::ReadOnly)) {
                pkg.icon = f.readAll();
                f.close();
                qDebug() << "Package icon found!";
            } else {
                qWarning() << "Could not open icon file.";
                result = false;
            }
        }
    }

    prop = qmlItem->property("iconLight");
    if (prop.isValid()) {
        auto iconPath = prop.toString();

        if (!iconPath.isEmpty()) {
            QFile f(iconPath);
            if (f.open(QIODevice::ReadOnly)) {
                pkg.iconLight = f.readAll();
                f.close();
                qDebug() << "Package icon found!";
            } else {
                qWarning() << "Could not open icon file.";
                result = false;
            }
        }
    }

    prop = qmlItem->property("pkgQmlIsFullscreen");
    if (prop.isValid()) {
        pkg.qmlIsFullscreen = prop.toBool();
        qDebug() << "QML fullscreen:" << pkg.qmlIsFullscreen;
    }

    prop = qmlItem->property("pkgOutput");
    if (prop.isValid()) {
        pkgOutput = prop.toString();
    }

    if (pkgOutput.isEmpty()) {
        qWarning() << "No package output specified";
        result = false;
    } else if (result) {
        QFile file(pkgOutput);
        if (file.open(QIODevice::WriteOnly)) {
            file.write(packVescPackage(pkg));
            file.close();
            qDebug() << "Package saved as" << pkgOutput;

            const int flashBlockSize = 128 * 1024;

            int compressedQmlSize = qmlUploadSize(pkg);
            if (compressedQmlSize > 0) {
                qDebug().noquote() << QString("Compressed QML size : %1 / %2 bytes (%3%)")
                            .arg(compressedQmlSize).arg(flashBlockSize)
                            .arg(100.0 * compressedQmlSize / flashBlockSize, 0, 'f', 1);
            }

            if (!pkg.lispData.isEmpty()) {
                int lispSize = pkg.lispData.size();
                qDebug().noquote() << QString("Lisp data size      : %1 / %2 bytes (%3%)")
                            .arg(lispSize).arg(flashBlockSize)
                            .arg(100.0 * lispSize / flashBlockSize, 0, 'f', 1);
            }
        } else {
            qWarning() << QString("Could not open %1 for writing.").arg(pkgOutput);
            result = false;
        }
    }

    engine->deleteLater();

    if (pkgRes != nullptr) {
        *pkgRes = pkg;
    }

    return result;
}

bool CodeLoader::shouldShowPackage(VescPackage pkg)
{
    if (!mVesc) {
        return true;
    }

    if (!mVesc->isPortConnected()) {
        return true;
    }

    return shouldShowPackageFromRxpReuseEngine(pkg, mVesc->getLastFwRxParams());
}

bool CodeLoader::shouldShowPackageFromRxpReuseEngine(VescPackage pkg, FW_RX_PARAMS rxp, bool *runOk)
{
    bool res = true;
    if (!pkg.pkgDescQml.isEmpty()) {
        if (mQmlEngine == nullptr) {
            mQmlEngine = new QQmlEngine(this);
        }

        QQmlComponent component(mQmlEngine);
        component.setData(pkg.pkgDescQml.toUtf8(), QUrl());
        QQuickItem *qmlItem = qobject_cast<QQuickItem*>(component.create());

        if (qmlItem == nullptr) {
            qWarning() << "Failed to run isCompatible because qmlItem could not be created";
            return res;
        }

        QVariant returnedValue;
        QMetaObject::invokeMethod(qmlItem,
                                  "isCompatible",
                                  Q_RETURN_ARG(QVariant, returnedValue),
                                  Q_ARG(QVariant, QVariant::fromValue(rxp)));

        qmlItem->deleteLater();

        if (runOk != nullptr) {
            *runOk = returnedValue.isValid();
        }

        if (returnedValue.isValid()) {
            res = returnedValue.toBool();
        } else {
            qWarning() << "Failed to run isCompatible from package" << pkg.name;
        }
    }

    return res;
}

bool CodeLoader::shouldShowPackageFromRxp(VescPackage pkg, FW_RX_PARAMS rxp, bool *runOk)
{
    bool res = true;
    if (!pkg.pkgDescQml.isEmpty()) {
        QQmlEngine *engine = new QQmlEngine();
        QQmlComponent component(engine);
        component.setData(pkg.pkgDescQml.toUtf8(), QUrl());
        QQuickItem *qmlItem = qobject_cast<QQuickItem*>(component.create());

        if (qmlItem == nullptr) {
            qWarning() << "Failed to run isCompatible because qmlItem could not be created";
            engine->deleteLater();
            return res;
        }

        QVariant returnedValue;
        QMetaObject::invokeMethod(qmlItem,
                                  "isCompatible",
                                  Q_RETURN_ARG(QVariant, returnedValue),
                                  Q_ARG(QVariant, QVariant::fromValue(rxp)));

        qmlItem->deleteLater();
        engine->deleteLater();

        if (runOk != nullptr) {
            *runOk = returnedValue.isValid();
        }

        if (returnedValue.isValid()) {
            res = returnedValue.toBool();
        } else {
            qWarning() << "Failed to run isCompatible from package" << pkg.name;
        }
    }

    return res;
}

bool CodeLoader::getImportFromLine(QString line, QString &path, QString &tag, bool &isInvalid)
{
    bool res = false;
    isInvalid = false;

    while (line.startsWith(" ")) {
        line.remove(0, 1);
    }

    while (line.startsWith("( ")) {
        line.remove(1, 1);
    }

    if (line.startsWith("(import ", Qt::CaseInsensitive)) {
        int start = line.indexOf("\"");
        int end = line.indexOf("\"", start + 1);

        if (start > 0 && end > start) {
            path = line.mid(start + 1, end - start - 1);
            // The bytecode compiler puts the first code after the import on the same line
            tag = line.mid(end + 1).section(')', 0, 0).replace("\r", "").replace(" ", "").replace("'", "");
            if (tag.indexOf(";") >= 0) {
                tag = tag.mid(0, tag.indexOf(";"));
            }
        } else {
            isInvalid = true;
        }

        res = true;
    }

    if (path.isEmpty() || tag.isEmpty()) {
        isInvalid = true;
    }

    return res;
}
