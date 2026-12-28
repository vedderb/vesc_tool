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
#include "helpask.h"
#include "helpaskpanel.h"
#include "llmlocal.h"
#include "llmlog.h"
#include "llmmodels.h"
#include "llmsettings.h"
#include "llmspelling.h"
#include "lispassistant/lispaicli.h"
#include "lispassistant/lispassistant.h"
#include "pages/pagelisp.h"
#include "utility.h"
#include "vescinterface.h"
#include "widgets/helplog.h"
#include "widgets/knowledgebase.h"
#include <QApplication>
#include <QDebug>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTextStream>
#include <QTimer>
#include <QUrl>

bool Llm::isBuilt()
{
    return true;
}

HelpPanel *Llm::newHelpPanel(QWidget *parent)
{
    return new HelpAskPanel(parent);
}

Spelling *Llm::newSpelling(QObject *parent)
{
    return new LlmSpelling(parent);
}

QWidget *Llm::newAssistant(PageLisp *page)
{
    auto res = new LispAssistant(page);
    res->setVesc(page->vesc());
    res->setEditorGetter([page]() { return page->currentEditor(); });
    QObject::connect(res, &LispAssistant::openInNewTab, page, &PageLisp::openCode);
    QObject::connect(res, &LispAssistant::closeClicked, page, &PageLisp::closeAssistant);
    return res;
}

QWidget *Llm::newModelPage()
{
    return new LlmModels;
}

QWidget *Llm::newAssistantPage()
{
    return LlmSettings::newAssistantPage();
}

QWidget *Llm::newLogGroup()
{
    return LlmSettings::newLogGroup();
}

QString Llm::dataDir()
{
    return LlmLocal::dir();
}

bool Llm::removeData(const QString &)
{
    return LlmLocal::instance()->removeAll();
}

// ---------------------------------------------------------------------------------------------------------------
// The command line
// ---------------------------------------------------------------------------------------------------------------

QList<Llm::Option> Llm::options()
{
    return {
        {"--lispAiCheck", "file:optPlatform:optFirmware",
         "Check a LispBM file as the Lisp assistant checks the code of the model, one line per problem. "
         "The platform is ESC or Express, and without it the one that a comment such as ; @hw Express in "
         "the code names."},
        {"--lispAiPrompt", "task:requestFile:optCodeFile",
         "Print the chat messages of the Lisp assistant for a task and request as JSON."},
        {"--lispAiSearch", "query",
         "Print the documentation and code that the Lisp assistant finds for a query, with scores."},
        {"--lispAiRun", "task:requestFile:optCodeFile",
         "Run a conversation of the Lisp assistant with the model, its checks and fixes, and print it as "
         "JSON. Further requests of the conversation follow lines with --- in the request file. "
         "LISPAI_URL, LISPAI_KEY, LISPAI_MODEL, LISPAI_PLATFORM, LISPAI_FIRMWARE, LISPAI_MAX_TOKENS, "
         "LISPAI_CONTEXT_CHARS, LISPAI_FILE_CHARS, LISPAI_FIX_ATTEMPTS, LISPAI_C and LISPAI_CPROG override"
         " the settings, where LISPAI_C=0 turns off that a function that only calculates is asked for in C"
         " too and LISPAI_CPROG=0 that a new program is asked for in C first, LISPAI_LOG names a file for "
         "the log of requests and answers, which these runs only write with it, LISPAI_HARDWARE names the "
         "controller that is connected, such as Minim, and LISPAI_THINK lets the model think."},
        {"--lispAiLog", "on|off|status|clear|code:file|help:file|all:file",
         "Turn the log of what the language model is asked and answers on or off, print how many log files"
         " there are, remove them, or export them: code those of the Lisp assistant as a zip file, help "
         "the questions to the help with their answers and the feedback on the help as a text file, and "
         "all everything as a zip file."},
        {"--helpAsk", "question",
         "Ask the language model as the help panel does, and print the texts that it got and the answer as"
         " JSON. More lines are more questions in the same conversation, and a line that starts with > is "
         "the answer to the one before it. A first line such as @doc:/can/setup.md or "
         "@param:motor/l_current_max is the page that is open."}
    };
}

