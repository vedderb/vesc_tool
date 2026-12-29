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

#include "lispairecipes.h"
#include "lispparser.h"
#include <QDir>
#include <QFile>
#include <algorithm>

using namespace LispParser;

namespace LispAiRecipes {

const QVector<Recipe> &recipes()
{
    static const QVector<Recipe> list = []() {
        QVector<Recipe> res;
        QDir dir(":/res/LispBM/Assistant");
        for (const auto &name: dir.entryList({"*.lisp"}, QDir::Files, QDir::Name)) {
            QFile f(dir.filePath(name));
            if (name.startsWith("dash_") || !f.open(QIODevice::ReadOnly)) {
                continue;
            }
            QString text = QString::fromUtf8(f.readAll());
            Recipe r;
            r.title = text.section('\n', 0, 0).mid(2);
            r.when = QRegularExpression(text.section('\n', 1, 1).section("when: ", 1),
                                        QRegularExpression::CaseInsensitiveOption);
            const QString third = text.section('\n', 2, 2);
            const QString instead = "; instead of: ";
            if (third.startsWith(instead)) {
                for (const auto &other: third.mid(instead.size()).split(", ")) {
                    r.instead.append(other + ".lisp");
                }
            }
            r.code = text.section('\n', r.instead.isEmpty() ? 2 : 3).trimmed();
            r.helper = name.startsWith("util_");
            r.display = name.startsWith("disp_");
            r.express = name.startsWith("esp_");
            r.file = name;
            QFile c(dir.filePath(QString(name).replace(".lisp", ".c")));
            if (c.open(QIODevice::ReadOnly)) {
                r.c = QString::fromUtf8(c.readAll()).trimmed();
            }
            res.append(r);
        }
        return res;
    }();
    return list;
}

QStringList dashCode(const QString &dash)
{
    QFile f(":/res/LispBM/Assistant/dash_" + dash + ".lisp");
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()).trimmed().split("\n\n") : QStringList();
}

bool recipeHasSymbol(const QString &name)
{
    return std::any_of(recipes().begin(), recipes().end(), [&](const Recipe &r) {
        return r.code.contains("'" + name) || r.code.contains("'(" + name);
    });
}

QVector<QPair<QString, QString>> helperFunctions()
{
    QVector<QPair<QString, QString>> res;
    for (const auto &r: recipes()) {
        for (const auto &f: r.helper ? Reader(r.code).readAll() : QVector<Node>()) {
            if (symbolAt(f, 0) == "defun") {
                res.append({symbolAt(f, 1), textOf(r.code, f)});
            }
        }
    }
    return res;
}

} // namespace LispAiRecipes
