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

#ifndef DOCARCHIVE_H
#define DOCARCHIVE_H

#include <QCoreApplication>
#include <QDateTime>
#include <QIODevice>
#include <functional>

// The pages and examples of https://github.com/vedderb/vesc_documentation, which has a folder for each version of VESC Tool
// and the firmware. A copy is built in, and a newer one can be downloaded. Paths that start with documentation: such as
// documentation:can/README.md are in the folder for this version, in the newest of the two, and those that start with
// glossary: are in its glossary, which all versions share. Paths that start with faq: are the same for the FAQ of
// vesclabs.com, which KnowledgeBase downloads.
class DocArchive
{
    Q_DECLARE_TR_FUNCTIONS(DocArchive)

public:
    struct Version {
        QString commit;
        QDateTime date;
        bool isValid() const { return !commit.isEmpty() && date.isValid(); }
    };

    static void init();
    static Version version(const QString &dir = mRoot);
    // Is called again and again with how much is here, and returns false to stop. The size is -1 when it is not known.
    typedef std::function<bool(qint64 received, qint64 size)> Progress;

    static QString download(const Progress &progress = Progress());

private:
    static QString mRoot;

    static QString folder(const QString &dir);
    static QString newestCommit(const Progress &progress);
    static QString install(QIODevice *zip);
    static QString url();
    static QString path();
};

#endif // DOCARCHIVE_H
