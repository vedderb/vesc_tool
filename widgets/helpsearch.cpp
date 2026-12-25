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

#include "helpsearch.h"
#include "knowledgebase.h"
#include "vescinterface.h"
#include "utility.h"
#include <QJsonObject>
#include <QRegularExpression>
#include <algorithm>
#include <cmath>

// How alike two texts have to be to be about the same
static const double kRelated = 0.2;

// Lowercase words without those that say nothing about the subject, reduced to a stem that is the same for charge,
// charges, charged and charging
QStringList HelpSearch::terms(const QString &text, bool query)
{
    static const QSet<QString> stop = {
        "a", "an", "the", "and", "or", "but", "of", "to", "in", "on", "at", "by", "for", "from", "with", "into", "as",
        "is", "are", "be", "been", "was", "were", "am", "it", "its", "this", "that", "these", "those", "there", "here",
        "i", "me", "my", "you", "your", "we", "our", "us", "they", "them", "he", "she", "one", "someone",
        "do", "does", "did", "done", "doing", "have", "has", "had", "having", "will", "would", "should", "could",
        "may", "might", "must", "shall", "cant", "cannot", "dont", "doesnt", "isnt", "arent", "wont", "didnt",
        "how", "what", "why", "when", "where", "which", "who", "if", "then", "than", "so", "not", "no", "yes",
        "get", "gets", "got", "want", "need", "make", "makes", "use", "used", "uses", "using", "like", "just", "also",
        "some", "any", "all", "only", "very", "much", "many", "too", "about", "please", "help", "way", "tell",
        "mean", "means", "vesc", "im", "ive", "off"
    };
    static const QRegularExpression rx("[\\p{L}\\p{N}_]+(?:-[\\p{L}\\p{N}]+)*");
    static const QRegularExpression verb("\\bcan (?=(i|you|we|it|they|he|she|the|a|an|my|one|this|that|be|not|"
                                         "someone|anyone)\\b)", QRegularExpression::CaseInsensitiveOption);

    QString str = text;
    str.remove('\'').remove(QChar(0x2019));
    if (query) {
        str.remove(verb);
    }
    // Not the over of over voltage
    static const QRegularExpression overCan("\\b(over|via)( the)? (?=CAN\\b)", QRegularExpression::CaseInsensitiveOption);
    str.remove(overCan);

    QStringList res;
    auto add = [&res](QString w) {
        // A digit can be the number of a fault or message
        if ((w.size() < 2 && !w.at(0).isDigit()) || stop.contains(w)) {
            return;
        }
        // The names of the settings have both
        if (w == "maximum" || w == "minimum") {
            w = w.left(3);
        } else if (w == "temperature" || w == "temperatures" || w == "temps") {
            w = "temp";
        } else if (w.size() > 5 && w.endsWith("ing")) {
            w.chop(3);
            if (w.size() > 3 && w.at(w.size() - 1) == w.at(w.size() - 2)) {
                w.chop(1);
            }
        } else if (w.size() > 4 && w.endsWith("ies")) {
            w = w.chopped(3) + "y";
        } else if (w.size() > 4 && w.endsWith("ed")) {
            w.chop(2);
        } else if (w.size() > 3 && w.endsWith('s') && !w.endsWith("ss") && !w.endsWith("us")) {
            w.chop(1);
        }
        if (w.size() > 4 && w.endsWith('e')) {
            w.chop(1);
        }
        res.append(w);
    };

    for (const auto &m: rx.globalMatch(str)) {
        QString w = m.captured();
        // The verb, which is in most texts, and not the bus
        if (!query && w == "can") {
            continue;
        }

        // Cut-Off is found as cutoff, cut and off, and l_current_max as itself and by its words
        w = w.toLower();
        if (!w.contains('-') && !w.contains('_')) {
            add(w);
            continue;
        }
        const QStringList parts = QString(w).replace('_', '-').split('-', Qt::SkipEmptyParts);
        add(w.remove('-'));
        if (parts.size() > 1) {
            for (const auto &p: parts) {
                add(p);
            }
        }
    }
    return res;
}

QString HelpSearch::anchor(const QString &heading)
{
    static const QRegularExpression rx("[^\\p{L}\\p{N} _-]");
    return heading.trimmed().toLower().remove(rx).replace(' ', '-');
}

