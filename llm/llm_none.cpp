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

#include "llm.h"
#include "widgets/helppanel.h"
#include "widgets/spelling.h"
#include <QDir>

bool Llm::isBuilt()
{
    return false;
}

HelpPanel *Llm::newHelpPanel(QWidget *parent)
{
    return new HelpPanel(parent);
}

Spelling *Llm::newSpelling(QObject *parent)
{
    return new Spelling(parent);
}

QWidget *Llm::newAssistant(PageLisp *)
{
    return nullptr;
}

QWidget *Llm::newModelPage()
{
    return nullptr;
}

QWidget *Llm::newAssistantPage()
{
    return nullptr;
}

QWidget *Llm::newLogGroup()
{
    return nullptr;
}

QString Llm::dataDir()
{
    return QString();
}

// Another build of VESC Tool can have downloaded models
bool Llm::removeData(const QString &dir)
{
    return QDir(dir).removeRecursively();
}

QList<Llm::Option> Llm::options()
{
    return {};
}

int Llm::run(int, char **, const QMap<QString, QString> &)
{
    return 1;
}
