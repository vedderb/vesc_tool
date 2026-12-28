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

#ifndef HELPASKPANEL_H
#define HELPASKPANEL_H

#include "widgets/helppanel.h"

class HelpAsk;
class LlmClient;

// The help panel with questions to the language model. What is typed is searched as in the panel without it, and Enter asks
// the model. On a page the question is about that page, and on an answer it goes on with the conversation.
class HelpAskPanel : public HelpPanel
{
    Q_OBJECT

public:
    explicit HelpAskPanel(QWidget *parent = nullptr);

protected:
    void showEvent(QShowEvent *event) override;
    void render(bool keepScroll = false) override;
    void openUrl(const QUrl &url) override;
    void updateRelated(const Page &page) override;
    void searchTyped() override;
    void searchEntered() override;

private:
    HelpAsk *mAsk;
    LlmClient *mModel;
    // The one with the last question. It can be on a page that is not open.
    std::shared_ptr<Conversation> mAsked;
    // The last question stays in view while its answer gets longer, until the user scrolls
    bool mFollowAnswer = false;
    // An answer that is written is drawn a few times per second
    QTimer *mAnswerTimer;
    QPushButton *mAskButton;
    QPushButton *mNewButton;
    // The name of the model, and empty when there is none
    QLabel *mModelLabel;
    QElapsedTimer mModelChecked;
    // The sources below an answer, which stay as they are while it is written, so that they can be clicked
    QString mShownSources;

    void checkModel();
    bool hasModel() const;
    std::shared_ptr<Conversation> conversation() const;
    bool canFollowUp() const;
    bool canAskPage() const;
    void ask(const QString &question);
    void stop();
    void updateBar();
    void updateAnswer();
    void reportAnswer(int num);
    int lastQuestionTop() const;
    static QString answerText(const Conversation &conversation);
};

#endif // HELPASKPANEL_H