void HelpSearch::add(Item item, const QString &keywords, double keywordWeight)
{
    const int ind = mItems.size();
    const QStringList text = terms(item.text);
    QStringList title = terms(item.heading.isEmpty() ? item.title : item.heading);
    item.titleTerms = QSet<QString>(title.begin(), title.end());
    // Such as under voltage, which is also written as one word
    for (int i = title.size() - 1;i > 0;i--) {
        title.append(title.at(i - 1) + title.at(i));
    }

    for (const auto &t: text) {
        mTerms[t][ind] += 1.0;
    }
    for (const auto &t: title) {
        mTerms[t][ind] += 3.0;
    }
    for (const auto &t: terms(keywords)) {
        mTerms[t][ind] += keywordWeight;
    }

    item.length = text.size();
    mItems.append(item);
}

// A page is found by its sections, as an answer is mostly in one of them
void HelpSearch::addDoc(const QString &section, const QString &title, const QString &keywords, const QString &link,
                        const QString &text)
{
    static const QRegularExpression rx("^## (.*)$", QRegularExpression::MultilineOption);

    bool first = true;
    auto part = [&](const QString &heading, const QString &body) {
        Item i;
        i.section = section;
        i.title = heading.isEmpty() ? title : title + ": " + heading;
        i.heading = heading;
        i.link = heading.isEmpty() ? link : link + "#" + anchor(heading);
        i.text = body.trimmed();
        i.isArticle = true;
        if (!i.text.isEmpty()) {
            // Those of the page are about its start more than about the rest
            add(i, title + " " + keywords, first ? 3.0 : 0.7);
            first = false;
        }
    };

    QString heading;
    qsizetype start = 0;
    for (const auto &m: rx.globalMatch(text)) {
        part(heading, text.mid(start, m.capturedStart() - start));
        heading = m.captured(1).trimmed();
        start = m.capturedEnd();
    }
    part(heading, text.mid(start));
}

void HelpSearch::addParams(ConfigParams *params, const QString &prefix, const QString &place, const QString &section)
{
    static const QRegularExpression rxStyle("<(style|head)\\b.*?</\\1>", QRegularExpression::DotMatchesEverythingOption);
    static const QRegularExpression rxBreak("<(br|/p|/tr|/li|/h[1-6])\\b[^>]*>");
    static const QRegularExpression rxTag("<[^>]*>");
    static const QRegularExpression rxSpace("[ \\t]+");
    static const QRegularExpression rxLines("\\s*\\n\\s*");

    // Texts that are not help about something
    static const QSet<QString> skip = {"gpl_text", "ios_license_text", "wizard_startup_warranty", "wizard_startup_intro",
                                       "wizard_startup_conclusion", "fw_version", "data_analysis_description"};

    QHash<QString, QString> places;
    for (const auto &group: params->getGrouping()) {
        for (const auto &subgroup: group.second) {
            for (const auto &name: subgroup.second) {
                if (!places.contains(name)) {
                    places.insert(name, QStringList({place, group.first, subgroup.first}).join(" / "));
                }
            }
        }
    }

    for (const auto &name: params->getParamOrder()) {
        ConfigParam *p = params->getParam(name);
        if (!p || skip.contains(name)) {
            continue;
        }

        QString text = p->description;
        text.remove(rxStyle).remove('\n').replace(rxBreak, "\n").remove(rxTag);
        text.replace("&lt;", "<").replace("&gt;", ">").replace("&quot;", "\"").replace("&nbsp;", " ").replace("&amp;", "&");
        text = text.replace(rxSpace, " ").replace(rxLines, "\n").trimmed();
        if (text.isEmpty()) {
            continue;
        }

        Item i;
        i.section = section;
        i.title = p->longName;
        i.place = places.value(name);
        i.link = "param:" + prefix + "/" + name;
        i.text = text;
        add(i, name + " " + i.place);
    }
}

