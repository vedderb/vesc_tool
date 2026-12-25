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

#ifndef LISPASSISTANT_H
#define LISPASSISTANT_H

#include <QWidget>
#include <QTimer>
#include <functional>
#include "lispaiconversation.h"

class QComboBox;
class QTextBrowser;
class QPlainTextEdit;
class QPushButton;
class QToolButton;
class QLabel;
class QCheckBox;
class VescInterface;
class ScriptEditor;

// A panel of the Lisp page that writes and explains code with a language model, using the documentation of
// VESC Tool as reference and checking the code that the model writes
class LispAssistant : public QWidget
{
    Q_OBJECT

public:
    explicit LispAssistant(QWidget *parent = nullptr);
    void setVesc(VescInterface *vesc) { mVesc = vesc; }
    void setEditorGetter(std::function<ScriptEditor*()> getter) { mEditor = getter; }

signals:
    void openInNewTab(QString code);
    void closeClicked();

protected:
    bool eventFilter(QObject *obj, QEvent *event) override;

private:
    VescInterface *mVesc = nullptr;
    std::function<ScriptEditor*()> mEditor;
    LispAiConversation *mConv;

    QComboBox *mTaskBox;
    QTextBrowser *mView;
    QPlainTextEdit *mInput;
    QPushButton *mSendButton;
    QToolButton *mSettingsButton;
    QToolButton *mClearButton;
    QLabel *mStatus;
    QCheckBox *mFileBox;
    QPushButton *mInsertButton;
    QPushButton *mNewTabButton;
    QPushButton *mCopyButton;
    QPushButton *mRetryButton;

    // Markdown of the finished turns and the answer that is being written
    QString mTranscript;
    QString mAnswer;
    QString mLastCode;
    // The file and the place in it when the request was sent
    LispAiEdit mEdit;
    // The same for the request that mLastCode answers
    LispAiEdit mCodeEdit;
    // The code that was made from a DBC file, which the code of the model calls
    QString mDbcCode;
    // If mLastCode answers the last request, which is the one that Try Again asks again
    bool mCodeIsLast = false;
    // The file after code for the last request was inserted, or empty when it was not, and the file and place before
    QString mInserted;
    LispAiEdit mInsertedAt;
    // If mLastCode came after that, so that it replaces the inserted code
    bool mReplaces = false;
    QTimer mRenderTimer;

    QString target(QString *platform, QString *firmware) const;
    void send();
    void retry();
    void insert();
    LispAiEdit editNow(ScriptEditor *editor) const;
    void answered(const LispAiConversation::Answer &answer);
    void failed(const QString &text, const QString &error);
    void setCode(const QString &code);
    static QString issueList(const QList<LispAiCheck::Issue> &issues);
    void render();
    void clear();
    void setBusy(bool busy);
    bool codeFromDbc(QString *code);
};

#endif // LISPASSISTANT_H
