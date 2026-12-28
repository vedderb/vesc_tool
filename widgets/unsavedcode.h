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

#ifndef UNSAVEDCODE_H
#define UNSAVEDCODE_H

#include <QDateTime>
#include <QHash>
#include <QLockFile>
#include <QSet>
#include <QTimer>
#include <memory>

class ScriptEditor;

// Copies of the code in the editors that is not saved, so that it can be opened again when VESC Tool crashed. They are
// in the app data folder and are removed when VESC Tool is closed. Each window has a lock file there, which tells the
// others that its copies are still in use.
class UnsavedCode : public QObject
{
    Q_OBJECT
public:
    struct Copy {
        QString fileName; // Empty for code that was not in a file
        QString code;
        QDateTime time;
    };

    explicit UnsavedCode(QObject *parent = nullptr);
    ~UnsavedCode();

    void watch(ScriptEditor *editor);
    bool update();
    void remove(ScriptEditor *editor);

    // The copies of windows that do not run any more. No other window gets them until this one is closed.
    QList<Copy> findOld();
    void removeOld();

private:
    QString mDir;
    QString mId;
    QLockFile mLock;
    QTimer mTimer;
    int mNumCopies = 0;
    QSet<ScriptEditor*> mChanged;
    QHash<ScriptEditor*, QString> mPaths;
    QHash<QString, std::shared_ptr<QLockFile> > mOldLocks;
    QStringList mOldPaths;

    QString lockPath(const QString &id);
    bool write(ScriptEditor *editor);

};

#endif // UNSAVEDCODE_H