void HelpSearch::build(const KnowledgeBase &kb, VescInterface *vesc)
{
    mItems.clear();
    mTerms.clear();

    for (const auto &e: kb.entries()) {
        if (e.markdown) {
            // The text of the page says what the drawings show
            static const QRegularExpression rxImage("!\\[[^\\]]*\\]\\([^)]*\\)\\n*");
            addDoc(e.section, e.title, e.keywords, e.link, QString(e.text).remove(rxImage));
        } else {
            Item i;
            i.section = e.section;
            i.title = e.title;
            i.link = e.link;
            i.text = e.text;
            i.isArticle = true;
            add(i);
        }
    }

    for (int f = FAULT_CODE_NONE + 1;f <= FAULT_CODE_THROTTLE_RANGE;f++) {
        const auto code = mc_fault_code(f);
        Item i;
        i.section = QObject::tr("Fault Codes");
        i.title = Commands::faultToStr(code);
        i.link = "fault:" + QString::number(f);
        i.text = Utility::faultToDescription(code);
        if (!i.text.isEmpty()) {
            i.text.prepend(QObject::tr("Fault code %1.").arg(f) + " ");
            add(i, QString("%1 fault error %2").arg(QString(i.title).remove("FAULT_CODE_")).arg(f));
        }
    }

    if (vesc) {
        addParams(vesc->mcConfig(), "motor", QObject::tr("Motor"), QObject::tr("Settings"));
        addParams(vesc->appConfig(), "app", QObject::tr("App"), QObject::tr("Settings"));
        addParams(vesc->infoConfig(), "info", QString(), QObject::tr("Help Texts"));
    }

    double total = 0.0;
    for (const auto &i: mItems) {
        total += i.length;
    }
    mAvgLength = qMax(1.0, total / qMax(1, int(mItems.size())));

    QVector<double> sums(mItems.size(), 0.0);
    for (const auto &p: mTerms) {
        for (auto it = p.constBegin();it != p.constEnd();++it) {
            sums[it.key()] += std::pow(idf(p.size()) * (1.0 + std::log(1.0 + it.value())), 2.0);
        }
    }
    for (int i = 0;i < mItems.size();i++) {
        mItems[i].norm = qMax(1e-6, std::sqrt(sums.at(i)));
    }
}

// The fewer items have a term, the more it says about them
double HelpSearch::idf(int items) const
{
    return std::log(1.0 + (mItems.size() - items + 0.5) / (items + 0.5));
}

// The number of letters to add, remove, change or swap with the next one, up to max
static int distance(const QString &a, const QString &b, int max)
{
    if (qAbs(a.size() - b.size()) > max) {
        return max + 1;
    }

    QVector<int> before, last, now(b.size() + 1);
    for (int j = 0;j <= b.size();j++) {
        now[j] = j;
    }
    for (int i = 1;i <= a.size();i++) {
        before = last;
        last = now;
        now[0] = i;
        for (int j = 1;j <= b.size();j++) {
            now[j] = qMin(qMin(last[j], now[j - 1]) + 1, last[j - 1] + (a[i - 1] == b[j - 1] ? 0 : 1));
            if (i > 1 && j > 1 && a[i - 1] == b[j - 2] && a[i - 2] == b[j - 1]) {
                now[j] = qMin(now[j], before[j - 2] + 1);
            }
        }
    }
    return now.last();
}

// The words of the help that a word of the query stands for, and how sure that is
QHash<QString, double> HelpSearch::expand(const QString &term, bool prefix) const
{
    // What the help calls something else
    static const QHash<QString, QString> synonyms = {
        {"hot", "temperature"}, {"heat", "temperature"}, {"overheat", "temperature"}, {"cooling", "temperature"},
        {"lisp", "lispbm"}, {"script", "lispbm"}, {"rpm", "erpm"}, {"amp", "current"}, {"volt", "voltage"},
        {"soc", "charge"}, {"freewheel", "coast"}, {"jerk", "ramp"}, {"thermistor", "ntc"}, {"speed", "erpm"},
        {"top", "max"}, {"highest", "max"}, {"lowest", "min"}
    };

    QHash<QString, double> res;
    const QString synonym = terms(synonyms.value(term)).value(0);
    if (mTerms.contains(synonym)) {
        res.insert(synonym, 0.6);
    }
    if (mTerms.contains(term)) {
        res.insert(term, 1.0);
        if (!prefix) {
            return res;
        }
    }

    if (term.size() >= (prefix ? 2 : 4)) {
        for (auto it = mTerms.lowerBound(term);it != mTerms.constEnd() && it.key().startsWith(term);++it) {
            if (!res.contains(it.key())) {
                res.insert(it.key(), 0.7);
            }
        }
    }

    // Two words that the help has as one or the other way around, such as fieldweakening
    if (res.isEmpty() && term.size() >= 6) {
        for (int i = 3;i <= term.size() - 3;i++) {
            if (mTerms.contains(term.left(i)) && mTerms.contains(term.mid(i))) {
                res.insert(term.left(i), 0.6);
                res.insert(term.mid(i), 0.6);
                return res;
            }
        }
    }

    if (res.isEmpty() && term.size() >= 4) {
        const int max = term.size() >= 7 ? 2 : 1;
        int best = max;
        for (auto it = mTerms.constBegin();it != mTerms.constEnd();++it) {
            // The first letter is almost never the wrong one
            if (it.key().at(0) != term.at(0)) {
                continue;
            }
            int d = distance(term, it.key(), best);
            if (d < best) {
                res.clear();
                best = d;
            }
            if (d <= best) {
                res.insert(it.key(), 0.6);
            }
        }
    }
    return res;
}

