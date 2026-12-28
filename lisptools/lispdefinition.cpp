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

#include "lispdefinition.h"
#include "lispparser.h"
#include <QFileInfo>

QRegularExpression LispDefinition::regex(Kind kind, const QString &symbol)
{
    static const QString global = "define|def|defun|defunret|defmacro|defstruct";
    const QString forms = kind == Global ? global : (kind == Local ? "var" : global + "|var");
    const QString name = symbol.isEmpty() ? "[^\\s()\\[\\]{}\"'`,;]+" : QRegularExpression::escape(symbol);
    return QRegularExpression("(?m)^[^;\\n]*\\((?:" + forms + ")\\s+(" + name + ")(?=[\\s()]|$)");
}

QList<LispDoc> LispDefinition::docs(const QString &code, const QString &fileName, Kind kind, int firstLine)
{
    QList<LispDoc> res;
    auto lines = code.split('\n');
    int line = 0;
    int lastPos = 0;
    auto matches = regex(kind).globalMatch(code);

    while (matches.hasNext()) {
        auto match = matches.next();
        line += QStringView(code).mid(lastPos, match.capturedStart() - lastPos).count('\n');
        lastPos = match.capturedStart();

        static const QRegularExpression commentStart("^;+ ?");
        QStringList comment;
        for (int i = line - 1; i >= 0 && lines.at(i).trimmed().startsWith(';'); i--) {
            comment.prepend(lines.at(i).trimmed().remove(commentStart));
        }

        res.append({match.captured(1), QString("### %1\n\n%2\n\n```clj\n%3\n```\n\n*%4, line %5*").
                    arg(match.captured(1), comment.join('\n'), lines.at(line).trimmed(),
                        QFileInfo(fileName).fileName(), QString::number(firstLine + line + 1)), QString()});
    }
    return res;
}

QList<LispDoc> LispDefinition::extensions(const QString &code)
{
    QList<LispDoc> res;
    auto matches = regex(Global).globalMatch(code);
    while (matches.hasNext()) {
        const QString name = matches.next().captured(1);
        res.append({name, QString("### %1\n\nA function of the hardware that the comment `; @hw` names.").arg(name), QString()});
    }
    return res;
}

int LispDefinition::scopeStart(const QString &code, int pos)
{
    // Lines that start an expression at the top level are not indented
    int start = pos;
    do {
        start = LispParser::lineStart(code, start);
        const QChar c = start < code.size() ? code.at(start) : QChar('\n');
        if (start == 0 || (!c.isSpace() && !QStringLiteral(")]}").contains(c))) {
            return start;
        }
        start--;
    } while (true);
}
