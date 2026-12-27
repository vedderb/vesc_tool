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

#ifndef HELPSEARCH_H
#define HELPSEARCH_H

#include <QString>
#include <QStringList>
#include <QVector>
#include <QSet>
#include <QMap>
#include <QHash>
#include <QJsonArray>
#include <QSharedPointer>

class KnowledgeBase;
class VescInterface;
class ConfigParams;

// Finds the parts of the help that fit to some words or to a question: the sections of the documentation, the glossary
// and FAQ, the help texts of the settings and the fault codes. Also makes the prompt for a language model that answers
// the question from them.
class HelpSearch
{
public:
    struct Item {
        QString section;
        QString title;
        // The heading of a part of a page, which is also in the title, after that of the page
        QString heading;
        // Where it is, such as Motor / General / Current for a setting
        QString place;
        QString link;
        QString text;
        QSet<QString> titleTerms;
        double length = 0.0;
        // Something to read about a subject, and not the help text of a single setting or fault
        bool isArticle = false;
        // Of the weights of the terms, to compare it with other texts
        double norm = 1.0;
        // From the page that is open while the question is asked
        bool isOpen = false;
    };

    struct Hit {
        const Item *item;
        double score;
        // The item has all of the words
        bool hasAll = false;
    };

    // A question before this one in the same conversation, and what the model answered
    struct Turn {
        QString question;
        QString answer;
    };

    // For a question: how many texts the model gets and how long they are, which is what a laptop reads in 20 seconds
    static const int maxTexts = 6;
    static const int maxChars = 6000;
    // How many of them can be parts of the page that is open
    static const int maxOpen = 3;
    // How many lines of the changelogs it gets
    static const int maxChanges = 12;
    // How much of the conversation it gets, so that the prompt does not grow with every question
    static const int maxTurns = 2;
    static const int maxTurnChars = 600;

    bool isEmpty() const { return mItems.isEmpty(); }
    const QVector<Item> &items() const { return mItems; }
    // vesc can be null, and the settings are left out then
    void build(const KnowledgeBase &kb, VescInterface *vesc);
    // The best first. Words that are not in the help also find those that start with them or are spelled almost like
    // them. When the user is typing, the last word can be the start of any word.
    QVector<Hit> search(const QString &query, int num, bool typing = false) const;
    // The lines of the changelogs, and versions, that have all of the words. They are not among the others, as they say how
    // something was in an old version too.
    QVector<Item> searchChanges(const QString &query, int num) const;
    // The functions of the LispBM reference, and the parts of it that are about something else. They are not among the others
    // either, as there are so many. isName tells that the first ones are functions that the query has the name of.
    QVector<Item> searchLisp(const QString &query, int num, bool typing, bool *isName) const;

    // What is about the same as a help text in the documentation, glossary and FAQ, the best first. Empty when nothing is.
    // place is where the setting is, such as App / ADC / General.
    QVector<Hit> related(const QString &title, const QString &place, const QString &text, int num) const;

    // The messages for a language model, with as much of the items as fits in budget characters. The numbers that the
    // model puts in its answer are those of the items, from 1.
    static QJsonArray messages(const QString &question, const QVector<Item> &items, int budget,
                               const QVector<Turn> &earlier = QVector<Turn>());
    // For the words that a question is searched with, and what those and the question find together. page is what is open
    // while the question is asked, which comes first then.
    static QJsonArray wordMessages(const QString &question, const QVector<Turn> &earlier = QVector<Turn>(),
                                   const QVector<Item> &page = QVector<Item>());
    QVector<Item> find(const QString &question, const QString &words, int num,
                       const QVector<Turn> &earlier = QVector<Turn>(),
                       const QVector<Item> &page = QVector<Item>()) const;
    // The parts that a page has here, or the page itself when it is not one that is searched. Without a link it is found by
    // its title and place, as the help text of a setting.
    QVector<Item> parts(const Item &page) const;
    // The link to a page that was opened without one, such as the help text of a setting, or nothing
    QString linkOf(const Item &page) const;
    // What the changelogs have about a question, with one item for each of them, or nothing when it is not about versions
    // or changes. isMain tells that it is mostly about that.
    QVector<Item> changes(const QString &question, const QString &words, const QVector<Turn> &earlier,
                          const QVector<Item> &page, bool *isMain) const;
    // The name of a heading in a link
    static QString anchor(const QString &heading);

private:
    // How often a term is in an item, where the title and the keywords count more
    // The items with a term, in their order, and how often they have it
    typedef QVector<QPair<int, double>> Postings;

    struct Version {
        // Firmware or VESC Tool
        QString product;
        QString number;
        // With its date, as 7.00 (2026-05-15)
        QString name;
        QString link;
        // The changes, with - before each
        QString text;
    };

    QVector<Item> mItems;
    QMap<QString, Postings> mTerms;
    double mAvgLength = 1.0;
    // Each line of the changelogs, in an index of their own, as so many short texts would change what the others get
    QSharedPointer<HelpSearch> mChanges;
    QVector<Version> mVersions;
    // The same for the LispBM reference
    QSharedPointer<HelpSearch> mLisp;

    void add(Item item, const QString &keywords = QString(), double keywordWeight = 1.5);
    void addDoc(const QString &section, const QString &title, const QString &keywords, const QString &link,
                const QString &text);
    void addChanges(const QString &product, const QString &link, const QString &text);
    void addLisp(const QString &section, const QString &title, const QString &keywords, const QString &link,
                 const QString &text);
    void finish();
    void addParams(ConfigParams *params, const QString &prefix, const QString &place, const QString &section);
    double idf(int items) const;
    QHash<QString, double> expand(const QString &term, bool prefix) const;
    static QStringList terms(const QString &text, bool query = false);
    static QString conversation(const QVector<Turn> &earlier);
    static QString pageTitle(const Item &item);
    static QString excerpt(const QString &text, const QStringList &query, int maxChars);
};

#endif // HELPSEARCH_H