// BM25 with the expanded words of the query
QVector<HelpSearch::Hit> HelpSearch::search(const QString &query, int num, bool typing) const
{
    QStringList words = terms(query, true);
    // Such as over current, which some texts have as one word
    for (int i = words.size() - 1;i > 0;i--) {
        QString both = words.at(i - 1) + words.at(i);
        if (mTerms.contains(both)) {
            words.insert(i - 1, both);
        }
    }
    const QString last = words.value(words.size() - 1);
    words.removeDuplicates();

    const double k1 = 1.2;
    const double b = 0.6;
    QVector<double> scores(mItems.size(), 0.0);
    QVector<double> found(mItems.size(), 0.0);
    QVector<int> titleWords(mItems.size(), 0);
    double total = 0.0;

    for (const auto &w: words) {
        const auto expanded = expand(w, typing && w == last);
        QHash<int, double> tf;
        QSet<int> inTitle;
        for (auto e = expanded.constBegin();e != expanded.constEnd();++e) {
            const Postings &p = mTerms[e.key()];
            for (auto it = p.constBegin();it != p.constEnd();++it) {
                tf[it.key()] += e.value() * it.value();
                if (mItems.at(it.key()).titleTerms.contains(e.key())) {
                    inTitle.insert(it.key());
                }
            }
        }

        const double weight = idf(tf.size());
        total += weight;
        for (auto it = tf.constBegin();it != tf.constEnd();++it) {
            const double length = mItems.at(it.key()).length / mAvgLength;
            scores[it.key()] += weight * (it.value() * (k1 + 1.0) / (it.value() + k1 * (1.0 - b + b * length)) +
                                       (inTitle.contains(it.key()) ? 1.0 : 0.0));
            found[it.key()] += weight;
            titleWords[it.key()] += inTitle.contains(it.key());
        }
    }

    // One that has all of the words is better than one that has some of them many times, and one with a title that is
    // about nothing else is better than one that is about a special case
    QVector<Hit> hits;
    for (int i = 0;i < mItems.size();i++) {
        if (scores.at(i) > 0.0) {
            const double title = double(titleWords.at(i)) / qMax(1, int(mItems.at(i).titleTerms.size()));
            hits.append({&mItems.at(i), scores.at(i) * (0.3 + 0.7 * found.at(i) / total) * (1.0 + 0.4 * qMin(1.0, title))});
        }
    }
    std::stable_sort(hits.begin(), hits.end(), [](const Hit &a, const Hit &b) { return a.score > b.score; });

    // Not what only has one of the less important words
    int n = 0;
    while (n < hits.size() && n < num && hits.at(n).score > (typing ? 0.05 : 0.2) * hits.first().score) {
        n++;
    }
    hits.resize(n);
    return hits;
}

