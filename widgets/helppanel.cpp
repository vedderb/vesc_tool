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

#include "helppanel.h"
#include "helpdialog.h"
#include "utility.h"
#include <QApplication>
#include <QDesktopServices>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QTextDocumentFragment>
#include <QStyledItemDelegate>
#include <algorithm>

// Wrapped items are measured as wide as the list, but drawn inside the side padding of the style
// sheet, which would cut off the last line of the ones that only just fit
class EntryDelegate : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        QStyleOptionViewItem o(option);
        o.rect.setWidth(o.rect.width() - 20);
        return QStyledItemDelegate::sizeHint(o, index);
    }
};

HelpPanel::HelpPanel(QWidget *parent) : QDockWidget(tr("Help"), parent)
{
    setObjectName("helpPanel");

    mKb = new KnowledgeBase(this);
    mBrowser = new QTextBrowser;
    mList = new QListWidget;
    mRelated = new QListWidget;
    mStack = new QStackedWidget;
    mTitle = new QLabel;
    mBack = new QToolButton;
    mForward = new QToolButton;
    mSearch = new QLineEdit;
    auto home = new QToolButton;

    mBack->setIcon(QIcon(Utility::getIcon("icons/chevron_l.png")));
    mBack->setToolTip(tr("Back"));
    mForward->setIcon(QIcon(Utility::getIcon("icons/chevron_r.png")));
    mForward->setToolTip(tr("Forward"));
    home->setIcon(QIcon(Utility::getIcon("icons/Home-96.png")));
    home->setToolTip(tr("Glossary and FAQ"));
    mSearch->setPlaceholderText(tr("Search glossary and FAQ"));
    mSearch->setClearButtonEnabled(true);
    mTitle->setWordWrap(true);
    mTitle->setProperty("dialogTitle", true);
    mBrowser->setOpenLinks(false);
    mBrowser->setFrameShape(QFrame::NoFrame);
    mBrowser->viewport()->setAutoFillBackground(false);
    mBrowser->document()->setDocumentMargin(0);
    mRelated->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    mRelated->viewport()->installEventFilter(this);
    for (auto list: {mList, mRelated}) {
        list->setProperty("helpEntries", true);
        list->setFrameShape(QFrame::NoFrame);
        list->setWordWrap(true);
        list->setResizeMode(QListView::Adjust);
        list->setItemDelegate(new EntryDelegate(list));
        connect(list, &QListWidget::itemClicked, this, [this](QListWidgetItem *item) {
            openUrl(QUrl(item->data(Qt::UserRole).toString()));
        });
    }

    auto page = new QWidget;
    auto pageLayout = new QVBoxLayout(page);
    pageLayout->setContentsMargins(0, 0, 0, 0);
    pageLayout->addWidget(mBrowser, 1);
    pageLayout->addWidget(mRelated);
    mStack->addWidget(page);
    mStack->addWidget(mList);

    auto bar = new QHBoxLayout;
    bar->addWidget(mBack);
    bar->addWidget(mForward);
    bar->addWidget(home);
    bar->addWidget(mSearch);
    auto layout = new QVBoxLayout;
    layout->addLayout(bar);
    layout->addWidget(mTitle);
    layout->addWidget(mStack);
    auto w = new QWidget;
    w->setLayout(layout);
    w->setMinimumWidth(320);
    setWidget(w);

    connect(mBack, &QToolButton::clicked, this, [this]() { mPos--; render(); });
    connect(mForward, &QToolButton::clicked, this, [this]() { mPos++; render(); });
    connect(home, &QToolButton::clicked, this, [this]() {
        QSignalBlocker b(mSearch);
        mSearch->clear();
        showKnowledgeBase();
    });
    connect(mSearch, &QLineEdit::textChanged, this, &HelpPanel::showKnowledgeBase);
    connect(mBrowser, &QTextBrowser::anchorClicked, this, &HelpPanel::openUrl);
    connect(mKb, &KnowledgeBase::updated, this, [this]() {
        populateList();
        if (mPos >= 0) {
            render(true);
        }
    });
    connect(mKb, &KnowledgeBase::imageReady, this, [this](const QUrl &url) {
        if (mPos >= 0 && mHistory.at(mPos).text.contains(url.toString())) {
            render(true);
        }
    });
}

