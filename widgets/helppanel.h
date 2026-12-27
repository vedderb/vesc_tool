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
#include "knowledgebase.h"
#include "helpsearch.h"

class VescInterface;
class HelpAsk;
class LlmClient;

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

private:
    // A question to the language model, and its answer from the sources
    struct Answer {
        QString question;
        QString text;
        QString status;
        QString error;
        bool isDone = false;
        QVector<HelpSearch::Item> sources;
        // In the log, where the user can say that it did not help
        QString logId;
        bool notAnswered = false;
    };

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
        // A conversation with the language model has the number of its last question
        int question = 0;
        QVector<Answer> answers;
        // The page that was open when it was asked, or none
        QVector<Page> about;
    };

    void push(const Page &page);
    void render(bool keepScroll = false);
    void openUrl(const QUrl &url);
    void scrollToHeading(const QString &anchor);
    void scrollToHeading(int num);
    void updateOutline();
    void placeOutline();
    bool hasPictures() const;
    void selectInOutline(int heading);
    void openFromOutline(const QListWidgetItem *item);
    void setHeadings();
    void populateList();
    void searchEntered();
    void setSearch(const QString &text);
    void ask(const QString &question);
    void updateAsk();
    Page *questionPage();
    Answer *lastAnswer();
    bool canFollowUp() const;
    bool canAskPage() const;
    HelpSearch::Item pageItem(const Page &page) const;
    void report(int answer = -1);
    QString answerText(const Page &page) const;
    int lastQuestionTop(const Page &page) const;
    const HelpSearch &index();
    void showRelated(const Page &page, const QString &text);
    void fitRelated();
    void addHeader(QListWidget *list, const QString &section);
    void addEntry(QListWidget *list, const QString &title, const QString &link, const QString &place = QString());
    void slide(bool open);

    KnowledgeBase *mKb;
    VescInterface *mVesc = nullptr;
    HelpSearch mIndex;
    bool mIndexValid = false;
    HelpAsk *mAsk;
    LlmClient *mModel;
    int mQuestion = 0;
    // The last question stays in view while its answer gets longer, until the user scrolls
    bool mFollowAnswer = false;
    // An answer that is written is drawn a few times per second
    QTimer *mAnswerTimer;
    QWidget *mContent;
    QVariantAnimation *mSlide;
    QTimer *mSlideTimer;
    QElapsedTimer mSlideTime;
    // The width to slide in to: the one it had when it was last closed
    int mWidth = 0;
    QTextBrowser *mBrowser;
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
    QListWidget *mRelated;
    QStackedWidget *mStack;
    QLabel *mTitle;
    QToolButton *mBack;
    QToolButton *mForward;
    QPushButton *mIncorrect;
    QPlainTextEdit *mSearch;
    // The field is set by the panel and not typed in
    bool mSettingSearch = false;
    QPushButton *mAskButton;
    QPushButton *mNewButton;
    QLabel *mModelLabel;
    // What is in the list, so that it is as it was when going back to it
    QString mListed;
    // The sources below an answer, which stay as they are while it is written, so that they can be clicked
    QString mShownSources;
    QElapsedTimer mModelChecked;
    QVector<Page> mHistory;
    int mPos = -1;
};

#endif // HELPPANEL_H
