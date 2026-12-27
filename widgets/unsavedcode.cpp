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

#include "unsavedcode.h"
#include "scripteditor.h"
#include <QDir>
#include <QStandardPaths>
#include <QTextDocument>
#include <QUuid>
#include <filesystem>

UnsavedCode::UnsavedCode(QObject *parent) : QObject(parent),
    mDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/unsaved_code"),
    mId(QUuid::createUuid().toString(QUuid::Id128)),
    mLock(lockPath(mId))
{
    mLock.setStaleLockTime(0);
    mTimer.setSingleShot(true);
    mTimer.setInterval(3000);
    connect(&mTimer, &QTimer::timeout, this, &UnsavedCode::update);
}

UnsavedCode::~UnsavedCode()
{
    for (const auto &path: std::as_const(mPaths)) {
        QFile::remove(path);
    }
}

void UnsavedCode::watch(ScriptEditor *editor)
{
    // The timer is not started again by the next change, so that there are copies during long typing too
    connect(editor->codeEditor()->document(), &QTextDocument::contentsChanged, this, [this, editor]() {
        mChanged.insert(editor);
        if (!mTimer.isActive()) {
            mTimer.start();
        }
    });
    connect(editor, &QObject::destroyed, this, [this, editor]() {
        mChanged.remove(editor);
        remove(editor);
    });
}

// Returns false if there is code that could not be copied
bool UnsavedCode::update()
{
    bool res = true;
    const auto changed = mChanged;
    for (auto editor: changed) {
        // A file that only changed on disk needs no copy
        bool modified = editor->codeEditor()->document()->isModified() || !QFileInfo::exists(editor->fileNow());
        if (!modified || !editor->hasUnsavedContent()) {
            remove(editor);
        } else if (!write(editor)) {
            res = false;
            continue;
        }
        mChanged.remove(editor);
    }
    return res;
}

// Removes the copy. Changes since the last update still get a new one.
void UnsavedCode::remove(ScriptEditor *editor)
{
    const QString path = mPaths.take(editor);
    if (!path.isEmpty()) {
        QFile::remove(path);
    }
}

QList<UnsavedCode::Copy> UnsavedCode::findOld()
{
    QList<Copy> res;
    const auto files = QDir(mDir).entryInfoList(QDir::Files, QDir::Name);
    for (const auto &fi: files) {
        const QString id = fi.fileName().section('_', 0, 0);
        if (id == mId) {
            continue;
        }

        if (!mOldLocks.contains(id)) {
            auto lock = std::make_shared<QLockFile>(lockPath(id));
            lock->setStaleLockTime(0);
            if (!lock->tryLock(0)) {
                continue;
            }
            mOldLocks.insert(id, lock);
        }

        QFile f(fi.filePath());
        if (fi.suffix().isEmpty() || !f.open(QIODevice::ReadOnly)) {
            continue; // The lock, or a copy that can hopefully be read the next time
        }

        mOldPaths.append(fi.filePath());
        const QString text = QString::fromUtf8(f.readAll());
        const auto end = text.indexOf('\n');
        if (fi.suffix() == "lisp" && end >= 2) {
            res.append({text.mid(2, end - 2), text.mid(end + 1), fi.lastModified()});
        }
    }
    return res;
}

void UnsavedCode::removeOld()
{
    for (const auto &path: std::as_const(mOldPaths)) {
        QFile::remove(path);
    }
    mOldPaths.clear();
    mOldLocks.clear();
}

QString UnsavedCode::lockPath(const QString &id)
{
    return mDir + "/" + id + "_lock";
}

// The first line is a comment with the name of the file, and the rest is the code
bool UnsavedCode::write(ScriptEditor *editor)
{
    // The lock comes before the first copy, as another window can start at any time
    if (!mLock.isLocked() && (!QDir().mkpath(mDir) || !mLock.tryLock(0))) {
        return false;
    }

    QString &path = mPaths[editor];
    if (path.isEmpty()) {
        path = mDir + "/" + mId + QString("_%1.lisp").arg(++mNumCopies, 4, 10, QChar('0'));
    }

    // The old copy stays until the new one is complete. QSaveFile does that too, but it also waits for the disk, which
    // would be noticed while typing.
    QFile f(path + ".new");
    const QByteArray data = ("; " + editor->fileNow() + "\n" + editor->codeEditor()->toPlainText()).toUtf8();
    if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size() || !f.flush()) {
        f.remove();
        return false;
    }
    f.close();

    std::error_code error;
    std::filesystem::rename(f.filesystemFileName(), QFile(path).filesystemFileName(), error);
    return !error;
}