void HelpPanel::showText(const QString &title, const QString &text, bool monospace)
{
    Page p;
    p.title = title;
    p.text = text;
    p.monospace = monospace;

    // Shown before rendering, so that images are sized to the width of the panel
    show();
    raise();
    push(p);
}

void HelpPanel::showKnowledgeBase(const QString &query)
{
    Page p;
    p.title = tr("Glossary and FAQ");
    p.text = query;
    p.generated = true;

    // Typing filters the list on screen instead of adding a page for every key
    if (mPos >= 0 && mHistory.at(mPos).generated) {
        mHistory[mPos] = p;
        render();
    } else {
        push(p);
    }
}

// The panel of the main window, or none when a modal dialog is open, as that blocks input to the panel
HelpPanel *HelpPanel::find()
{
    if (QApplication::activeModalWidget()) {
        return nullptr;
    }

    for (auto w: QApplication::topLevelWidgets()) {
        if (auto p = w->findChild<HelpPanel*>()) {
            return p;
        }
    }
    return nullptr;
}

void HelpPanel::resizeEvent(QResizeEvent *event)
{
    QDockWidget::resizeEvent(event);

    // Images are sized to the width of the panel when the page is rendered
    if (mPos >= 0 && mHistory.at(mPos).text.contains("<img")) {
        render(true);
    }
}

bool HelpPanel::eventFilter(QObject *watched, QEvent *event)
{
    // A new width wraps the proposals onto another number of lines
    if (watched == mRelated->viewport() && event->type() == QEvent::Resize) {
        fitRelated();
    }
    return QDockWidget::eventFilter(watched, event);
}

void HelpPanel::showEvent(QShowEvent *event)
{
    QDockWidget::showEvent(event);

    // The knowledge base is only read and downloaded once the panel is used
    mKb->refresh();
    if (mPos < 0) {
        render();
    }
}

void HelpPanel::push(const Page &page)
{
    mHistory.resize(mPos + 1);
    mHistory.append(page);
    if (mHistory.size() > 100) {
        mHistory.removeFirst();
    }
    mPos = mHistory.size() - 1;
    render();
}

void HelpPanel::render(bool keepScroll)
{
    Page start;
    start.title = tr("Help");
    start.text = tr("Click the help button next to a setting to show its description here, or search the "
                    "glossary and FAQ of VESC Labs above.");
    const Page &p = mPos < 0 ? start : mHistory.at(mPos);
    int scroll = mBrowser->verticalScrollBar()->value();

    mTitle->setText(p.title);
    mBack->setEnabled(mPos > 0);
    mForward->setEnabled(mPos < mHistory.size() - 1);

    if (p.generated) {
        QSignalBlocker b(mSearch);
        mSearch->setText(p.text);
        filterList(p.text);
        mStack->setCurrentWidget(mList);
        return;
    }

    mStack->setCurrentIndex(0);
    QString text = p.text;
    if (!p.link.isEmpty()) {
        text += QString("<p><a href=\"%1\">%2</a></p>").arg(p.link.toHtmlEscaped(), tr("Open on vesclabs.com"));
    }

    mBrowser->setFont(p.monospace ? QFont("DejaVu Sans Mono") : font());
    if (text.trimmed().startsWith('#')) {
        mBrowser->setMarkdown(text);
    } else {
        mBrowser->setText(mKb->localImages(text, mBrowser->viewport()->width() - 10));
    }

    // The entries of the knowledge base already link to the others they mention
    showRelated(mPos >= 0 && p.link.isEmpty() ? QTextDocumentFragment::fromHtml(p.title).toPlainText() : QString(),
                mBrowser->toPlainText());

    HelpDialog::setReadingSpacing(mBrowser);
    mBrowser->verticalScrollBar()->setValue(keepScroll ? scroll : 0);
}

