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

#ifndef CODELOADER_H
#define CODELOADER_H

#include <QObject>
#include <QDir>
#include "qqmlengine.h"
#include "vescinterface.h"
#include "datatypes.h"
#include "lispbytecode.h"

class CodeLoader : public QObject
{
    Q_OBJECT
public:
    explicit CodeLoader(QObject *parent = nullptr);

    VescInterface *vesc() const;
    Q_INVOKABLE void setVesc(VescInterface *vesc);

    Q_INVOKABLE bool lispErase(int size);
    QString reduceLispFile(QString fileData);
    Q_INVOKABLE bool lispBytecodeSupported();
    bool lispCompileOnUpload();
    // importFiles gets the file of each import tag, but not for those from packages
    QByteArray lispPackImports(QString codeStr, QString editorPath = QDir::currentPath(), bool reduceLisp = false,
                               QHash<QString, QString> *importFiles = nullptr);
    QByteArray lispPack(QString codeStr, QList<QPair<QString, QByteArray> > files);
    bool getImportFromLine(QString line, QString &path, QString &tag, bool &isInvalid);
    // Compiles the program and the imports that are Lisp code to bytecode. units gets the result of each, also
    // of those where nothing could be compiled.
    QByteArray lispCompile(QByteArray packed, QList<QPair<QString, LispBytecode> > *units = nullptr);
    QPair<QString, QList<QPair<QString, QByteArray> > > lispUnpackImports(QByteArray data);
    bool lispCheckSize(int size);
    bool lispUpload(VByteArray vb);
    Q_INVOKABLE bool lispUploadString(QString codeStr, QString editorPath = QDir::currentPath(), bool reduceLisp = false);
    Q_INVOKABLE bool lispUploadFromPath(QString path, bool reduceLisp);
    bool lispStream(VByteArray vb, qint8 mode);
    Q_INVOKABLE bool lispStreamString(QString str, qint8 mode);
    QString lispRead(QWidget *parent, QString &lispPath);
    Q_INVOKABLE QVariantMap lispReadWithPath();

    Q_INVOKABLE bool qmlErase(int size);
    QByteArray qmlCompress(QString script);
    // The firmware has 128 kB, also for the size, the CRC and the flags. Some more than the size is asked for when erasing.
    static const int qmlMaxSize = 1024 * 127;
    bool qmlCheckSize(int size);
    bool qmlUpload(QByteArray scripr, bool isFullscreen);
    int qmlUploadSize(const VescPackage &pkg);
    static bool readPackageQml(const QString &path, VescPackage &pkg, QString *error = nullptr);

    QByteArray packVescPackage(VescPackage pkg);
    VescPackage unpackVescPackage(QByteArray data);
    Q_INVOKABLE VescPackage unpackVescPackageFromPath(QString path);
    bool installVescPackage(VescPackage pkg);
    Q_INVOKABLE bool installVescPackage(QByteArray data);
    Q_INVOKABLE bool installVescPackageFromPath(QString path);

    Q_INVOKABLE static bool loadPackageArchiveResource();
    // How many times the local archive was loaded, for what keeps something of its packages
    static int packageArchiveLoads() { return mPackageArchiveLoads; }
    Q_INVOKABLE QVariantList reloadPackageArchive();
    Q_INVOKABLE bool downloadPackageArchive();
    QString installPackageArchive(QString path, int *packages = nullptr);
    static QStringList lispDocPaths();

    Q_INVOKABLE void abortDownloadUpload();

    bool createPackageFromDescription(QString path, VescPackage *pkgRes = nullptr, bool reduceLisp = false);
    Q_INVOKABLE bool shouldShowPackage(VescPackage pkg);
    Q_INVOKABLE bool shouldShowPackageFromRxpReuseEngine(VescPackage pkg, FW_RX_PARAMS rxp, bool *runOk = nullptr);
    Q_INVOKABLE static bool shouldShowPackageFromRxp(VescPackage pkg, FW_RX_PARAMS rxp, bool *runOk = nullptr);

signals:
    void downloadProgress(qint64 bytesReceived, qint64 bytesTotal);
    void lispUploadProgress(qint64 bytes, qint64 bytesTotal);
    void qmlUploadProgress(qint64 bytes, qint64 bytesTotal);
    void pkgInstallProgress(qint64 bytes, qint64 bytesTotal);

private:
    static int mPackageArchiveLoads;

    VescInterface *mVesc;
    bool mAbortDownloadUpload;
    QQmlEngine *mQmlEngine;

};

#endif // CODELOADER_H