// By the angle between the weights of the terms, so that long texts do not fit to everything
QVector<HelpSearch::Hit> HelpSearch::related(const QString &title, const QString &place, const QString &text, int num) const
{
    const QStringList titleTerms = terms(title);
    QHash<QString, double> query;
    for (const auto &t: titleTerms) {
        query[t] += 3.0;
    }
    for (const auto &t: terms(place + "\n" + text)) {
        query[t] += 1.0;
    }

    double norm = 0.0;
    QVector<double> scores(mItems.size(), 0.0);
    for (auto q = query.constBegin();q != query.constEnd();++q) {
        const auto p = mTerms.constFind(q.key());
        if (p == mTerms.constEnd()) {
            continue;
        }
        const double w = idf(p->size());
        const double wq = w * (1.0 + std::log(1.0 + q.value()));
        norm += wq * wq;
        for (auto it = p->constBegin();it != p->constEnd();++it) {
            scores[it.key()] += wq * w * (1.0 + std::log(1.0 + it.value()));
        }
    }
    norm = qMax(1e-6, std::sqrt(norm));

    const QString all = " " + (titleTerms + terms(place) + terms(text)).join(' ') + " ";
    const QString head = " " + titleTerms.join(' ') + " ";
    auto letters = [](const QString &str) {
        static const QRegularExpression rx("[^\\p{L}\\p{N}]");
        return str.toLower().remove(rx);
    };
    QVector<Hit> hits;
    for (int i = 0;i < mItems.size();i++) {
        const Item &item = mItems.at(i);
        if (!item.isArticle || scores.at(i) <= 0.0) {
            continue;
        }

        // The help text names the subject of the entry, which counts more in its title
        double score = scores.at(i) / norm / item.norm;
        const QString name = " " + terms(item.title).join(' ') + " ";
        if (letters(item.title) == letters(title)) {
            score += 0.5;
        } else if (name.size() > 4) {
            score += head.contains(name) ? 0.3 : all.contains(name) ? 0.1 : 0.0;
        }
        hits.append({&item, score});
    }
    std::stable_sort(hits.begin(), hits.end(), [](const Hit &a, const Hit &b) { return a.score > b.score; });

    QVector<Hit> res;
    QSet<QString> pages;
    for (const auto &h: hits) {
        // More than fit in the panel are only for measuring what is left out
        if (res.size() == num || (num < 10 && (h.score < kRelated || h.score < 0.5 * qMin(0.5, hits.first().score)))) {
            break;
        }
        const QString page = h.item->link.section('#', 0, 0);
        if (!pages.contains(page)) {
            pages.insert(page);
            res.append(h);
        }
    }
    return res;
}

// The lines of a long text that have something to do with the query, with the headings and the heads of tables, and
// then as many of the others as there is room for
QString HelpSearch::excerpt(const QString &text, const QStringList &query, int maxChars)
{
    if (text.size() <= maxChars) {
        return text;
    }

    const QStringList lines = text.split('\n');
    QVector<int> order[3];
    for (int i = 0;i < lines.size();i++) {
        bool has = false;
        for (const auto &t: terms(lines.at(i))) {
            has = has || query.contains(t);
        }
        const bool head = lines.at(i).startsWith('#') || lines.value(i + 1).startsWith("|--") || lines.at(i).startsWith("|--");
        order[head || i == 0 ? 0 : has ? 1 : 2].append(i);
    }

    QSet<int> use;
    int size = 0;
    for (const auto &o: order) {
        for (int i: o) {
            if (size + lines.at(i).size() + 1 <= maxChars) {
                size += lines.at(i).size() + 1;
                use.insert(i);
            }
        }
    }

    QStringList res;
    for (int i = 0;i < lines.size();i++) {
        if (use.contains(i)) {
            res.append(lines.at(i));
        } else if (!res.isEmpty() && res.last() != "...") {
            res.append("...");
        }
    }
    return res.join('\n');
}

// The last questions with the start of their answers, or an empty string if there are none
QString HelpSearch::conversation(const QVector<Turn> &earlier)
{
    // The numbers are those of other texts
    static const QRegularExpression numbers("\\s*\\[\\d+(?:\\s*,\\s*\\d+)*\\]");

    QString res;
    for (int i = qMax(0, int(earlier.size()) - maxTurns);i < earlier.size();i++) {
        QString answer = QString(earlier.at(i).answer).remove(numbers).trimmed();
        if (answer.size() > maxTurnChars) {
            answer = answer.left(maxTurnChars).section(' ', 0, -2) + " ...";
        }
        res += QString("Question: %1\nAnswer: %2\n\n").arg(earlier.at(i).question.trimmed(), answer);
    }
    return res;
}

QJsonArray HelpSearch::wordMessages(const QString &question, const QVector<Turn> &earlier)
{
    const QString system =
            "You find search words for the help of VESC Tool, the program to configure VESC-based motor controllers. The "
            "help is in English and is about motor and app settings, faults, encoders, the CAN-bus, BMS and the data "
            "plots.\n\n"
            "Reply with one line of 3 to 8 English search words for the question: the technical names that the help "
            "would use for its subject, such as the names of settings. No sentence and no explanation.";
    QString user = question.trimmed();
    if (!earlier.isEmpty()) {
        user = "The conversation until now:\n\n" + conversation(earlier) + "The question to find words for: " + user;
    }
    return QJsonArray({QJsonObject({{"role", "system"}, {"content", system}}),
                       QJsonObject({{"role", "user"}, {"content", user}})});
}

