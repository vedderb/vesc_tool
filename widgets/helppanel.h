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

#ifndef HELPPANEL_H
#define HELPPANEL_H

#include <QBoxLayout>
#include <QDockWidget>
#include <QTextBrowser>
#include <QToolButton>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QLabel>
#include <QStackedWidget>
#include <QLineEdit>
#include <QSplitter>
#include <QListWidget>
#include <QVariantAnimation>
#include <QTimer>
#include <QElapsedTimer>
#include <QJsonObject>
#include <memory>
#include "knowledgebase.h"
#include "helpsearch.h"

class VescInterface;

// The panel with the documentation, glossary, FAQ and help texts, and a search of all of it. HelpAskPanel adds questions to
// a language model.
class HelpPanel : public QDockWidget
{
    Q_OBJECT

public:
    explicit HelpPanel(QWidget *parent = nullptr);
    // For the help texts of the settings in the search
    void setVesc(VescInterface *vesc);
    // name and place are those of a setting, when the title has more than its name
    void showText(const QString &title, const QString &text, bool monospace = false, const QString &name = QString(),
                  const QString &place = QString());
    void showKnowledgeBase(const QString &query = QString());
    // A page by its link, such as doc:/can/setup.md
    void showPage(const QString &link);
    static HelpPanel *find();
    KnowledgeBase *knowledgeBase() const { return mKb; }

signals:
    void updateRequested();

protected:
    void resizeEvent(QResizeEvent *event) override;
    void closeEvent(QCloseEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;
    void showEvent(QShowEvent *event) override;

protected:
    // Questions and answers of HelpAskPanel
    struct Conversation;

    struct Page {
        QString title;
        QString name;
        QString place;
        QString text;
        QString link;
        bool monospace = false;
        bool markdown = false;
        // The list of what there is to read, in text the query that searches it
        bool generated = false;
        // The page has them, and HelpAskPanel writes its text
        std::shared_ptr<Conversation> conversation;
    };

    QBoxLayout *mLayout;
    QTextBrowser *mBrowser;
    QListWidget *mRelated;
    QStackedWidget *mStack;
    QPlainTextEdit *mSearch;
    // The field is set by the panel and not typed in
    bool mSettingSearch = false;
    QVector<Page> mHistory;
    int mPos = -1;

    void push(const Page &page);
    virtual void render(bool keepScroll = false);
    virtual void openUrl(const QUrl &url);
    // What is below the text: what is about the same
    virtual void updateRelated(const Page &page);
    // With what was typed in the field, and when Enter is pressed in it
    virtual void searchTyped();
    virtual void searchEntered();
    void setSearch(const QString &text);
    const HelpSearch &index();
    HelpSearch::Item pageItem(const Page &page) const;
    // Asks for feedback, where about has what is known already
    void report(QJsonObject about);
    QJsonObject pageInfo(const Page &page);
    static QJsonObject itemInfo(const HelpSearch::Item &item);
    void fitRelated();
    void addHeader(QListWidget *list, const QString &section);
    void addEntry(QListWidget *list, const QString &title, const QString &link, const QString &place = QString());

private:
    void scrollToHeading(const QString &anchor);
    void scrollToHeading(int num);
    void updateOutline();
    void placeOutline();
    bool hasPictures() const;
    void selectInOutline(int heading);
    void openFromOutline(const QListWidgetItem *item);
    void setHeadings();
    void populateList();
    void reportPage();
    void slide(bool open);

    KnowledgeBase *mKb;
    VescInterface *mVesc = nullptr;
    HelpSearch mIndex;
    bool mIndexValid = false;
    QWidget *mContent;
    QVariantAnimation *mSlide;
    QTimer *mSlideTimer;
    QElapsedTimer mSlideTime;
    // The width to slide in to: the one it had when it was last closed
    int mWidth = 0;
    // A list with a filter for finding the way in long texts and the glossary, next to the text or above it
    QToolButton *mOutlineButton;
    QWidget *mOutline;
    QLineEdit *mOutlineFilter;
    QListWidget *mOutlineList;
    QSplitter *mSplitter;
    // The pictures get their new width once it is not dragged any more
    QTimer *mSplitterTimer;
    // The section or the page that it is for
    QString mOutlineOf;
    QListWidget *mList;
    QLabel *mTitle;
    QToolButton *mBack;
    QToolButton *mForward;
    QPushButton *mFeedback;
    // What is in the list, so that it is as it was when going back to it
    QString mListed;
};

#endif // HELPPANEL_H
