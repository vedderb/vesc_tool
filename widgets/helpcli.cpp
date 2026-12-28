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

#include "helpcli.h"
#include "helpdialog.h"
#include "helpsearch.h"
#include "knowledgebase.h"
#include "utility.h"
#include "vescinterface.h"
#include <QApplication>
#include <QTextDocumentFragment>
#include <QTextStream>

static void print(QTextStream &out, const QVector<HelpSearch::Hit> &hits)
{
    for (const auto &h: hits) {
        out << QString::number(h.score, 'f', 2) << "\t" << h.item->section << "\t" << h.item->title << "\t" << h.item->link << "\n";
    }
}

static void print(QTextStream &out, const QVector<HelpSearch::Item> &items, QString HelpSearch::Item::*first)
{
    for (const auto &i: items) {
        out << i.*first << "\t" << i.title << "\t" << i.link << "\n";
    }
}

int HelpCli::run(int argc, char **argv, const QString &queries)
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication appTmp(argc, argv);
    QTextStream out(stdout);
    VescInterface vesc;
    Utility::configLoadLatest(&vesc);
    KnowledgeBase kb;
    kb.read();
    HelpSearch search;
    search.build(kb, &vesc);

    const QStringList lines = queries.split('\n', Qt::SkipEmptyParts);
    for (const auto &line: lines) {
        if (lines.size() > 1) {
            out << "# " << line << "\n";
        }
        const QString kind = line.section(':', 0, 0), query = line.section(':', 1);
        if (kind == "find") {
            QVector<HelpSearch::Turn> earlier;
            for (const auto &question: query.split('|').mid(2)) {
                earlier.append({question, QString()});
            }
            print(out, search.find(query.section('|', 0, 0), query.section('|', 1, 1), 6, earlier), &HelpSearch::Item::section);
        } else if (kind == "changes") {
            print(out, search.searchChanges(query, 10), &HelpSearch::Item::place);
        } else if (kind == "lisp") {
            bool isName = false;
            print(out, search.searchLisp(query, 10, false, &isName), &HelpSearch::Item::place);
        } else if (kind == "related") {
            for (auto params: {vesc.mcConfig(), vesc.appConfig(), vesc.infoConfig()}) {
                if (auto p = params->getParam(query)) {
                    print(out, search.related(p->longName, HelpDialog::paramLocation(params, query),
                                              QTextDocumentFragment::fromHtml(p->description).toPlainText(), 4));
                    break;
                }
            }
        } else {
            print(out, search.search(line, 12));
        }
    }
    return 0;
}
