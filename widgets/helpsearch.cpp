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
    // The help has both
    str.replace("baudrate", "baud rate", Qt::CaseInsensitive);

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

    // Letters, numbers and _, and more letters and numbers after a -. Without a regular expression, as all of the help goes
    // through here when the panel is searched for the first time.
    for (qsizetype i = 0;i < str.size();) {
        const qsizetype start = i;
        bool hasDash = false;
        while (i < str.size()) {
            const QChar c = str.at(i);
            const bool isDash = c == '-' && i > start && i + 1 < str.size() && str.at(i + 1).isLetterOrNumber();
            if (!isDash && !c.isLetterOrNumber() && (c != '_' || hasDash)) {
                break;
            }
            hasDash |= isDash;
            i++;
        }
        if (i == start) {
            i++;
            continue;
        }
        QString w = str.mid(start, i - start);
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

    QHash<QString, double> weights;
    for (const auto &t: text) {
        weights[t] += 1.0;
    }
    for (const auto &t: title) {
        weights[t] += 3.0;
    }
    for (const auto &t: terms(keywords)) {
        weights[t] += keywordWeight;
    }
    for (auto it = weights.constBegin();it != weights.constEnd();++it) {
        mTerms[it.key()].append({ind, it.value()});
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

// Each function is found by itself
void HelpSearch::addLisp(const QString &section, const QString &title, const QString &keywords, const QString &link,
                         const QString &text)
{
    static const QRegularExpression rxRules("^---$", QRegularExpression::MultilineOption);

    const QStringList lines = text.split('\n');
    QHash<int, QString> headings;
    for (const auto &h: KnowledgeBase::headings(lines)) {
        headings.insert(h.line, h.title);
    }

    QString heading, body;
    auto part = [&]() {
        Item i;
        i.section = QObject::tr("LispBM Reference");
        i.title = heading.isEmpty() ? title : heading;
        i.heading = i.title;
        i.place = section == title || heading.isEmpty() ? section : section + " / " + title;
        // Some operators have no letters for an anchor
        i.link = anchor(heading).isEmpty() ? link : link + "#" + anchor(heading);
        i.text = body.remove(rxRules).trimmed();
        i.isArticle = true;
        if (!i.text.isEmpty()) {
            add(i, title + " " + keywords, 0.7);
        }
        body.clear();
    };

    for (int i = 0;i < lines.size();i++) {
        if (headings.contains(i)) {
            part();
            heading = headings.value(i);
        } else {
            body += lines.at(i) + "\n";
        }
    }
    part();
}

// A line below another one is about it, so it gets the text of that one first
void HelpSearch::addChanges(const QString &product, const QString &link, const QString &text)
{
    static const QRegularExpression rxVersion("^### (\\d\\S*)");
    static const QRegularExpression rxDate("^#### .*?(\\d{4}-\\d\\d-\\d\\d)");
    static const QRegularExpression rxLine("^(\\t*)\\* +(.*)$");
    static const QRegularExpression rxEnd("[.:]$");
    static const QRegularExpression rxUrl("[,:]?\\s*(\\b[Ss]ee:?\\s+)*https?://[^\\s)]+");

    QStringList above;
    const QStringList textLines = text.split('\n');
    for (int n = 0;n < textLines.size();n++) {
        const QString &line = textLines.at(n);
        if (auto m = rxVersion.match(line); m.hasMatch()) {
            mVersions.append({product, m.captured(1), m.captured(1), link + "#" + anchor(m.captured(1)), QString()});
            above.clear();
        } else if (mVersions.isEmpty()) {
            continue;
        } else if (auto m = rxDate.match(line); m.hasMatch()) {
            mVersions.last().name += " (" + m.captured(1) + ")";
        } else if (line.startsWith("#### TBD")) {
            mVersions.last().name += " (not released yet)";
        } else if (auto m = rxLine.match(line); m.hasMatch()) {
            const QString change = m.captured(2).remove(rxUrl).trimmed();
            above = above.first(qMin(above.size(), m.capturedLength(1)));
            Item i;
            i.section = QObject::tr("Changelogs");
            i.title = (above + QStringList(change)).join(": ");
            i.heading = i.title;
            i.place = product + " " + mVersions.last().name;
            i.link = mVersions.last().link + "/" + anchor(change.left(60));
            i.text = i.title;
            i.isArticle = true;
            // Those that only name the subject of the lines below them are not a change
            const bool hasMore = rxLine.match(textLines.value(n + 1)).capturedLength(1) > m.capturedLength(1);
            if (!hasMore || !(change.endsWith(':') || !change.contains(' '))) {
                mVersions.last().text += "- " + i.title + "\n";
                mChanges->add(i, product);
            }
            above.append(QString(change).remove(rxEnd));
        }
    }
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
    mVersions.clear();
    mChanges = QSharedPointer<HelpSearch>::create();
    mLisp = QSharedPointer<HelpSearch>::create();

    for (const auto &e: kb.entries()) {
        if (e.link.startsWith(KnowledgeBase::changelogs())) {
            addChanges(e.title.section(" Changelog", 0, 0), e.link, e.text);
        } else if (e.markdown && !e.link.startsWith(KnowledgeBase::glossary())) {
            // The text of the page says what the drawings show
            static const QRegularExpression rxImage("!\\[[^\\]]*\\]\\([^)]*\\)\\n*");
            const QString text = QString(e.text).remove(rxImage);
            if (e.link.startsWith(KnowledgeBase::lispReference())) {
                // Without the list of the chapters, which are found by themselves
                static const QRegularExpression rxChapter("^- \\[[^\\]]*\\]\\(" + KnowledgeBase::lispReference() + "[^)#]*\\)$",
                                                          QRegularExpression::MultilineOption);
                mLisp->addLisp(e.section, e.title, e.keywords, e.link, QString(text).remove(rxChapter));
            } else {
                addDoc(e.section, e.title, e.keywords, e.link, text);
            }
        } else {
            Item i;
            i.section = e.section;
            i.title = e.title;
            i.link = e.link;
            i.text = e.text;
            i.isArticle = true;
            add(i, e.keywords);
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

    finish();
    mChanges->finish();
    mLisp->finish();
}

// Has to be called when all of the items are there
void HelpSearch::finish()
{
    double total = 0.0;
    for (const auto &i: mItems) {
        total += i.length;
    }
    mAvgLength = qMax(1.0, total / qMax(1, int(mItems.size())));

    QVector<double> sums(mItems.size(), 0.0);
    for (const auto &p: mTerms) {
        const double weight = idf(p.size());
        for (const auto &[item, count]: p) {
            sums[item] += std::pow(weight * (1.0 + std::log(1.0 + count)), 2.0);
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

    // The start of a word that terms() makes shorter than that. Maxim and Minim are controllers.
    if (prefix && term != "maxim" && term != "minim") {
        for (const auto &w: {"temperature", "maximum", "minimum"}) {
            const QString stem = terms(w).value(0);
            if (term.size() > stem.size() && QString(w).startsWith(term) && mTerms.contains(stem)) {
                res.insert(stem, 0.7);
            }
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
            const Postings p = mTerms.value(e.key());
            for (const auto &[item, count]: p) {
                tf[item] += e.value() * count;
                if (mItems.at(item).titleTerms.contains(e.key())) {
                    inTitle.insert(item);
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
            hits.append({&mItems.at(i), scores.at(i) * (0.3 + 0.7 * found.at(i) / total) * (1.0 + 0.4 * qMin(1.0, title)),
                         found.at(i) > 0.999 * total});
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
        for (const auto &[item, count]: *p) {
            scores[item] += wq * w * (1.0 + std::log(1.0 + count));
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

QJsonArray HelpSearch::wordMessages(const QString &question, const QVector<Turn> &earlier, const QVector<Item> &page)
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
    if (!page.isEmpty()) {
        // What "this" is in the question. The start of the text says it when the title does not.
        user = QString("The user reads this page, which the question can be about: %1\n%2\n\n%3%4").
                arg(pageTitle(page.first()), page.first().text.left(300).simplified(),
                    earlier.isEmpty() ? "The question to find words for: " : "", user);
    }
    return QJsonArray({QJsonObject({{"role", "system"}, {"content", system}}),
                       QJsonObject({{"role", "user"}, {"content", user}})});
}

QVector<HelpSearch::Item> HelpSearch::parts(const Item &page) const
{
    const QString link = page.link.section('#', 0, 0);
    QVector<Item> res;
    if (mLisp && link.startsWith(KnowledgeBase::lispReference())) {
        return mLisp->parts(page);
    }
    for (const auto &item: mItems) {
        if (link.isEmpty() ? !item.isArticle && item.title == page.title && item.place == page.place && res.isEmpty() :
                             item.link.section('#', 0, 0) == link) {
            res.append(item);
        }
    }
    if (res.isEmpty() && !page.text.trimmed().isEmpty()) {
        res.append(page);
        res.last().isArticle = !link.isEmpty();
        if (link.isEmpty()) {
            res.last().link = "page:open";
        }
    }
    return res;
}

QString HelpSearch::linkOf(const Item &page) const
{
    const QString link = page.link.isEmpty() ? parts(page).value(0).link : page.link;
    return link == "page:open" ? QString() : link;
}

QVector<HelpSearch::Item> HelpSearch::searchChanges(const QString &query, int num) const
{
    static const QRegularExpression rxNumber("\\b\\d\\.\\d\\d?\\b");

    QVector<Item> res;
    if (!mChanges) {
        return res;
    }
    if (const QString number = rxNumber.match(query).captured(); !number.isEmpty()) {
        for (const auto &v: mVersions) {
            if (v.number.startsWith(number)) {
                Item i;
                i.section = QObject::tr("Changelogs");
                i.title = v.product + " " + v.name;
                i.link = v.link;
                res.append(i);
            }
        }
    }
    const QString rest = QString(query).remove(rxNumber);
    const QStringList words = terms(rest, true);
    for (const auto &h: mChanges->search(rest, mChanges->mItems.size(), true)) {
        const auto &has = h.item->titleTerms;
        if (std::all_of(words.begin(), words.end(), [&](const QString &w) {
            return std::any_of(has.begin(), has.end(), [&](const QString &t) { return t.startsWith(w); });
        })) {
            res.append(*h.item);
            if (res.size() >= num) {
                break;
            }
        }
    }
    return res;
}

QVector<HelpSearch::Item> HelpSearch::searchLisp(const QString &query, int num, bool typing, bool *isName) const
{
    static const QRegularExpression rxSpace("[\\s()'\"`,;]+");

    *isName = false;
    QVector<Item> res;
    if (!mLisp) {
        return res;
    }

    // The question mark can be the end of a question, or of a name such as list?
    const QStringList words = query.toLower().split(rxSpace, Qt::SkipEmptyParts);
    QStringList names = words;
    for (const auto &w: words) {
        if (w.endsWith('?')) {
            names.append(w.chopped(1));
        }
    }
    names.removeDuplicates();
    for (const auto &name: names) {
        // A word such as if or send is only meant as the function when there is nothing else, and so is a question mark alone
        if (words.size() > 1 && !name.contains('-') && (!name.endsWith('?') || name == "?")) {
            continue;
        }
        for (const auto &item: mLisp->mItems) {
            if (res.size() < num && item.heading.toLower() == name) {
                res.append(item);
                *isName = true;
            }
        }
    }
    for (const auto &h: mLisp->search(query, 3 * num, typing)) {
        if (res.size() < num && h.hasAll && std::none_of(res.begin(), res.end(), [&](const Item &i) {
            return i.link == h.item->link;
        })) {
            res.append(*h.item);
        }
    }
    return res;
}

QVector<HelpSearch::Item> HelpSearch::changes(const QString &question, const QString &words, const QVector<Turn> &earlier,
                                              const QVector<Item> &page, bool *isMain) const
{
    static const auto opt = QRegularExpression::CaseInsensitiveOption;
    // Which version something is in and what is different, and words that can also be about something else. How to change a
    // setting is not about a change.
    static const QRegularExpression rxMain("\\b(changelogs?|(what|whats|what's|what is|what are the) (new|changes)|"
                                           "what (has |have |was )?changed|changes (in|since|between)|"
                                           "new (in|features?|functions?)|(is|are) new|"
                                           "(which|what|first|latest|newest|last|new|old|older|newer|earlier|previous) "
                                           "(vesc[ -]?tool |firmware )?(versions?|releases?|firmware|fw)|when (was|were|did)|"
                                           "since (when|which|what|version|firmware)|introduced|"
                                           "(was|were|been|got) (\\w+ )?(added|removed|fixed|changed)|"
                                           "(added|removed|fixed|changed) (in|since)|no longer|"
                                           "after (the |an |my )?(\\w+ )?(update|upgrade|updating|upgrading))\\b", opt);
    static const QRegularExpression rxAlso("\\b(bugs?|supports?|supported|versions?|added|removed|fixed|changed)\\b", opt);
    // For a question in another language
    static const QRegularExpression rxWords("\\b(changelogs?|versions?|release notes)\\b", opt);
    static const QRegularExpression rxNumber("\\b[1-9]\\.\\d\\d(\\.\\d+)?\\b(?!\\s*(V|volts?|A|amps?|ohms?|mm|m|k?Hz|k?W|m?s|"
                                             "x)\\b)", opt);
    static const QRegularExpression rxTool("\\b(vesc[ -]?tool|tool|app|mobile|phone|android|ios|windows|linux|macos)\\b", opt);
    static const QRegularExpression rxFirmware("\\b(firmware|fw)\\b", opt);
    static const QRegularExpression rxLatest("\\b(latest|newest|new|different|differently)\\b", opt);

    *isMain = false;
    QVector<Item> res;
    if (!mChanges) {
        return res;
    }

    QStringList numbers;
    for (const auto &m: rxNumber.globalMatch(question)) {
        numbers.append(m.captured());
    }
    const QString open = !page.isEmpty() && page.first().link.startsWith(KnowledgeBase::changelogs()) ?
                page.first().title.section(" Changelog", 0, 0) : QString();
    auto isAsked = [&](const Version &v) {
        for (const auto &n: numbers) {
            if (v.number == n || v.number.startsWith(n + ".")) {
                return true;
            }
        }
        return false;
    };
    const bool hasVersion = std::any_of(mVersions.begin(), mVersions.end(), isAsked);
    // Such as "And field weakening?" after "When was MTPA added?"
    const bool goesOn = !earlier.isEmpty() && question.size() < 40 && earlier.last().question.contains(rxMain);
    *isMain = hasVersion || !open.isEmpty() || goesOn || question.contains(rxMain);
    if (!*isMain && !question.contains(rxAlso) && !words.contains(rxWords)) {
        return res;
    }

    // What it is about besides that, or the question before it. When there is nothing, all of a version is asked for.
    auto subject = [&](const QString &str) {
        return terms(QString(str).remove(rxNumber).remove(rxMain).remove(rxAlso).remove(rxWords).
                     remove(rxTool).remove(rxFirmware).remove(rxLatest), true);
    };
    QStringList about = subject(question);
    if (about.isEmpty() && numbers.isEmpty() && !earlier.isEmpty()) {
        about = subject(earlier.last().question);
    }
    if (open.isEmpty() && !page.isEmpty()) {
        Item title = page.first();
        title.place.clear();
        about += subject(pageTitle(title));
    }

    QVector<const Item*> lines;
    int numInVersion = 0;
    if (!about.isEmpty()) {
        // Those of the version that is asked about first, by what is asked, as the words of the model can be about more
        for (bool inVersion: {true, false}) {
            const auto hits = mChanges->search((inVersion ? about : about + subject(words)).join(' '), mChanges->mItems.size());
            for (const auto &h: hits) {
                const bool is = std::any_of(mVersions.begin(), mVersions.end(), [&](const Version &v) {
                    return isAsked(v) && h.item->link.startsWith(v.link + "/");
                });
                if (is == inVersion && lines.size() < maxChanges && (is || h.score > 0.4 * hits.first().score)) {
                    lines.append(h.item);
                    numInVersion += is;
                }
            }
        }
    }

    // What happened in a version, when it does not say much about the subject
    const bool isWhole = about.isEmpty() || (hasVersion && numInVersion < 3);
    const bool tool = question.contains(rxTool), firmware = question.contains(rxFirmware);
    QStringList products;
    for (const auto &v: mVersions) {
        if (!products.contains(v.product)) {
            products.append(v.product);
        }
    }
    for (const auto &product: products) {
        // An overview is only of the one that is asked about, and a line can be in the other one
        const bool isTool = product != "Firmware";
        if (open.isEmpty() ? isWhole && tool != firmware && isTool != tool : open != product) {
            continue;
        }

        Item i;
        i.section = QObject::tr("Changelogs");
        i.title = product + " Changelog";
        i.isArticle = true;
        bool first = true;
        for (const auto &v: mVersions) {
            if (v.product != product) {
                continue;
            }
            QString text;
            for (auto l: lines) {
                if (l->link.startsWith(v.link + "/")) {
                    text += "- " + l->title + "\n";
                }
            }
            if (isWhole && (hasVersion ? isAsked(v) : first)) {
                text = v.text;
            }
            first = false;
            if (!text.isEmpty()) {
                i.text += product + " " + v.name + ":\n" + text;
                if (i.link.isEmpty()) {
                    i.link = v.link;
                }
            }
        }
        // The best line is what its number opens
        for (auto l: lines) {
            if (l->link.section('#', 0, 0) == i.link.section('#', 0, 0)) {
                i.link = l->link;
                break;
            }
        }
        if (!i.text.isEmpty()) {
            i.isOpen = !open.isEmpty();
            if (tool && isTool) {
                res.prepend(i);
            } else {
                res.append(i);
            }
        }
    }
    return res;
}

// Without the heading of the part
QString HelpSearch::pageTitle(const Item &item)
{
    QString res = item.heading.isEmpty() ? item.title : item.title.chopped(item.heading.size() + 2);
    if (!item.place.isEmpty()) {
        res += " (" + item.place + ")";
    }
    return res;
}

// By the places in the lists, as the scores of two queries can not be compared
QVector<HelpSearch::Item> HelpSearch::find(const QString &question, const QString &words, int num,
                                           const QVector<Turn> &earlier, const QVector<Item> &page) const
{
    QHash<const Item*, double> scores;
    QVector<const Item*> order;
    // A question such as "and how do I turn it off?" does not say what it is about, so it is also searched with the last
    // ones before it and the title of the page that is open. Alone it counts less then, but enough for one about something
    // else. One or two words with a page open are more like a search than a question about it.
    const bool alone = earlier.isEmpty() && page.isEmpty();
    const bool few = earlier.isEmpty() && question.simplified().count(' ') < 2;
    QVector<QPair<QString, double>> queries = {{question, alone || few ? 1.0 : 0.5}, {words, 1.0}};
    if (!alone) {
        QString together = question;
        if (!page.isEmpty()) {
            together += " " + pageTitle(page.first());
        }
        for (const auto &t: earlier.last(qMin(maxTurns, int(earlier.size())))) {
            together += " " + t.question;
        }
        queries.append({together, 1.0});
    }
    // Names such as @hw, hw_conf.c and l_current_max say what it is about, also when the page or the words are about
    // something else
    static const QRegularExpression rxName("@\\w[\\w-]*|\\w+(?:[_.]\\w+)*_\\w+(?:\\.\\w+)?");
    QStringList names;
    for (const auto &m: rxName.globalMatch(question)) {
        names.append(m.captured());
    }
    queries.append({names.join(' '), 1.0});
    QVector<QPair<QVector<Hit>, double>> lists;
    for (const auto &[query, weight]: queries) {
        lists.append({search(query, 3 * num), weight});
    }
    if (!page.isEmpty() && !page.first().isArticle) {
        // What the panel proposes below the help text, as that is often short
        const Item &open = page.first();
        lists.append({related(open.title, open.place, open.text, 4), 1.0});
    }
    for (const auto &[hits, weight]: lists) {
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
    bool isMain = false;
    const auto changed = changes(question, words, earlier, page, &isMain);
    if (!page.isEmpty() && (changed.isEmpty() || !changed.first().isOpen)) {
        // The parts that fit best, and those that fit the same in the order of the page. Not by its title, as they all have
        // that.
        QVector<Item> open = page;
        QHash<QString, double> byLink;
        const bool isLisp = mLisp && page.first().link.startsWith(KnowledgeBase::lispReference());
        const HelpSearch *index = isLisp ? mLisp.data() : this;
        const auto hits = index->search(question + " " + words + " " +
                                        (earlier.isEmpty() ? QString() : earlier.last().question), index->mItems.size());
        for (const auto &h: hits) {
            byLink.insert(h.item->link, h.score);
        }
        std::stable_sort(open.begin(), open.end(), [&](const Item &a, const Item &b) {
            return byLink.value(a.link) > byLink.value(b.link);
        });
        for (auto &item: open.first(qMin(maxOpen, int(open.size())))) {
            item.isOpen = true;
            res.append(item);
            texts.insert(item.text);
            pages[item.link.section('#', 0, 0)] = 2;
        }
    }
    // After the best of the others when they are not what the question is about
    if (!isMain && res.isEmpty() && !order.isEmpty()) {
        res.append(*order.first());
        texts.insert(order.first()->text);
        pages[order.first()->link.section('#', 0, 0)] = 1;
    }
    res += changed;
    // Those that the question has the name of, and otherwise the best ones when it is about scripts. When it has a name that
    // is not in the reference, the others are more likely to have it.
    static const QRegularExpression rxLisp("\\b(lisp|lispbm|lbm|scripts?|scripting|functions?|extensions?)\\b",
                                           QRegularExpression::CaseInsensitiveOption);
    bool isName = false;
    auto lisp = searchLisp(question, 2, false, &isName);
    if (!isName) {
        lisp = question.contains(rxLisp) ? searchLisp(QString(question).remove(rxLisp), names.isEmpty() ? 2 : 1, false, &isName) :
                                                  QVector<Item>();
    }
    for (int i = 0;i < lisp.size();i++) {
        if (res.size() < num && !texts.contains(lisp.at(i).text)) {
            res.insert(isName ? i : res.size(), lisp.at(i));
            texts.insert(lisp.at(i).text);
        }
    }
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
    if (!items.isEmpty() && items.first().isOpen) {
        user += QString("The user has the page \"%1\" open while asking, so words such as \"this\" are about it.\n").
                arg(pageTitle(items.first()));
    }
    user += "Question: " + question.trimmed();

    return QJsonArray({QJsonObject({{"role", "system"}, {"content", system}}),
                       QJsonObject({{"role", "user"}, {"content", user}})});
}
