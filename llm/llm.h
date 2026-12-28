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

#ifndef LLM_H
#define LLM_H

#include <QList>
#include <QMap>
#include <QString>

class HelpPanel;
class PageLisp;
class QObject;
class QWidget;
class Spelling;

// All that the rest of VESC Tool uses of the language model and the Lisp assistant, so that they can be left out. A build
// with CONFIG += no_llm has llm_none.cpp in place of llm.cpp and the other files of llm/ and lispassistant/.
class Llm
{
public:
    static bool isBuilt();

    // The help panel with questions to the model, or the one without them
    static HelpPanel *newHelpPanel(QWidget *parent);
    // The spelling check with the model, or the one with only the dictionary
    static Spelling *newSpelling(QObject *parent);
    // The panel of the Lisp page, or nullptr
    static QWidget *newAssistant(PageLisp *page);

    // What the preferences have for it, which is only called in a build with the model: the page where the model is chosen,
    // the page of the Lisp assistant, and the log on the page with the feedback
    static QWidget *newModelPage();
    static QWidget *newAssistantPage();
    static QWidget *newLogGroup();

    // The folder of the models that were downloaded, and removing it, which stops the server that uses them
    static QString dataDir();
    static bool removeData(const QString &dir);

    struct Option {
        QString name;
        QString argument;
        QString help;
    };
    // The options of the command line, which all have an argument, and running those that were given
    static QList<Option> options();
    static int run(int argc, char **argv, const QMap<QString, QString> &options);
};

#endif // LLM_H
