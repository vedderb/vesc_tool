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

#ifndef LISPAICONVERSATION_H
#define LISPAICONVERSATION_H

#include "lispaifix.h"
#include "lispaiedit.h"
#include "lispaiprompt.h"
#include "lisptrial.h"
#include "llm/llmclient.h"
#include <QJsonArray>
#include <QList>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>
#include <functional>

// A conversation with the model about a task: the prompt, the answers, the check of their code and the requests
// to fix it, the same for the panel of the Lisp page and for the command line
class DashCheck;

class LispAiConversation : public QObject
{
    Q_OBJECT

public:
    explicit LispAiConversation(QObject *parent = nullptr);

    bool isEmpty() const { return mMessages.isEmpty(); }
    bool isBusy() const { return mClient->isBusy() || mTrialOf == AnswerTrial || mTrialWaits || mSend; }
    // As it was started, without the more specific one that was chosen from the request
    QString taskId() const { return mTaskId; }

    // code is what the task is about, such as the file to explain. edit is the file that the code of the model goes
    // in, or empty when it stands alone. context is other code that it can use, such as the imports. platform and
    // firmware are those of the target, for the check.
    void start(const LispAiTask &task, const QString &request, const QString &code, const LispAiEdit &edit,
               const QString &context, const QString &target, const QString &platform, const QString &firmware);
    void followUp(const QString &request, const LispAiEdit &edit, const QString &context);
    // Asks the last request again, for a button that the user presses when the answer is not what was asked for.
    // The model does not get the answer that was wrong, which a small model would repeat. A request for a new
    // program is asked the other way each time: in LispBM when the answer came from a program in C and in C when
    // it did not, unless C gave no program that could be used. Everything else is asked the same way, and a way
    // that was asked before gets more variation. hint is what the user says is wrong with the answer, or empty.
    // Code of the answer that went in a file has to be taken out before, as the request is about the file as it
    // was then.
    bool canRetry() const { return mAgain && !isBusy(); }
    void retry(const QString &hint = QString());
    void stop();
    void clear();

    static int budget();
    static int maxFixAttempts();
    // If functions that only calculate are asked for in C too, which they are unless the setting lispAi/cFunctions
    // or LISPAI_C=0 turns it off
    static bool cFunctions();
    // If new programs are asked for in C first, which they are unless the setting lispAi/cPrograms or
    // LISPAI_CPROG=0 turns it off
    static bool cPrograms();

    struct Answer {
        QString text;
        QString code;
        // The problems of the code. When fixing is set the model is asked to fix them, and another answer follows.
        QList<LispCheck::Issue> issues;
        bool fixing = false;
        int attempt = 0;
        // The code ran in the simulation without errors
        bool tried = false;
        // The issues are those of the code that the answer explains
        bool reviewed = false;
        // The file with the code in it, and where that is, when the request was about a file
        QString file;
        QString where;
        // From the place that the code was checked in, for the one that it is inserted in, see LispAiEdit
        QStringList without;
        // The model wrote the code in C and VESC Tool translated it, in place of this answer in LispBM
        bool fromC = false;
        QString replaced;
        // What the model wrote, when it wrote the whole program in C
        QString c;
    };

signals:
    void status(QString text);
    void token(QString text);
    // What the tokens gave so far is not the answer, which starts again
    void discarded();
    void answered(LispAiConversation::Answer answer);
    void failed(QString partialText, QString error);

private:
    LlmClient *mClient;
    LispTrial *mTrial;
    // The code for a dash runs on the simulated one, see LispAiPrompt::dash
    QString mDash;
    QTemporaryDir mDashDir;
    DashCheck *mDashTrial = nullptr;
    Answer mAnswer;
    QJsonArray mMessages;
    LispAiTask mTask;
    QString mTaskId;
    QString mContext;
    QString mPlatform; // Of the connected device, or without one what the requests name
    QString mTarget; // The description of the connected device
    bool mConnected = false;
    bool mNamed = false; // The last request names it
    QString mFirmware;
    QStringList mUsedDocs;
    int mFixAttempt = 0;
    QString mFailedCode; // From the previous attempt

    // The file that the code goes in. It runs too, as its own errors are not from the code of the model.
    LispAiEdit mEdit;
    QString mRequest;
    bool mInFile = false;
    // The model got the file in one of the messages
    bool mFileShown = false;
    // What the check and the trial run say about the file as it is, and the versions of the file that they are of
    QSet<QString> mOldProblems;
    QSet<QString> mOldTrialProblems;
    QStringList mFileFacts;
    QString mCheckedFile;
    QString mTriedFile;
    // The request is about something that does not work. The model then gets what is known about the file, and the
    // problems of the file count for its code too.
    bool mFixesFile = false;
    // Sends the request, which waits for the trial run of the file when it is about something that does not work
    std::function<void()> mSend;
    // The attempt in which the model was asked about commands of the file that its code leaves out, or -1
    int mLostAttempt = -1;
    // The conversation is about a program in C, of which the answers get the translation. mCReply is what the model
    // wrote and mLispUser the first message as it is without this, for the requests that follow.
    bool mCProgram = false;
    QString mCReply;
    QString mLispUser;
    // How the last request is asked again, which start and followUp set. For a new program: if the answer that the
    // user has came from C, which ways were asked for the request, and if C gave no program that could be used.
    enum Way { AsSet, InLisp, InC };
    std::function<void(Way way, const QString &hint)> mAgain;
    bool mLastInC = false;
    bool mTriedC = false;
    bool mTriedLisp = false;
    bool mCFailed = false;
    // The request is for a function that the model also writes in C when its answer in LispBM only calculates.
    // That is asked with messages of their own, and the translation becomes the answer to the request in mMessages.
    bool mAsksC = false;
    bool mInC = false;
    bool mFromC = false;
    int mCAttempt = 0;
    QJsonArray mCMessages;
    QString mLispReply;
    QString mCName;
    QStringList mCParams;
    // For explanations, what the check says about the code that the answer is about
    void review(const LispAiEdit &edit, const QString &context);
    bool mReviewed = false;
    bool mTried = false;
    QList<LispCheck::Issue> mReview;
    enum TrialOf { NoTrial, FileTrial, AnswerTrial };
    TrialOf mTrialOf = NoTrial;
    bool mTrialWaits = false;

    void setEdit(const LispAiEdit &edit, const QString &context);
    void tryFile(const QString &file);
    void send(const QString &file);
    QString fileFacts(const QString &file) const;
    QString contextOf(const QString &code) const;
    QList<LispCheck::Issue> checkCode(const QString &code);
    bool canTry(const QString &code) const;
    QString runCode() const;
    bool runTrial(const QString &code, bool limits = false);
    void stopTrial();
    void startTrial();
    void trialFinished(const LispTrial::Result &r);
    static QString problemKey(const QString &text);
    void begin(const LispAiTask &task, const QString &request, const QString &code, LispAiEdit edit,
               const QString &context, const QString &target, const QString &platform, const QString &firmware,
               Way way, const QString &hint);
    void follow(const QString &request, LispAiEdit edit, const QString &context, bool again,
                const QString &hint);
    void clientFinished(const QString &reply, const QString &error);
    void askInLisp(const QString &why);
    void finishAnswer();
};

#endif // LISPAICONVERSATION_H
