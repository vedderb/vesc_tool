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

#include "llmlog.h"
#include "widgets/helplog.h"
#include <QFile>
#include <QSettings>
#include <private/qzipwriter_p.h>

static const QString codeEnding = "_code.jsonl";

bool LlmLog::mIgnoreSetting = false;

bool LlmLog::enabled()
{
    // LISPAI_LOG without a value turns it off for a run
    return qEnvironmentVariableIsSet("LISPAI_LOG") ? !qEnvironmentVariable("LISPAI_LOG").isEmpty() :
                !mIgnoreSetting && QSettings().value("lispAi/log", false).toBool();
}

void LlmLog::setEnabled(bool on)
{
    QSettings().setValue("lispAi/log", on);
}

void LlmLog::ignoreSetting()
{
    mIgnoreSetting = true;
}

void LlmLog::add(const QString &kind, QJsonObject entry, Type type)
{
    if (!enabled()) {
        return;
    }
    if (type == Help) {
        // LISPAI_LOG has everything in one file
        entry.insert("help", true);
    }
    const QString env = qEnvironmentVariable("LISPAI_LOG");
    HelpLog::write(!env.isEmpty() ? env : HelpLog::file(type == Help ? HelpLog::ending : codeEnding), kind, entry);
}

QStringList LlmLog::files()
{
    return HelpLog::files(".jsonl");
}

QStringList LlmLog::files(Type type)
{
    return HelpLog::files(type == Help ? HelpLog::ending : codeEnding);
}

bool LlmLog::exportZip(const QString &path, const QStringList &names)
{
    QZipWriter zip(path);
    for (const auto &name: names) {
        QFile f(HelpLog::dir() + "/" + name);
        if (f.open(QIODevice::ReadOnly)) {
            zip.addFile(name, f.readAll());
        }
    }
    zip.close();
    return zip.status() == QZipWriter::NoError;
}
