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
#include "helpask.h"
#include "helpreport.h"
#include "llm/llmclient.h"
#include "llm/llmhelplog.h"
#include "llm/llmlocal.h"
#include "vescinterface.h"
#include "utility.h"
#include "docarchive.h"
#include <QJsonArray>
#include <QJsonObject>
#include <QApplication>
#include <QCloseEvent>
#include <QDesktopServices>
#include <QHBoxLayout>
#include <QAbstractTextDocumentLayout>
#include <QPainter>
#include <QTextBlock>
#include <QTextCursor>
#include <QRegularExpression>
#include <QMainWindow>
#include <QVBoxLayout>
#include <QScrollBar>
#include <QTextDocumentFragment>
#include <QStyledItemDelegate>
#include <QSettings>

// The side padding and the margins of the entries in the style sheet
static const int kPadX = 10;
static const int kPadY = 9;
// Where an entry is, in smaller text below its title
static const int kPlaceRole = Qt::UserRole + 1;
// In the outline: the number of the heading on its page, or 0 for the start of the page, and what the filter looks in
static const int kHeadingRole = Qt::UserRole + 2;
static const int kFilterRole = Qt::UserRole + 3;

// An entry is its title, wrapped, and where it is in smaller text below. Wrapped items are measured as wide as the list,
// but drawn inside the side padding of the style sheet, which would cut off the last line of the ones that only just fit.
// The list also asks for the size of an item with other widths than it draws it with, so it is that of the viewport.
class EntryDelegate : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        const int width = textWidth(option);
        QStyleOptionViewItem o(option);
        if (!index.flags().testFlag(Qt::ItemIsEnabled)) {
            o.rect.setWidth(width + 2 * kText);
            return QStyledItemDelegate::sizeHint(o, index);
        }

        int height = textHeight(option.font, width, index.data().toString()) + 2 * kPadY;
        const QString place = index.data(kPlaceRole).toString();
        if (!place.isEmpty()) {
            height += textHeight(small(option.font), width, place);
        }
        return QSize(width, height);
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        if (!index.flags().testFlag(Qt::ItemIsEnabled)) {
            QStyledItemDelegate::paint(painter, option, index);
            return;
        }

        QStyleOptionViewItem o(option);
        initStyleOption(&o, index);
        const QString title = o.text;
        o.text.clear();
        o.widget->style()->drawControl(QStyle::CE_ItemViewItem, &o, painter, o.widget);

        const int width = textWidth(option);
        const int titleHeight = textHeight(option.font, width, title);
        QRect r(option.rect.left() + kPadX + kText, option.rect.top() + kPadY, width, titleHeight);
        painter->save();
        painter->setFont(option.font);
        painter->setPen(Utility::getAppQColor("titleText"));
        painter->drawText(r, Qt::TextWordWrap, title);

        const QString place = index.data(kPlaceRole).toString();
        r.moveTop(r.top() + titleHeight);
        r.setHeight(textHeight(small(option.font), width, place));
        painter->setFont(small(option.font));
        painter->setPen(Utility::getAppQColor("mutedText"));
        painter->drawText(r, Qt::TextWordWrap, place);
        painter->restore();
    }

private:
    // Between the padding and the text, as the style has it
    static const int kText = 3;

    static int textWidth(const QStyleOptionViewItem &option)
    {
        auto list = qobject_cast<const QListView*>(option.widget);
        return (list ? list->viewport()->width() : option.rect.width()) - 2 * (kPadX + kText);
    }

    static QFont small(QFont font)
    {
        font.setPointSizeF(font.pointSizeF() * 0.85);
        return font;
    }

    static int textHeight(const QFont &font, int width, const QString &text)
    {
        return QFontMetrics(font).boundingRect(QRect(0, 0, width, 10000), Qt::TextWordWrap, text).height();
    }
};

