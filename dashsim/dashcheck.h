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

#ifndef DASHCHECK_H
#define DASHCHECK_H

#include <QObject>
#include <QStringList>
#include <QVector>

/*
 * Runs code for a display in the situations that it meets on a vehicle, such as a CAN-bus that is lost. Each one is a
 * VESC Tool of its own on the command line, so they can run at the same time and next to a display that is in use.
 */
class DashCheck : public QObject
{
    Q_OBJECT
public:
    struct Case {
        QString name;
        QStringList args;    // For the command line
        bool dark = false;   // It can end without a picture
        QString picture;
        QString command;     // To run only this one
        QStringList problems;
        QStringList notes;
        QString text;        // What was printed
        bool done = false;
    };

    explicit DashCheck(QObject *parent = nullptr) : QObject(parent) {}
    // The code as for --simLisp and --simLispMain. Without the latter the ESC has the Dash ESC package when VESC Tool
    // has it. Pictures and what was printed are saved in dir. The files are the memory card for one of the cases.
    // quick only drives and presses each button once.
    void start(const QString &display, const QString &lisp, const QString &lispMain, const QString &files, const QString &dir,
               bool quick = false);
    const QVector<Case> &cases() const { return mCases; }
    bool isRunning() const { return mDone < mCases.size(); }

    static int runCli(int argc, char *argv[], const QString &display, const QString &lisp, const QString &lispMain,
                      const QString &files, const QString &dir);

signals:
    void caseDone(int ind);
    void finished();

private:
    void startNext();

    QVector<Case> mCases;
    QString mDir;
    int mStarted = 0;
    int mDone = 0;
};

#endif // DASHCHECK_H