// --lispAiLog
static int changeLog(int argc, char **argv, const QString &argument)
{
    QCoreApplication appTmp(argc, argv);
    QTextStream out(stdout);
    if (argument == "on" || argument == "off") {
        LlmLog::setEnabled(argument == "on");
    } else if (argument == "clear") {
        HelpLog::remove(LlmLog::files());
    } else if (argument.startsWith("all:")) {
        if (!LlmLog::exportZip(argument.mid(4), LlmLog::files())) {
            qCritical() << "Could not write" << argument.mid(4);
            return 1;
        }
    } else if (argument.startsWith("code:")) {
        const QStringList names = LlmLog::files(LlmLog::Code);
        if (!names.isEmpty() && !LlmLog::exportZip(argument.mid(5), names)) {
            qCritical() << "Could not write" << argument.mid(5);
            return 1;
        }
        out << "Exported " << names.size() << " files with code questions. ";
    } else if (argument.startsWith("help:")) {
        int questions = 0, reports = 0;
        HelpLog::count(&questions, &reports);
        if (!HelpLog::exportText(argument.mid(5))) {
            qCritical() << "Could not write" << argument.mid(5);
            return 1;
        }
        out << "Exported " << questions << " help questions and " << reports << " feedback entries. ";
    } else if (argument != "status") {
        qCritical() << "Unknown argument" << argument;
        return 1;
    }
    const QStringList names = LlmLog::files();
    out << "The log is " << (LlmLog::enabled() ? "on" : "off") << ". " << names.size() << " files with "
        << QString::number(double(HelpLog::size(names)) / (1024.0 * 1024.0), 'f', 2) << " MB in " << HelpLog::dir() << "\n";
    return 0;
}

// --helpAsk
static int askHelp(int argc, char **argv, const QString &argument)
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

    // The answers that are given are not asked for
    HelpAsk ask;
    QJsonArray sources;
    QVector<HelpSearch::Turn> conversation;
    QStringList questions = argument.split('\n', Qt::SkipEmptyParts);
    HelpSearch::Item page;
    if (questions.first().startsWith('@')) {
        page.link = questions.takeFirst().mid(1).trimmed();
        if (auto e = kb.entryByLink(QUrl(page.link))) {
            page.title = e->title;
            page.text = e->text;
        }
    }
    while (questions.size() > 1 && questions.at(1).startsWith('>')) {
        conversation.append({questions.at(0), questions.at(1).mid(1).trimmed()});
        questions.remove(0, 2);
    }
    if (questions.isEmpty()) {
        qCritical() << "No question";
        return 1;
    }
    QObject::connect(&ask, &HelpAsk::sources, &appTmp, [&](const QVector<HelpSearch::Item> &items) {
        sources = QJsonArray();
        for (const auto &i: items) {
            sources.append(QJsonArray({i.section, i.title, i.link, i.text}));
        }
    });
    QObject::connect(&ask, &HelpAsk::finished, &appTmp, [&](QString text, QString error) {
        out << QJsonDocument(QJsonObject({{"question", questions.first()}, {"sources", sources}, {"answer", text},
                                          {"words", ask.words()}, {"error", error}})).toJson(QJsonDocument::Compact) << "\n";
        out.flush();
        conversation.append({questions.takeFirst(), text});
        QTimer::singleShot(0, &appTmp, [&]() {
            if (questions.isEmpty()) {
                appTmp.quit();
            } else {
                ask.ask(questions.first(), &search, conversation, page);
            }
        });
    });
    ask.ask(questions.first(), &search, conversation, page);
    return appTmp.exec();
}

int Llm::run(int argc, char **argv, const QMap<QString, QString> &options)
{
    if (options.contains("--lispAiLog")) {
        return changeLog(argc, argv, options.value("--lispAiLog"));
    }
    // The others are for scripts and tests, which would fill the log of the user
    LlmLog::ignoreSetting();
    if (options.contains("--helpAsk")) {
        return askHelp(argc, argv, options.value("--helpAsk"));
    }
    return LispAiCli::run(argc, argv, options.value("--lispAiCheck"), options.value("--lispAiPrompt"),
                          options.value("--lispAiSearch"), options.value("--lispAiRun"));
}