HelpPanel::HelpPanel(QWidget *parent) : QDockWidget(tr("Help"), parent)
{
    setObjectName("helpPanel");

    mKb = new KnowledgeBase(this);
    mBrowser = new QTextBrowser;
    mList = new QListWidget;
    mRelated = new QListWidget;
    mOutlineButton = new QToolButton;
    mOutline = new QWidget;
    mOutlineFilter = new QLineEdit;
    mOutlineList = new QListWidget;
    mStack = new QStackedWidget;
    mTitle = new QLabel;
    mBack = new QToolButton;
    mForward = new QToolButton;
    mIncorrect = new QPushButton(tr("Feedback"));
    mSearch = new QPlainTextEdit;
    mAskButton = new QPushButton(tr("Ask"));
    mNewButton = new QPushButton;
    mModelLabel = new QLabel;
    mAsk = new HelpAsk(this);
    mModel = new LlmClient(this);
    mAnswerTimer = new QTimer(this);
    auto home = new QToolButton;

    mBack->setIcon(QIcon(Utility::getIcon("icons/chevron_l.png")));
    mBack->setToolTip(tr("Back"));
    mForward->setIcon(QIcon(Utility::getIcon("icons/chevron_r.png")));
    mForward->setToolTip(tr("Forward"));
    home->setIcon(QIcon(Utility::getIcon("icons/Home-96.png")));
    home->setToolTip(tr("Documentation, glossary and FAQ"));
    mOutlineButton->setIcon(QIcon(Utility::getIcon("icons/Outline-96.png")));
    mOutlineButton->setToolTip(tr("Contents: the terms of the glossary, or the headings of the text"));
    mOutlineButton->setCheckable(true);
    mSearch->setToolTip(tr("Searches the documentation, the glossary, the FAQ, the help texts of the settings and the "
                           "fault codes. Shift+Enter makes a new line and Esc clears it."));
    mModelLabel->setProperty("muted", true);
    mModelLabel->setWordWrap(true);
    mSearch->setTabChangesFocus(true);
    mSearch->installEventFilter(this);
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

    mOutlineFilter->setClearButtonEnabled(true);
    mOutlineList->setWordWrap(true);
    mOutlineList->setResizeMode(QListView::Adjust);
    mOutlineList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto outlineLayout = new QVBoxLayout(mOutline);
    outlineLayout->setContentsMargins(0, 0, 0, 0);
    outlineLayout->addWidget(mOutlineFilter);
    outlineLayout->addWidget(mOutlineList);
    mOutline->hide();
    connect(mOutlineButton, &QToolButton::clicked, this, [this](bool checked) {
        QSettings().setValue(mOutlineButton->property("setting").toString(), checked);
        render(true);
    });
    connect(mOutlineFilter, &QLineEdit::textChanged, this, [this](const QString &text) {
        for (int i = 0;i < mOutlineList->count();i++) {
            auto item = mOutlineList->item(i);
            item->setHidden(!item->data(kFilterRole).toString().contains(text.trimmed(), Qt::CaseInsensitive));
        }
        mOutlineList->scrollToItem(mOutlineList->currentItem());
    });
    connect(mOutlineFilter, &QLineEdit::returnPressed, this, [this]() {
        for (int i = 0;i < mOutlineList->count();i++) {
            if (!mOutlineList->item(i)->isHidden()) {
                openFromOutline(mOutlineList->item(i));
                break;
            }
        }
    });
    connect(mOutlineList, &QListWidget::itemClicked, this, &HelpPanel::openFromOutline);
    connect(mOutlineList, &QListWidget::itemActivated, this, &HelpPanel::openFromOutline);

    auto page = new QWidget;
    auto pageLayout = new QVBoxLayout(page);
    pageLayout->setContentsMargins(0, 0, 0, 0);
    mSplitter = new QSplitter(Qt::Vertical);
    mSplitter->setHandleWidth(8);
    mSplitter->setChildrenCollapsible(false);
    mSplitter->addWidget(mOutline);
    mSplitter->addWidget(mBrowser);
    pageLayout->addWidget(mSplitter, 1);
    mSplitterTimer = new QTimer(this);
    mSplitterTimer->setSingleShot(true);
    mSplitterTimer->setInterval(100);
    connect(mSplitterTimer, &QTimer::timeout, this, [this]() {
        if (hasPictures()) {
            render(true);
        }
    });
    connect(mSplitter, &QSplitter::splitterMoved, this, [this]() {
        const auto sizes = mSplitter->sizes();
        const bool isWide = mSplitter->orientation() == Qt::Horizontal;
        QSettings().setValue(isWide ? "help/outlineWidth" : "help/outlineHeight",
                             double(sizes.at(mSplitter->indexOf(mOutline))) / (sizes.at(0) + sizes.at(1)));
        if (isWide) {
            mSplitterTimer->start();
        }
    });
    pageLayout->addWidget(mRelated);
    mStack->addWidget(page);
    mStack->addWidget(mList);

    auto bar = new QHBoxLayout;
    bar->addWidget(mBack);
    bar->addWidget(mForward);
    bar->addWidget(home);
    bar->addWidget(mOutlineButton);
    bar->addStretch();
    bar->addWidget(mIncorrect);
    // As in the Lisp Assistant
    auto askBar = new QHBoxLayout;
    askBar->addWidget(mModelLabel, 1);
    askBar->addWidget(mNewButton);
    askBar->addWidget(mAskButton);
    auto layout = new QVBoxLayout;
    layout->addLayout(bar);
    layout->addWidget(mTitle);
    layout->addWidget(mStack, 1);
    layout->addWidget(mSearch);
    layout->addLayout(askBar);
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
    connect(mIncorrect, &QPushButton::clicked, this, [this]() { report(); });
    connect(home, &QToolButton::clicked, this, [this]() {
        setSearch(QString());
        showKnowledgeBase();
    });
    connect(mSearch, &QPlainTextEdit::textChanged, this, [this]() {
        // A server can be started while the panel is open
        if (mModelLabel->text().isEmpty() && mModelChecked.elapsed() > 10000) {
            mModelChecked.start();
            mModel->checkAvailable();
        }
        updateAsk();
        // The answer or the page stays on screen while a question about it is written
        if (!mSettingSearch && !canFollowUp() && !canAskPage()) {
            showKnowledgeBase(mSearch->toPlainText());
        }
    });
    connect(mNewButton, &QPushButton::clicked, this, [this]() {
        // What was typed with a page open is searched in all of the help
        const QString query = canAskPage() ? mSearch->toPlainText() : QString();
        setSearch(query);
        showKnowledgeBase(query);
        mSearch->setFocus();
    });
    connect(mBrowser->verticalScrollBar(), &QScrollBar::actionTriggered, this, [this]() { mFollowAnswer = false; });
    connect(mAskButton, &QPushButton::clicked, this, [this]() {
        if (mAsk->isBusy()) {
            mAsk->stop();
            if (auto a = lastAnswer()) {
                a->isDone = true;
                a->error = tr("Stopped");
            }
            updateAsk();
            render(true);
        } else {
            ask(mSearch->toPlainText());
        }
    });

    connect(mModel, &LlmClient::available, this, [this](const QString &name, bool onThisComputer) {
        // The name of a file has how it is compressed at the end, such as Q4_K_M
        static const QRegularExpression rxFile("([-_.](UD|GGUF|I?Q\\d\\w*|F16|BF16))+$",
                                               QRegularExpression::CaseInsensitiveOption);
        const QString model = QString(name).remove(rxFile).toHtmlEscaped();
        const QString host = onThisComputer ? tr("this computer") :
                                              QUrl(LlmClient::settingUrl()).host().toHtmlEscaped();
        mModelLabel->setText(name.isEmpty() ? QString() : QString("<span style=\"color:%1\">\u25cf</span> %2").
                             arg(Utility::getAppHexColor("positive"), tr("%1 on %2").arg(model, host)));
        mModelLabel->setToolTip(tr("This language model answers questions from the help"));
        updateAsk();
    });
    connect(LlmLocal::instance(), &LlmLocal::changed, mModel, &LlmClient::checkAvailable);

    mAnswerTimer->setSingleShot(true);
    mAnswerTimer->setInterval(100);
    connect(mAnswerTimer, &QTimer::timeout, this, [this]() {
        if (mPos >= 0 && questionPage() == &mHistory[mPos]) {
            render(true);
        }
    });
    connect(mAsk, &HelpAsk::status, this, [this](const QString &status) {
        if (auto a = lastAnswer()) {
            a->status = status;
            mAnswerTimer->start();
        }
    });
    connect(mAsk, &HelpAsk::sources, this, [this](const QVector<HelpSearch::Item> &items) {
        if (auto a = lastAnswer()) {
            a->sources = items;
            mAnswerTimer->start();
        }
    });
    connect(mAsk, &HelpAsk::text, this, [this](const QString &text) {
        if (auto a = lastAnswer()) {
            a->text = text;
            if (!mAnswerTimer->isActive()) {
                mAnswerTimer->start();
            }
        }
    });
    connect(mAsk, &HelpAsk::finished, this, [this](const QString &text, const QString &error) {
        if (auto a = lastAnswer()) {
            if (!text.isEmpty()) {
                a->text = text;
            }
            a->error = error;
            a->isDone = true;
            a->logId = mAsk->logId();
            mAnswerTimer->start();
        }
        updateAsk();
    });
    updateAsk();

    // Tables can be a pixel too wide, as the widths of their columns are rounded up
    connect(mBrowser->horizontalScrollBar(), &QScrollBar::rangeChanged, this, [this](int, int max) {
        mBrowser->setHorizontalScrollBarPolicy(max > 2 ? Qt::ScrollBarAsNeeded : Qt::ScrollBarAlwaysOff);
    });
    connect(mBrowser, &QTextBrowser::anchorClicked, this, &HelpPanel::openUrl);
    connect(mKb, &KnowledgeBase::updated, this, [this]() {
        mIndexValid = false;
        mOutlineOf.clear();
        for (auto &p: mHistory) {
            if (auto e = p.markdown ? mKb->entryByLink(p.link) : nullptr) {
                p.text = e->text;
            }
        }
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

void HelpPanel::showText(const QString &title, const QString &text, bool monospace, const QString &name,
                         const QString &place)
{
    Page p;
    p.title = title;
    p.name = name.isEmpty() ? QTextDocumentFragment::fromHtml(title).toPlainText() : name;
    p.place = place;
    p.text = text;
    p.monospace = monospace;

    // The last search has nothing to do with it
    setSearch(QString());

    // Shown before rendering, so that images are sized to the width of the panel
    slide(true);
    raise();
    push(p);
}

void HelpPanel::showPage(const QString &link)
{
    setSearch(QString());
    slide(true);
    raise();
    openUrl(QUrl(link));
}

void HelpPanel::showKnowledgeBase(const QString &query)
{
    Page p;
    p.title = query.trimmed().isEmpty() ? tr("Help") : tr("Search");
    p.text = query;
    p.generated = true;

    // Typing searches again on the same page instead of adding a page for every key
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
    placeOutline();

    // Images are sized to the width of the panel when the page is rendered, which does not change while it slides
    if (mSlide->state() == QAbstractAnimation::Stopped && hasPictures()) {
        render(true);
    }
}

bool HelpPanel::hasPictures() const
{
    return mPos >= 0 && (mHistory.at(mPos).text.contains("<img") || mHistory.at(mPos).text.contains("](documentation:"));
}

bool HelpPanel::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == mSearch && event->type() == QEvent::KeyPress) {
        auto e = static_cast<QKeyEvent*>(event);
        if ((e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) && !(e->modifiers() & Qt::ShiftModifier)) {
            searchEntered();
            return true;
        } else if (e->key() == Qt::Key_Escape && !mSearch->toPlainText().isEmpty()) {
            mSearch->clear();
            return true;
        }
    }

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

    // Only read once the panel is used
    mKb->read();
    mModelChecked.start();
    mModel->checkAvailable();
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
    mTitle->setToolTip(p.question ? p.name.toHtmlEscaped() : QString());
    mBack->setEnabled(mPos > 0);
    mForward->setEnabled(mPos < mHistory.size() - 1);
    // Each answer of a conversation has a link for it
    mIncorrect->setVisible(!p.question);
    mIncorrect->setText(p.generated ? tr("I Cannot Find It") : tr("Feedback"));
    mIncorrect->setToolTip(p.generated ? tr("Write down what you are looking for, so that it can be added. Also for "
                                            "feature requests.") :
                                         tr("Write down what is wrong or missing in this text and what it should say. "
                                            "Select the part that it is about first when the text is long."));
    updateOutline();

    if (p.generated) {
        setSearch(p.text);
        if (mListed != p.text) {
            populateList();
        }
        mStack->setCurrentWidget(mList);
        updateAsk();
        return;
    }

    mStack->setCurrentIndex(0);
    if (!keepScroll && canAskPage()) {
        // The search that found it is not a question about it
        setSearch(QString());
    }
    QString text = p.question ? answerText(p) : p.text;
    if (p.link.startsWith("http")) {
        text += QString("<p><a href=\"%1\">%2</a></p>").arg(p.link.toHtmlEscaped(), tr("Open on vesclabs.com"));
    }

    mBrowser->setFont(p.monospace ? QFont("DejaVu Sans Mono") : font());
    // The pictures also have to fit when the page before was so short that there is no scroll bar yet
    const auto bar = mBrowser->verticalScrollBar();
    const int width = mBrowser->viewport()->width() - 10 - (bar->isVisible() ? 0 : bar->sizeHint().width());
    if (p.markdown || p.question || text.trimmed().startsWith('#')) {
        mBrowser->setHtml(mKb->localImages(Utility::md2html(text), width, devicePixelRatioF()));
    } else {
        mBrowser->setText(mKb->localImages(text, width));
    }

    // The entries and pages of the knowledge base already link to the others they mention
    const auto items = p.question ? p.answers.last().sources : QVector<HelpSearch::Item>();
    QString sources;
    for (const auto &item: items) {
        sources += item.link + "\n";
    }
    if (sources.isEmpty() || sources != mShownSources) {
        mShownSources = sources;
        mRelated->clear();
        if (!items.isEmpty()) {
            addHeader(mRelated, tr("From the Help"));
        }
        for (int i = 0;i < items.size();i++) {
            const auto &item = items.at(i);
            addEntry(mRelated, QString("%1. %2").arg(i + 1).arg(item.title), item.link,
                     item.place.isEmpty() ? item.section : item.place);
        }
        if (!p.question && p.link.isEmpty()) {
            showRelated(p, mBrowser->toPlainText());
        }
        mRelated->setVisible(mRelated->count() > 0);
        fitRelated();
    }

    // In one step. Qt lays out long pages in parts, and a second change before it is done leaves the text after the last
    // heading without a size, so that it is not drawn.
    QTextCursor edit(mBrowser->document());
    edit.beginEditBlock();
    HelpDialog::setReadingSpacing(mBrowser);
    if (p.markdown || p.question) {
        setHeadings();
    }
    edit.endEditBlock();
    if (p.answers.size() > 1 && (mFollowAnswer || !keepScroll)) {
        scroll = lastQuestionTop(p);
    } else if (!keepScroll) {
        scroll = 0;
    }
    mBrowser->verticalScrollBar()->setValue(scroll);
    updateAsk();
}

void HelpPanel::openUrl(const QUrl &link)
{
    const Page *now = mPos >= 0 ? &mHistory.at(mPos) : nullptr;
    QUrl url = link;
    if (url.scheme() == "update") {
        emit updateRequested();
        return;
    } else if (url.scheme() == "incorrect") {
        report(url.path().toInt());
        return;
    } else if (url.scheme() == "feedback") {
        const int num = url.path().toInt();
        if (now && num < now->answers.size()) {
            Answer &answer = mHistory[mPos].answers[num];
            answer.notAnswered = !answer.notAnswered;
            LlmHelpLog::setAnswered(answer.logId, !answer.notAnswered);
            mFollowAnswer = false;
            render(true);
        }
        return;
    } else if (url.scheme() == "source" && now) {
        // The number of an answer in the conversation, and that of a source in it
        const auto answer = now->answers.value(url.path().section('/', 0, 0).toInt());
        url = QUrl(answer.sources.value(url.path().section('/', 1).toInt() - 1).link);
    } else if (url.isRelative() && url.path().isEmpty()) {
        if (now && now->markdown) {
            scrollToHeading(url.fragment());
        } else {
            mBrowser->scrollToAnchor(url.fragment());
        }
        return;
    } else if (url.isRelative() && now && now->markdown) {
        url = QUrl(now->link).resolved(url);
    }

    if (url.scheme() == "page" && now && !now->about.isEmpty()) {
        push(Page(now->about.first()));
    } else if (url.scheme() == "param") {
        const QString config = url.path().section('/', 0, 0);
        ConfigParams *params = !mVesc ? nullptr : config == "motor" ? mVesc->mcConfig() :
                                                  config == "app" ? mVesc->appConfig() : mVesc->infoConfig();
        if (params) {
            HelpDialog::showHelp(this, params, url.path().section('/', 1));
        }
    } else if (url.scheme() == "fault") {
        const auto fault = mc_fault_code(url.path().toInt());
        showText(Commands::faultToStr(fault), Utility::faultToDescription(fault));
    } else if (auto e = mKb->entryByLink(url); e && (!now || e->link != now->link || e->markdown)) {
        // The link to the entry on screen is the one to open it on the site
        Page p;
        p.title = e->title;
        p.text = e->markdown ? e->text : e->html;
        p.link = e->link;
        p.markdown = e->markdown;
        if (!e->note.isEmpty()) {
            p.text.prepend(QString("<p style=\"color:%1\"><i>%2</i></p>").
                           arg(Utility::getAppHexColor("mutedText"), e->note.toHtmlEscaped()));
        }
        push(p);
        if (e->markdown && url.hasFragment()) {
            scrollToHeading(url.fragment());
        }
    } else if (url.scheme() == "http" || url.scheme() == "https") {
        QDesktopServices::openUrl(url);
    }
}

// Smaller than the title of the panel, and with space above them
void HelpPanel::setHeadings()
{
    QTextCursor cursor(mBrowser->document());
    cursor.beginEditBlock();
    for (auto b = mBrowser->document()->begin();b.isValid();b = b.next()) {
        const int level = b.blockFormat().headingLevel();
        if (level == 0) {
            continue;
        }

        QTextBlockFormat f;
        f.setTopMargin(b.blockNumber() == 0 ? 0 : 14);
        f.setBottomMargin(4);
        QTextCharFormat c;
        c.setProperty(QTextFormat::FontSizeAdjustment, 0);
        c.setFontPointSize(font().pointSizeF() * (level <= 2 ? 1.1 : 1.0));
        c.setForeground(Utility::getAppQColor("titleText"));
        cursor.setPosition(b.position());
        cursor.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
        cursor.mergeBlockFormat(f);
        cursor.mergeCharFormat(c);
    }
    cursor.endEditBlock();
}

// The start of a line below the heading can follow it after a slash, as for the lines of the changelogs
void HelpPanel::scrollToHeading(const QString &anchor)
{
    auto letters = [](const QString &str) {
        static const QRegularExpression rx("[^\\p{L}\\p{N}]");
        return str.toLower().remove(rx);
    };
    const QString heading = anchor.section('/', 0, 0), line = letters(anchor.section('/', 1));
    int num = 0;

    // The text has its size only after a page of the panel that was hidden is laid out
    mStack->currentWidget()->layout()->activate();
    QTextBlock found;
    for (auto b = mBrowser->document()->begin();b.isValid();b = b.next()) {
        if (!found.isValid()) {
            num += b.blockFormat().headingLevel() > 0;
            if (b.blockFormat().headingLevel() > 0 && HelpSearch::anchor(b.text()) == heading) {
                found = b;
            }
        } else if (!line.isEmpty() && letters(b.text()).startsWith(line)) {
            found = b;
            break;
        }
        if (found.isValid() && line.isEmpty()) {
            break;
        }
    }
    if (found.isValid()) {
        mBrowser->verticalScrollBar()->setValue(int(mBrowser->document()->documentLayout()->blockBoundingRect(found).top()));
        selectInOutline(num);
    }
}

// The first heading is 1, and 0 is the start of the page. Not by name, as some operators of LispBM have no letters for an
// anchor, and some functions are described twice.
void HelpPanel::scrollToHeading(int num)
{
    mStack->currentWidget()->layout()->activate();
    int top = 0;
    for (auto b = mBrowser->document()->begin();b.isValid() && num > 0;b = b.next()) {
        if (b.blockFormat().headingLevel() > 0 && --num == 0) {
            top = int(mBrowser->document()->documentLayout()->blockBoundingRect(b).top());
        }
    }
    mBrowser->verticalScrollBar()->setValue(top);
}

// The chapters of the LispBM reference with their headings, the terms of the glossary, the questions of the FAQ, or the
// headings of any other page
void HelpPanel::updateOutline()
{
    const Page &p = mHistory.at(mPos);
    const auto e = p.generated || p.question ? nullptr : mKb->entryByLink(p.link);
    if (!e) {
        mOutlineButton->setEnabled(false);
        mOutlineButton->setChecked(false);
        mOutline->hide();
        return;
    }

    const bool isGlossary = e->link.startsWith(KnowledgeBase::glossary());
    const bool isList = isGlossary || !e->markdown;
    QVector<const KnowledgeBase::Entry*> pages;
    bool hasChapters = false;
    for (const auto &i: mKb->entries()) {
        if (i.section == e->section) {
            pages.append(&i);
            hasChapters |= i.isChapter;
        }
    }
    if (!isList && !hasChapters) {
        pages = {e};
    }

    const QString of = isList || hasChapters ? e->section : e->link;
    if (of != mOutlineOf) {
        mOutlineOf = of;
        mOutlineFilter->clear();
        mOutlineList->clear();
        auto add = [this](const QString &title, int depth, const QString &others, const QString &link, int heading) {
            auto item = new QListWidgetItem(QString(3 * depth, ' ') + title, mOutlineList);
            item->setData(Qt::UserRole, link);
            item->setData(kHeadingRole, heading);
            item->setData(kFilterRole, title + "\n" + others);
        };
        for (const auto page: pages) {
            if (isList || hasChapters) {
                add(page->title, 0, page->keywords, page->link, 0);
            }
            const auto headings = isList ? QVector<KnowledgeBase::Heading>() : KnowledgeBase::headings(page->text.split('\n'));
            QVector<int> above;
            for (int i = 0;i < headings.size();i++) {
                while (!above.isEmpty() && above.last() >= headings.at(i).level) {
                    above.removeLast();
                }
                add(headings.at(i).title, above.size() + hasChapters, QString(), page->link, i + 1);
                above.append(headings.at(i).level);
            }
        }
        const int num = mOutlineList->count();
        mOutlineFilter->setPlaceholderText(isGlossary ? tr("Filter %1 terms").arg(num) :
                                           isList ? tr("Filter %1 questions").arg(num) : tr("Filter %1 headings").arg(num));
    }

    // They are there to look things up in, while other pages are read from the start
    const bool isReference = isGlossary || e->link.startsWith(KnowledgeBase::lispReference());
    const QString setting = isReference ? "help/outlineOfReference" : "help/outline";
    const bool isUseful = mOutlineList->count() > 1;
    const bool wasVisible = mOutline->isVisibleTo(this);
    mOutlineButton->setProperty("setting", setting);
    mOutlineButton->setEnabled(isUseful);
    mOutlineButton->setChecked(isUseful && QSettings().value(setting, isReference).toBool());
    mOutline->setVisible(mOutlineButton->isChecked());
    placeOutline();

    const auto now = mOutlineList->currentItem();
    if (!now || now->data(Qt::UserRole).toString() != e->link) {
        selectInOutline(0);
    } else if (!wasVisible) {
        mOutlineList->scrollToItem(now, QAbstractItemView::PositionAtCenter);
    }
}

// In a narrow panel the lines would be too short next to it. Its share of the room is kept when the panel gets another size.
void HelpPanel::placeOutline()
{
    const bool isWide = mStack->width() >= 620;
    if (isWide != (mSplitter->orientation() == Qt::Horizontal)) {
        mSplitter->setOrientation(isWide ? Qt::Horizontal : Qt::Vertical);
        mSplitter->insertWidget(isWide ? 1 : 0, mOutline);
    }
    // At once, as the pictures get the width of the text that is there now
    if (mSplitter->isVisible()) {
        mSplitter->parentWidget()->layout()->activate();
    }
    mSplitter->refresh();
    const double share = isWide ? QSettings().value("help/outlineWidth", 0.33).toDouble() :
                                  QSettings().value("help/outlineHeight", 0.4).toDouble();
    const int total = (isWide ? mSplitter->width() : mSplitter->height()) - mSplitter->handleWidth();
    const int size = qRound(total * qBound(0.05, share, 0.95));
    mSplitter->setSizes(isWide ? QList<int>({total - size, size}) : QList<int>({size, total - size}));
}

// The one with this number on the page that is open
void HelpPanel::selectInOutline(int heading)
{
    const auto e = mKb->entryByLink(mHistory.at(mPos).link);
    for (int i = 0;e && i < mOutlineList->count();i++) {
        auto item = mOutlineList->item(i);
        // A page on its own starts with its first heading
        if (item->data(Qt::UserRole).toString() == e->link && item->data(kHeadingRole).toInt() >= heading) {
            // The ones around it are seen too, but the list stays where it is when one of its rows is clicked
            if (!mOutlineList->viewport()->rect().contains(mOutlineList->visualItemRect(item))) {
                mOutlineList->scrollToItem(item, QAbstractItemView::PositionAtCenter);
            }
            mOutlineList->setCurrentItem(item);
            break;
        }
    }
}

void HelpPanel::openFromOutline(const QListWidgetItem *item)
{
    const QString link = item->data(Qt::UserRole).toString();
    const int heading = item->data(kHeadingRole).toInt();
    if (mHistory.at(mPos).link != link) {
        openUrl(QUrl(link));
    }
    scrollToHeading(heading);
    selectInOutline(heading);
}

// All there is to read, or what the search finds
void HelpPanel::populateList()
{
    const QString query = mPos >= 0 && mHistory.at(mPos).generated ? mHistory.at(mPos).text : QString();
    mListed = query;
    mList->clear();

    auto note = [this](const QString &text) {
        auto item = new QListWidgetItem(text, mList);
        item->setFlags(Qt::NoItemFlags);
    };

    if (!DocArchive::version().isValid()) {
        note(tr("This build of VESC Tool comes without the documentation and examples."));
        addEntry(mList, tr("Update Documentation"), "update:", tr("Downloads them from github.com, and the FAQ of VESC "
                                                                  "Labs from vesclabs.com"));
    }

    if (!query.trimmed().isEmpty()) {
        const auto hits = index().search(query, 30, true);
        const auto changes = index().searchChanges(query, 10);
        bool isName = false;
        const auto lisp = index().searchLisp(query, 6, true, &isName);
        // The others would not be seen below all of them
        const int before = changes.isEmpty() && lisp.isEmpty() ? hits.size() : qMin(8, int(hits.size()));
        auto addHits = [&](int first, int last) {
            for (int i = first;i < last;i++) {
                const auto item = hits.at(i).item;
                addEntry(mList, item->title, item->link, item->place.isEmpty() ? item->section : item->place);
            }
        };
        auto addLisp = [&]() {
            if (!lisp.isEmpty()) {
                addHeader(mList, tr("LispBM Reference"));
            }
            for (const auto &i: lisp) {
                addEntry(mList, i.title, i.link, i.place);
            }
        };
        if (isName) {
            addLisp();
            if (before > 0) {
                addHeader(mList, tr("Others"));
            }
        }
        addHits(0, before);
        if (!isName) {
            addLisp();
        }
        if (!changes.isEmpty()) {
            addHeader(mList, tr("Changelogs"));
        }
        for (const auto &i: changes) {
            addEntry(mList, i.title, i.link, i.place);
        }
        if (before < hits.size()) {
            addHeader(mList, tr("More"));
        }
        addHits(before, hits.size());
        if (hits.isEmpty() && changes.isEmpty() && lisp.isEmpty()) {
            note(tr("Nothing found"));
        }
        mList->scrollToTop();
        return;
    }

    QString section;
    for (const auto &e: mKb->entries()) {
        if (e.isChapter) {
            continue;
        }
        const QString now = e.link.startsWith(KnowledgeBase::lispReference()) ? tr("LispBM Reference") : e.section;
        if (now != section) {
            section = now;
            addHeader(mList, section);
        }
        addEntry(mList, e.title, e.link);
    }
}

const HelpSearch &HelpPanel::index()
{
    if (!mIndexValid) {
        mIndex.build(*mKb, mVesc);
        mIndexValid = true;
    }
    return mIndex;
}

void HelpPanel::setVesc(VescInterface *vesc)
{
    mVesc = vesc;
    mIndexValid = false;
    // Other firmware can have other settings, and a download can have a new changelog
    connect(vesc, &VescInterface::configurationChanged, this, [this]() {
        mIndexValid = false;
        mKb->updateFwChangelog();
    });
}

// Asks when there is a model to ask, and opens the best result otherwise
void HelpPanel::searchEntered()
{
    if (mSearch->toPlainText().trimmed().isEmpty()) {
        return;
    }
    if (!mModelLabel->text().isEmpty()) {
        ask(mSearch->toPlainText());
    } else if (mStack->currentWidget() == mList) {
        // The first one can be a header
        for (int i = 0;i < mList->count();i++) {
            if (mList->item(i)->flags() != Qt::NoItemFlags) {
                openUrl(QUrl(mList->item(i)->data(Qt::UserRole).toString()));
                break;
            }
        }
    }
}

void HelpPanel::ask(const QString &question)
{
    // One question at a time, as a computer without a large graphics card is busy with one
    if (auto a = lastAnswer(); a && !a->isDone) {
        a->isDone = true;
        a->error = tr("Stopped");
    }

    Answer answer;
    answer.question = question.simplified();
    QVector<HelpSearch::Turn> earlier;
    HelpSearch::Item about;
    if (canFollowUp()) {
        // It goes on below the answers that are on screen
        Page &p = mHistory[mPos];
        for (const auto &a: p.answers) {
            if (!a.text.isEmpty()) {
                earlier.append({a.question, a.text});
            }
        }
        if (!p.about.isEmpty()) {
            about = pageItem(p.about.first());
        }
        p.answers.append(answer);
        p.question = ++mQuestion;
        mFollowAnswer = true;
        render();
    } else {
        Page p;
        // A long question would take the place of the answer, so the rest of it is in the tool tip
        p.name = answer.question;
        p.title = (p.name.size() > 140 ? p.name.left(140).trimmed() + "..." : p.name).toHtmlEscaped();
        if (canAskPage()) {
            p.about.append(mHistory.at(mPos));
            about = pageItem(p.about.first());
            p.title.prepend(QString("<span style=\"font-size:9pt; font-weight:400; color:%1\">%2</span><br>").
                            arg(Utility::getAppHexColor("mutedText"), tr("About %1").arg(about.title).toHtmlEscaped()));
        }
        p.answers.append(answer);
        p.question = ++mQuestion;
        push(p);
    }
    mAsk->ask(question, &index(), earlier, about);

    setSearch(QString());
    updateAsk();
}

// Not searched for, as when it is typed
void HelpPanel::setSearch(const QString &text)
{
    // Setting the text that is there already would move the cursor while typing
    if (mSearch->toPlainText() != text) {
        mSettingSearch = true;
        mSearch->setPlainText(text);
        mSearch->moveCursor(QTextCursor::End);
        mSettingSearch = false;
    }
}

// The page of the last question, or none when it is not in the history any more
HelpPanel::Page *HelpPanel::questionPage()
{
    for (auto &p: mHistory) {
        if (mQuestion > 0 && p.question == mQuestion) {
            return &p;
        }
    }
    return nullptr;
}

HelpPanel::Answer *HelpPanel::lastAnswer()
{
    auto p = questionPage();
    return p ? &p->answers.last() : nullptr;
}

// If there is an answer on screen, and a model to ask more about it
bool HelpPanel::canFollowUp() const
{
    return mPos >= 0 && mHistory.at(mPos).question && !mModelLabel->text().isEmpty();
}

// If there is a page on screen, and a model to ask about it
bool HelpPanel::canAskPage() const
{
    return mPos >= 0 && !mHistory.at(mPos).generated && !mHistory.at(mPos).question && !mModelLabel->text().isEmpty();
}

HelpSearch::Item HelpPanel::pageItem(const Page &page) const
{
    auto plain = [](const QString &text) {
        return Qt::mightBeRichText(text) ? QTextDocumentFragment::fromHtml(text).toPlainText() : text;
    };
    HelpSearch::Item res;
    res.section = tr("Page");
    res.title = page.name.isEmpty() ? plain(page.title) : page.name;
    res.place = page.place;
    res.link = page.link;
    res.text = page.markdown ? page.text : plain(page.text);
    return res;
}

// Asks for feedback on the page on screen or on an answer of the conversation on it, or for what the user did not find
void HelpPanel::report(int answer)
{
    if (mPos < 0 || answer >= mHistory.at(mPos).answers.size()) {
        return;
    }

    const Page &p = mHistory.at(mPos);
    QJsonObject res;
    auto addPage = [this, &res](const HelpSearch::Item &item) {
        res.insert("page", QJsonObject({{"title", item.title}, {"place", item.place}, {"link", index().linkOf(item)}}));
    };
    QJsonArray found;
    auto addFound = [&found](const HelpSearch::Item &item) {
        found.append(QJsonObject({{"title", item.title}, {"link", item.link}}));
    };
    if (p.generated) {
        const QString words = p.text.trimmed();
        res.insert("missing", words);
        if (!words.isEmpty()) {
            // Tells if it is missing or only hard to find
            for (const auto &hit: index().search(words, 10, true)) {
                addFound(*hit.item);
            }
            res.insert("words", words);
            res.insert("found", found);
        }
    } else if (answer < 0) {
        const auto item = pageItem(p);
        addPage(item);
        res.insert("selected", mBrowser->textCursor().selectedText().replace(QChar::ParagraphSeparator, '\n'));
        // The pages of the documentation are those of the version, and other texts are of the firmware or downloaded
        if (!p.markdown) {
            res.insert("text", item.text.trimmed().left(3000));
        }
    } else {
        const Answer &a = p.answers.at(answer);
        res.insert("question", a.question);
        res.insert("answer", a.text);
        res.insert("id", a.logId);
        if (!p.about.isEmpty()) {
            addPage(pageItem(p.about.first()));
        }
        for (const auto &item: a.sources) {
            addFound(item);
        }
        res.insert("found", found);
    }
    if (mVesc && mVesc->isPortConnected()) {
        const auto fw = mVesc->getLastFwRxParams();
        if (fw.major > 0) {
            res.insert("firmware", QString("%1.%2 on %3").arg(fw.major).arg(fw.minor, 2, 10, QChar('0')).arg(fw.hw));
        }
    }
    // The help can be read while it is open
    (new HelpReport(res, window()))->show();
}

void HelpPanel::updateAsk()
{
    const bool available = !mModelLabel->text().isEmpty();
    const bool busy = mAsk->isBusy();
    mModelLabel->setVisible(available);
    mAskButton->setVisible(available || busy);
    mNewButton->setVisible(canFollowUp() || canAskPage());
    mNewButton->setText(canAskPage() ? tr("Search") : tr("New"));
    mNewButton->setToolTip(canAskPage() ? tr("Search all of the help instead of asking about this page") :
                                          tr("Search or ask about something else, without this conversation"));
    mAskButton->setText(busy ? tr("Stop") : tr("Ask"));
    mAskButton->setToolTip(busy ? tr("Stop the answer") :
                                      tr("Answer the question from the help with the language model"));
    mAskButton->setEnabled(busy || !mSearch->toPlainText().trimmed().isEmpty());
    // A question can be long, and a search is only some words
    mSearch->setFixedHeight(available ? mSearch->fontMetrics().lineSpacing() * 5 :
                                        mSearch->fontMetrics().lineSpacing() * 2);
    mSearch->setPlaceholderText(canFollowUp() ? tr("Ask more about this") :
                                canAskPage() ? tr("Ask about this page, or click Search to look in all of the help") :
                                available ? tr("Search or ask a question") : tr("Search the help"));
}

// Where the last question of a conversation is in the text
int HelpPanel::lastQuestionTop(const Page &page) const
{
    mStack->currentWidget()->layout()->activate();
    for (auto b = mBrowser->document()->lastBlock();b.isValid();b = b.previous()) {
        if (b.blockFormat().headingLevel() > 0 && b.text() == page.answers.last().question) {
            return int(mBrowser->document()->documentLayout()->blockBoundingRect(b).top());
        }
    }
    return 0;
}

// The whole conversation. The numbers in brackets become links to the sources of their answer.
QString HelpPanel::answerText(const Page &page) const
{
    static const QRegularExpression rxMarkdown("([\\\\`*_{}\\[\\]<>()#+.!|~&-])");
    static const QRegularExpression rxLink("!?\\[([^\\]]*)\\]\\([^)]*\\)");
    static const QRegularExpression rxNumbers("\\[(\\d+(?:\\s*,\\s*\\d+)*)\\]");
    // A block, which can miss its end while it is written, or code in a line
    static const QRegularExpression rxCode("^([ \\t]*)```.*?(^[ \\t]*```|\\z)|`[^`\\n]+`",
                                           QRegularExpression::MultilineOption |
                                           QRegularExpression::DotMatchesEverythingOption);

    QString res;
    for (int num = 0;num < page.answers.size();num++) {
        const Answer &answer = page.answers.at(num);
        // The first question is the title of the page
        if (num > 0) {
            res += "\n\n## " + QString(answer.question).replace(rxMarkdown, "\\\\1") + "\n\n";
        }

        auto addText = [&](QString text) {
            // Links of the model itself are made up, and a < of it is not HTML
            text.replace(rxLink, "\\1").replace('<', "&lt;");
            qsizetype last = 0;
            for (const auto &m: rxNumbers.globalMatch(text)) {
                res += text.mid(last, m.capturedStart() - last);
                for (const auto &n: m.captured(1).split(',')) {
                    const int i = n.trimmed().toInt();
                    if (i > 0 && i <= answer.sources.size()) {
                        res += QString("[\\[%1\\]](source:%2/%1)").arg(i).arg(num);
                    }
                }
                last = m.capturedEnd();
            }
            res += text.mid(last);
        };

        // Code stays as it is, where [1] is not a source
        qsizetype last = 0;
        for (const auto &m: rxCode.globalMatch(answer.text)) {
            addText(answer.text.mid(last, m.capturedStart() - last));
            res += m.captured();
            if (m.captured().contains("```") && m.captured(2).isEmpty()) {
                // What comes after an answer that was cut off is not code
                res += "\n```";
            }
            last = m.capturedEnd();
        }
        addText(answer.text.mid(last));

        if (!answer.error.isEmpty()) {
            res += "\n\n*" + QString(answer.error).replace('*', ' ').replace('<', "&lt;").trimmed() + "*";
        } else if (answer.isDone && num == page.answers.size() - 1) {
            res += "\n\n*" + tr("Written by a language model, which can be wrong. The numbers are the parts of the help "
                                "that it is from.") + "*";
        } else if (!answer.isDone && answer.text.isEmpty()) {
            res += "*" + (answer.status.isEmpty() ? tr("Waiting for the model...") : answer.status) + "*";
        }

        if (answer.isDone && answer.error.isEmpty()) {
            res += QString("\n\n[%1](incorrect:%2)").arg(tr("Feedback")).arg(num);
            if (!answer.logId.isEmpty() && LlmLog::enabled()) {
                res += answer.notAnswered ?
                            QString("\n\n*%1* [%2](feedback:%3)").arg(tr("Marked as not answered.")).
                            arg(tr("Undo")).arg(num) :
                            QString("\n\n[%1](feedback:%2)").arg(tr("This did not answer my question")).arg(num);
            }
        }
    }
    return res;
}

// Proposes what is about the same as the help text, below it
void HelpPanel::showRelated(const Page &page, const QString &text)
{
    // In the order of the best of each section, so that each gets one header
    const auto related = index().related(page.name, page.place, text, 4);
    QStringList sections;
    for (const auto &h: related) {
        if (!sections.contains(h.item->section)) {
            sections.append(h.item->section);
        }
    }
    for (const auto &section: sections) {
        addHeader(mRelated, section);
        for (const auto &h: related) {
            if (h.item->section == section) {
                addEntry(mRelated, h.item->title, h.item->link);
            }
        }
    }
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
    // The text gets at least half of the panel, and the entries scroll when there are more
    const int max = qMax(120, mStack->height() / 2);
    mRelated->setVerticalScrollBarPolicy(height > max ? Qt::ScrollBarAsNeeded : Qt::ScrollBarAlwaysOff);
    mRelated->setFixedHeight(qMin(height, max) + 2 * mRelated->frameWidth());
}

void HelpPanel::addHeader(QListWidget *list, const QString &section)
{
    auto header = new QListWidgetItem(section, list);
    header->setFlags(Qt::NoItemFlags);
    QFont f = header->font();
    f.setBold(true);
    header->setFont(f);
}

void HelpPanel::addEntry(QListWidget *list, const QString &title, const QString &link, const QString &place)
{
    auto item = new QListWidgetItem(title, list);
    item->setData(Qt::UserRole, link);
    item->setData(kPlaceRole, place);
}
