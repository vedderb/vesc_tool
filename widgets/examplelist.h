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

#ifndef EXAMPLELIST_H
#define EXAMPLELIST_H

#include <QListWidget>

// The examples of a folder, with folders that can be opened in the same list. A filter finds the files in all of them.
class ExampleList : public QListWidget
{
    Q_OBJECT

public:
    explicit ExampleList(QWidget *parent = nullptr);
    void load(const QString &root);

public slots:
    void setFilter(const QString &filter);
    void openCurrent();

signals:
    void fileOpened(const QString &path);

protected:
    void keyPressEvent(QKeyEvent *event) override;

private:
    void openFolder(const QString &folder);
    void updateList();

    QString mRoot;
    QString mFolder; // In the root, or empty
    QString mFilter;
};

#endif // EXAMPLELIST_H