// By the places in the lists, as the scores of two queries can not be compared
QVector<HelpSearch::Item> HelpSearch::find(const QString &question, const QString &words, int num,
                                           const QVector<Turn> &earlier) const
{
    QHash<const Item*, double> scores;
    QVector<const Item*> order;
    // A question such as "and how do I turn it off?" does not say what it is about, so it is also searched with the last
    // ones before it. Alone it counts less then, but enough for one about something else.
    QVector<QPair<QString, double>> queries = {{question, earlier.isEmpty() ? 1.0 : 0.5}, {words, 1.0}};
    if (!earlier.isEmpty()) {
        QString together = question;
        for (const auto &t: earlier.last(qMin(maxTurns, int(earlier.size())))) {
            together += " " + t.question;
        }
        queries.append({together, 1.0});
    }
    for (const auto &[query, weight]: queries) {
        const auto hits = search(query, 3 * num);
        for (int i = 0;i < hits.size();i++) {
            if (!scores.contains(hits.at(i).item)) {
                order.append(hits.at(i).item);
            }
            scores[hits.at(i).item] += weight / (3.0 + i);
        }
    }
    std::stable_sort(order.begin(), order.end(), [&](const Item *a, const Item *b) {
        return scores.value(a) > scores.value(b);
    });

    // At most two parts of a page, as another page can have what is missing in it, and only one of the settings that the
    // apps have in common
    QVector<Item> res;
    QHash<QString, int> pages;
    QSet<QString> texts;
    for (auto item: order) {
        if (res.size() < num && !texts.contains(item->text) && ++pages[item->link.section('#', 0, 0)] <= 2) {
            res.append(*item);
            texts.insert(item->text);
        }
    }
    return res;
}

QJsonArray HelpSearch::messages(const QString &question, const QVector<Item> &items, int budget,
                                const QVector<Turn> &earlier)
{
    static const QRegularExpression link("\\[([^\\]]+)\\]\\([^)]*\\)");

    const QString system =
            "You answer questions of people who use VESC-based motor controllers and VESC Tool, the program to configure "
            "them. You get numbered texts from the help of VESC Tool with each question.\n\n"
            "- Say what the texts have that helps with the question, the most useful first, in at most 100 words. "
            "Something that answers only a part of it helps too. Use a numbered list only for steps to do.\n"
            "- Some of the texts are about something else. Leave them out, also when they have similar words.\n"
            "- Only use what the texts say. Do not add anything from memory, such as menus, settings, values or "
            "commands that are not in them.\n"
            "- Do not write about the texts or about what is missing in them. If the question is about something that "
            "has nothing to do with any of them, reply only that the help has nothing about it.\n"
            "- Write menus, buttons and settings exactly as in the texts, in bold.\n"
            "- Put the number of the text in brackets after what you take from it, such as [2].\n"
            "- Answer in the language of the question.";

    const QStringList query = terms(earlier.isEmpty() ? question : earlier.last().question + " " + question, true);
    QString user = "Texts from the help:\n\n";
    int left = budget;
    for (int i = 0;i < items.size();i++) {
        const auto &item = items.at(i);
        // The first ones fit best, so they get more of the room
        const QString text = excerpt(QString(item.text).replace(link, "\\1"), query, qMin(left, qMax(600, left / 2)));
        left -= text.size();
        // As the documentation writes where a setting is
        QStringList place = item.place.split(" / ", Qt::SkipEmptyParts);
        if (!place.isEmpty()) {
            place[0] += " Settings";
        }
        user += QString("### [%1] %2%3\n%4\n\n").arg(i + 1).arg(item.title,
                place.isEmpty() ? QString() : " (" + place.join(" > ") + ")", text);
        if (left < 200) {
            break;
        }
    }
    if (!earlier.isEmpty()) {
        user += "The conversation until now:\n\n" + conversation(earlier) + "The new question, which can be about the "
                "last answer. Do not repeat what was answered already.\n";
    }
    user += "Question: " + question.trimmed();

    return QJsonArray({QJsonObject({{"role", "system"}, {"content", system}}),
                       QJsonObject({{"role", "user"}, {"content", user}})});
}