void HelpPanel::openUrl(const QUrl &url)
{
    if (url.isRelative() && url.path().isEmpty()) {
        mBrowser->scrollToAnchor(url.fragment());
    } else if (auto e = mKb->entryByLink(url); e && (mPos < 0 || e->link != mHistory.at(mPos).link)) {
        // The link to the entry on screen is the one to open it on the site
        Page p;
        p.title = e->title;
        p.text = e->html;
        p.link = e->link;
        if (!e->note.isEmpty()) {
            p.text.prepend(QString("<p style=\"color:%1\"><i>%2</i></p>").
                           arg(Utility::getAppHexColor("mutedText"), e->note.toHtmlEscaped()));
        }
        push(p);
    } else {
        QDesktopServices::openUrl(url);
    }
}

void HelpPanel::populateList()
{
    mList->clear();
    if (mKb->entries().isEmpty()) {
        mList->addItem(tr("Downloaded from vesclabs.com when online"));
        mList->item(0)->setFlags(Qt::NoItemFlags);
        return;
    }

    QString section;
    for (const auto &e: mKb->entries()) {
        if (e.section != section) {
            section = e.section;
            addHeader(mList, section);
        }

        addEntry(mList, e)->setData(Qt::UserRole + 1, e.text);
    }

    filterList(mSearch->text());
}

// Hides the entries that do not contain the query, and the sections that are left without entries
void HelpPanel::filterList(const QString &query)
{
    if (mKb->entries().isEmpty()) {
        return;
    }

    QListWidgetItem *header = nullptr;
    bool any = false;
    for (int i = 0;i < mList->count();i++) {
        QListWidgetItem *item = mList->item(i);
        if (item->data(Qt::UserRole).isNull()) {
            if (header) {
                header->setHidden(!any);
            }
            header = item;
            any = false;
            continue;
        }

        bool match = item->text().contains(query, Qt::CaseInsensitive) ||
                     item->data(Qt::UserRole + 1).toString().contains(query, Qt::CaseInsensitive);
        item->setHidden(!match);
        any |= match;
    }

    if (header) {
        header->setHidden(!any);
    }
}

// Proposes the entries of the knowledge base that are about the same as the help text, below it
void HelpPanel::showRelated(const QString &title, const QString &text)
{
    mRelated->clear();
    if (!title.isEmpty()) {
        // In the order of the sections, so that each gets one header
        auto related = mKb->related(title, text);
        std::sort(related.begin(), related.end());
        QString section;
        for (auto e: related) {
            if (e->section != section) {
                section = e->section;
                addHeader(mRelated, section);
            }
            addEntry(mRelated, *e);
        }
    }

    mRelated->setVisible(mRelated->count() > 0);
    fitRelated();
}

// The proposals are as high as their wrapped entries, so that the help text gets the rest of the panel
// Measured from the laid out rows, as sizeHintForRow does not know the width that the rows wrap at
void HelpPanel::fitRelated()
{
    mRelated->doItemsLayout();
    int height = 0;
    for (int i = 0;i < mRelated->count();i++) {
        height += mRelated->visualItemRect(mRelated->item(i)).height();
    }
    mRelated->setFixedHeight(height + 2 * mRelated->frameWidth());
}

void HelpPanel::addHeader(QListWidget *list, const QString &section)
{
    auto header = new QListWidgetItem(section, list);
    header->setFlags(Qt::NoItemFlags);
    QFont f = header->font();
    f.setBold(true);
    header->setFont(f);
}

QListWidgetItem *HelpPanel::addEntry(QListWidget *list, const KnowledgeBase::Entry &e)
{
    auto item = new QListWidgetItem(e.title, list);
    item->setData(Qt::UserRole, e.link);
    item->setToolTip(e.section);
    return item;
}
