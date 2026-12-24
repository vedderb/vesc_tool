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

#ifndef LISPAIMODELS_H
#define LISPAIMODELS_H

#include <QDialog>
#include <QHash>

class QRadioButton;
class QPushButton;
class QLabel;
class QProgressBar;
class QCheckBox;

// Downloads a language model to this computer for the Lisp Assistant, and chooses between it and the server in the
// settings. A download goes on when the window is closed.
class LispAiModels : public QDialog
{
    Q_OBJECT

public:
    explicit LispAiModels(QWidget *parent = nullptr);

private:
    struct Row {
        QRadioButton *use;
        QPushButton *button;
        QLabel *state;
    };

    QHash<QString, Row> mRows;
    QRadioButton *mServer;
    QCheckBox *mGpu;
    QProgressBar *mBar;
    QLabel *mStatus;

    void update();
    void clicked(const QString &id);
};

#endif // LISPAIMODELS_H
