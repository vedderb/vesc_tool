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
#include <QLineEdit>
#include <QLabel>
#include <QStackedWidget>
#include <QListWidget>
#include <QVariantAnimation>
#include <QTimer>
#include <QElapsedTimer>
#include "knowledgebase.h"

class HelpPanel : public QDockWidget
{
    Q_OBJECT

public:
    explicit HelpPanel(QWidget *parent = nullptr);
    void showText(const QString &title, const QString &text, bool monospace = false);
    void showKnowledgeBase(const QString &query = QString());
    static HelpPanel *find();
    KnowledgeBase *knowledgeBase() const { return mKb; }

protected:
    void resizeEvent(QResizeEvent *event) override;
    void closeEvent(QCloseEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;
    void showEvent(QShowEvent *event) override;

private:
    struct Page {
        QString title;
        QString text;
        QString link;
        bool monospace = false;
        // The list of the FAQ and glossary, in text the query that filters it
        bool generated = false;
    };

    void push(const Page &page);
    void render(bool keepScroll = false);
    void openUrl(const QUrl &url);
    void populateList();
    void filterList(const QString &query);
    void showRelated(const QString &title, const QString &text);
    void fitRelated();
    void addHeader(QListWidget *list, const QString &section);
    QListWidgetItem *addEntry(QListWidget *list, const KnowledgeBase::Entry &e);
    void slide(bool open);

    KnowledgeBase *mKb;
    QWidget *mContent;
    QVariantAnimation *mSlide;
    QTimer *mSlideTimer;
    QElapsedTimer mSlideTime;
    // The width to slide in to: the one it had when it was last closed
    int mWidth = 0;
    QTextBrowser *mBrowser;
    QListWidget *mList;
    QListWidget *mRelated;
    QStackedWidget *mStack;
    QLabel *mTitle;
    QToolButton *mBack;
    QToolButton *mForward;
    QLineEdit *mSearch;
    QVector<Page> mHistory;
    int mPos = -1;
};

#endif // HELPPANEL_H
