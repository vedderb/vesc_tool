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
#include <QCloseEvent>
#include <QDesktopServices>
#include <QHBoxLayout>
#include <QMainWindow>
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
    // While the panel slides in and out its content keeps its width and is cut off at the edge of the window, so it
    // is in a frame that is not laid out
    mContent = new QWidget;
    mContent->setLayout(layout);
    mContent->setMinimumWidth(320);
    auto frame = new QWidget;
    frame->setMinimumWidth(320);
    mContent->setParent(frame);
    frame->installEventFilter(this);
    setWidget(frame);
    // It slides sideways, and above or below the pages it would be too low to read
    setAllowedAreas(Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea);

    // The slide is moved on by a timer, by the time since the last step but at most 20 ms, so that a step that takes
    // long, such as the first one, makes it slower instead of making it jump
    mSlide = new QVariantAnimation(this);
    mSlideTimer = new QTimer(this);
    mSlideTimer->setTimerType(Qt::PreciseTimer);
    mSlideTimer->setInterval(16);
    connect(mSlideTimer, &QTimer::timeout, this, [this]() {
        mSlide->setCurrentTime(mSlide->currentTime() + qMin(mSlideTime.restart(), qint64(20)));
        if (mSlide->state() == QAbstractAnimation::Stopped) {
            mSlideTimer->stop();
        }
    });
    connect(mSlide, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
        auto mw = qobject_cast<QMainWindow*>(parentWidget());
        if (mw && mSlide->state() != QAbstractAnimation::Stopped) {
            mw->resizeDocks({this}, {value.toInt()}, Qt::Horizontal);
        }
    });
    connect(mSlide, &QVariantAnimation::finished, this, [this]() {
        // Hidden first, as the minimum width and the title bar would widen it again for a frame
        bool closed = mSlide->endValue().toInt() < mWidth;
        if (closed) {
            hide();
        }
        widget()->setMinimumWidth(320);
        if (auto bar = titleBarWidget()) {
            setTitleBarWidget(nullptr);
            bar->deleteLater();
        }
        mContent->setGeometry(widget()->rect());
        if (closed) {
            // Opened at once, such as in a narrow window, it has the width it had
            if (auto mw = qobject_cast<QMainWindow*>(parentWidget())) {
                mw->resizeDocks({this}, {mWidth}, Qt::Horizontal);
            }
        } else if (mPos >= 0 && mHistory.at(mPos).text.contains("<img")) {
            render(true);
        }
    });

    // The key and the menu slide the panel in and out, instead of showing and hiding it at once
    disconnect(toggleViewAction(), &QAction::triggered, this, nullptr);
    connect(toggleViewAction(), &QAction::triggered, this, &HelpPanel::slide);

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
    slide(true);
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

// The close button of the title bar slides it out like the key
void HelpPanel::closeEvent(QCloseEvent *event)
{
    if (isFloating()) {
        QDockWidget::closeEvent(event);
        return;
    }
    event->ignore();
    slide(false);
}

// Docked in a window on screen the panel slides in and out, unless the window has to get larger for it
void HelpPanel::slide(bool open)
{
    auto mw = qobject_cast<QMainWindow*>(parentWidget());
    bool sliding = mSlide->state() != QAbstractAnimation::Stopped;
    if (!sliding) {
        if (isVisible()) {
            mWidth = width();
        } else if (mWidth == 0) {
            mWidth = qMax(320, mContent->sizeHint().width());
        }
    }

    if (!mw || !mw->isVisible() || isFloating() || (!isVisible() && mw->width() - mw->minimumWidth() < mWidth)) {
        if (sliding) {
            mSlide->setCurrentTime(mSlide->duration());
        }
        setVisible(open);
        return;
    }

    if (open == isVisible() && !sliding) {
        return;
    }

    // It slides from and to the narrowest it gets. The buttons of the title bar keep the panel as wide as they are, so
    // while it slides it has an empty bar of the same height.
    if (!titleBarWidget()) {
        auto bar = new QWidget;
        auto strut = new QHBoxLayout(bar);
        strut->setContentsMargins(0, 0, 0, 0);
        strut->addStrut(layout()->minimumSize().height());
        setTitleBarWidget(bar);
    }
    widget()->setMinimumWidth(1);
    int narrowest = layout()->minimumSize().width();
    mSlide->stop();
    mSlide->setStartValue(isVisible() ? width() : narrowest);
    mSlide->setEndValue(open ? mWidth : narrowest);
    // In it slows down to a stop, out it gets faster until it is gone
    mSlide->setDuration(open ? 200 : 170);
    mSlide->setEasingCurve(open ? QEasingCurve::OutCubic : QEasingCurve::InQuad);
    toggleViewAction()->setChecked(open);
    mSlide->start();
    mSlide->pause();
    mSlideTime.start();
    mSlideTimer->start();
    // Narrow before it is shown, as showing it lays out the window at once
    if (!isVisible()) {
        mw->resizeDocks({this}, {narrowest}, Qt::Horizontal);
        show();
    }
}

void HelpPanel::resizeEvent(QResizeEvent *event)
{
    QDockWidget::resizeEvent(event);

    // Images are sized to the width of the panel when the page is rendered, which does not change while it slides
    if (mSlide->state() == QAbstractAnimation::Stopped && mPos >= 0 && mHistory.at(mPos).text.contains("<img")) {
        render(true);
    }
}

bool HelpPanel::eventFilter(QObject *watched, QEvent *event)
{
    // The content fills the panel, but while it slides it keeps the width of the open panel
    if (watched == widget() && event->type() == QEvent::Resize) {
        int w = mSlide->state() != QAbstractAnimation::Stopped ? qMax(widget()->width(), mWidth) : widget()->width();
        mContent->setGeometry(0, 0, w, widget()->height());
    }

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
        showKnowledgeBase();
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
    const Page &p = mHistory.at(mPos);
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
    showRelated(p.link.isEmpty() ? QTextDocumentFragment::fromHtml(p.title).toPlainText() : QString(),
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
