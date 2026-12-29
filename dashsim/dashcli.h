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

#ifndef DASHCLI_H
#define DASHCLI_H

#include <QSize>
#include <QStringList>

// Runs a simulated display with the Virtual VESC from the command line, see README.md
struct DashCli
{
    QString type;           // As in sim dash
    QString lisp;           // Code or package for the display, and for the main VESC
    QString lispMain;
    QString dataDir;        // Empty for a new display that nothing is kept from
    QString filesDir;       // The memory card of the Dash35S, an empty one without it
    QString loadQml;        // Page that is connected to the display, or the package with it
    QSize qmlSize;
    QStringList actions;    // time:action
    double time = -1.0;     // Seconds, without it 10 or until stopped with TCP
    int tcpPort = -1;
    QString serverName;     // Runs until it is stopped, and takes actions from send
    bool factoryNew = false;
    bool reduceLisp = false;
    bool compile = true;    // To bytecode
    void (*addFonts)() = nullptr; // For the page

    // 0 when nothing went wrong, 1 when it could not start and 2 for errors and limits of the display
    int run(int argc, char *argv[]);
    // Gives the actions to the simulation with that server name and prints what it prints. Same return values.
    int send(int argc, char *argv[], const QString &name);
};

#endif // DASHCLI_H
