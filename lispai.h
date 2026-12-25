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

#ifndef LISPAI_H
#define LISPAI_H

#include <QObject>
#include <functional>
#include <QString>
#include <QStringList>
#include <QVector>
#include <QHash>
#include <QSet>
#include <QJsonArray>
#include <QPointer>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QElapsedTimer>
#include <QTimer>
#include "lispaitrial.h"

// The documentation and example code that VESC Tool has, in pieces that are found by the words of a request,
// for the prompts of a language model that runs on the computer or on a server that the user chooses.
class LispAiIndex
{
public:
    enum Kind { Function, Section, Example, Glossary };

    struct Chunk {
        Kind kind = Function;
        QString name;
        QString source;
        QString text;
        // Of functions that have them in their documentation, and of examples from the functions they use
        QString platforms;
        QString firmware;
        // The controllers that a page is about, with commas between their names, when no other has what is in it
        QString hardware;
        QString signature;
        // What the assistant adds to the documentation of a function. It is shown after the signature and is not
        // searched, so that it changes nothing for requests that are not about the function.
        QString note;
        QHash<QString, int> terms;
        // The words of the name of a function or a section, which say more than the words of the text
        QSet<QString> nameTerms;
        int length = 0;
    };

    struct Hit {
        const Chunk *chunk;
        double score;
    };

    static LispAiIndex &instance();

    // Reads the documents again when they or the package archive changed
    void update();
    // A function that differs between the platforms, as uart-start, has an entry for each of them. The platform
    // chooses among them, and without one it is the first.
    const Chunk *function(const QString &name, const QString &platform = QString()) const;
    const Chunk *section(const QString &name, const QString &platform) const;
    bool isKnown(const QString &name) const;
    // What the documentation writes as a symbol, as 'indexed4 or as the first of a list such as '(thickness 3)
    const QSet<QString> &symbols() const { return mSymbols; }
    // If the documentation has it as the name of a pin, such as pin-ppm
    bool isPin(const QString &name) const { return mPins.contains(name); }
    // Only what the platform and firmware have, when they are given
    static bool isAvailable(const Chunk &chunk, const QString &platform, const QString &firmware);
    // The only function that is one letter from the name, or nothing
    QString oneLetterFrom(const QString &name, const QString &platform, const QString &firmware) const;
    QStringList similar(const QString &name, int num, const QString &platform = QString(),
                        const QString &firmware = QString()) const;
    // What only one controller has is left out, unless hardware names that controller
    QVector<Hit> search(const QString &query, const QSet<Kind> &kinds, int num, const QString &platform = QString(),
                        const QString &firmware = QString(), const QString &hardware = QString()) const;
    // The controllers that hardware names and that have something for what the text is about, by the search words
    // of their pages that the other pages seldom use, such as lamp for the outputs of one
    QString hardwareAbout(const QString &text, const QString &hardware) const;
    // The text without the names of the controllers that have a page
    QString withoutHardware(QString text) const;
    // The functions that only the controllers have that the text names
    QVector<const Chunk*> hardwareFunctions(const QString &text) const;
    // The documentation of the libraries among the packages, such as lib_tca9535, that the request names, by their
    // name or one of their functions: what each is and how it is imported first, then what fits the request best.
    // Code that uses a library does not bring it, as most requests about such code are about something else.
    QVector<const Chunk*> libraryParts(const QString &request) const;
    // The lines that import the libraries whose functions the code calls without importing them, as their
    // documentation has them
    QString libraryImports(const QString &code) const;
    // The init function of a library that the code imports and calls functions of, when the code and the context
    // never call it
    QString libraryInit(const QString &code, const QString &context) const;
    QString render(const Chunk *chunk, int maxChars) const;
    int size() const { return mChunks.size(); }

    static QStringList words(const QString &text);
    static QStringList symbols(const QString &code);

private:
    QVector<Chunk> mChunks;
    QHash<QString, int> mFunctions;
    QMultiHash<QString, int> mOtherEntries;
    QSet<QString> mKeywords;
    QHash<QString, int> mDocFreq;
    QSet<QString> mPins;
    QSet<QString> mSymbols;
    // Of each controller with a page, what people search for that the page is about
    QHash<QString, QStringList> mHardwareKeywords;
    // A library among the packages with its documentation by heading. They are not among the chunks, so that
    // they are only found by their names and change nothing for other requests.
    struct Library {
        QString name;
        QString import;
        QStringList functions;
        QVector<Chunk> parts;
    };
    QVector<Library> mLibraries;
    double mAvgLength = 1.0;
    QString mKey;

    void add(Chunk c);
    void readDocs(const QStringList &paths);
    void readKnowledgeBase();
    void readLibraries();
    void readExamples();
    void addCode(const QString &code, const QString &source);
};

// Problems in LispBM code that a language model wrote, found with the bytecode compiler and the documentation
class LispAiCheck
{
public:
    struct Issue {
        int line = 0;
        QString text;
        bool error = true;
    };
    // If the code could not be read, which is then the only issue, and if anything in the list is an error
    static bool isSyntaxError(const QList<Issue> &issues);
    static bool hasErrors(const QList<Issue> &issues);

    // context is other code that is in scope, such as the rest of the file. platform is ESC or Express and
    // firmware the version of the connected device, both empty when not known.
    static QList<Issue> check(const QString &code, const QString &context,
                              const QString &platform = QString(), const QString &firmware = QString());
    // The code of the LispBM files and packages that code imports, and of their imports, with dir as the
    // directory of relative paths. A comment with fileMark and the name is above the code of each file.
    static QString fileMark() { return ";;; File: "; }
    static QString importedCode(const QString &code, const QString &dir, int depth = 3);
    // Code with brackets that do not match, with the closing brackets where the indentation says that they belong,
    // as small models write the indentation right but lose count of the brackets. Empty when that does not help.
    static QString fixBrackets(const QString &code);
    // Functions, let and loops only run the first expression of their body, without an error. Puts several of them
    // in a block, which is what other Lisps do and what models mean. Returns the code as it is without such.
    // Also takes away a sleep after recv in a loop, which makes events wait. sleeps tells if there was one.
    static QString fixBodies(const QString &code, bool *sleeps = nullptr);
    // LispBM does not let code define t or the name of a function that it or the device has, which models do with a
    // variable for a time or a throttle, or a parameter for a list. Gives those another name. renamed gets the names as
    // they were.
    static QString fixNames(const QString &code, const QString &platform, const QString &firmware,
                            QStringList *renamed = nullptr);
    // Calls of functions that LispBM has under another name get that name, such as to-float for float, and min, max and
    // clamp, which it does not have, get a definition in front of the code. So do the helper functions of the examples
    // that are in shown, the prompt that the model got. added gets the names of those.
    static QString fixCalls(const QString &code, const QString &context, QStringList *added = nullptr,
                            const QString &shown = QString());
    // If code needs something that only context defines
    static bool needsContext(const QString &code, const QString &context);
    // The issues as a request to the model to fix them
    static QString repairRequest(const QList<Issue> &issues);
    // The code of the longest code block of a markdown answer. raw is the code as it is in the answer.
    static QString extractCode(const QString &answer, QString *raw = nullptr);
    // The answer with ``` around its code, which some models leave out
    static QString withCodeBlock(const QString &answer);
    // The function that a request is for, with its parameters: as the request gives it for LispBM, such as
    // (crc8 buf len), and else the function of the code that no other one of it calls
    static QString requestedFunction(const QString &request, const QString &code, QStringList *params = nullptr);
    // The LispBM that VESC Tool translates the C code of an answer to, or nothing with the reason in error. With a
    // name it has to give that function with as many parameters. The functions convert their arguments, as LispBM
    // code calls them with whole numbers where C has a float.
    // The LispBM that VESC Tool makes of the program in C of an answer, with the call of its main function. Without
    // one the result is empty and error says why.
    static QString translateCProgram(const QString &answer, QString *error);
    // A text about LispBM code for the model that wrote it in C: names with _ and calls as in C, without the line
    // numbers of the translation
    static QString inCTerms(QString text);
    // Tells which symbols of code that was translated from C neither the documentation nor the examples have, in
    // the words of an issue, or nothing when there is none
    static QString madeUpSymbols(const QString &lisp);
    static QString translateC(const QString &answer, const QString &name, const QStringList &params,
                              QString *error = nullptr);
    // If the function of code that the request is for has nothing but what C has too: calculations with numbers and
    // bytes. Not one that uses a function of the device, lists, text or symbols.
    static bool onlyCalculates(const QString &code, const QString &request);
};

// The file in the editor and the place in it that a request is about, the cursor or the selection. The code of the
// model goes there. Definitions that it writes again replace the old ones, and new globals go above the expression
// with the cursor, as in its loop they would start over all the time.
class LispAiEdit
{
public:
    QString file;
    int from = 0;
    int to = 0;

    LispAiEdit() {}
    LispAiEdit(const QString &file, int from, int to);
    // A file with <<[ ]>> around the selection or <<|>> at the cursor, for the command line
    static LispAiEdit fromMarked(const QString &text);

    bool isEmpty() const { return file.trimmed().isEmpty(); }
    bool hasSelection() const { return to > from; }
    QString selection() const { return file.mid(from, to - from); }
    // The line of the cursor or the start of the selection
    int line() const { return file.left(from).count('\n') + 1; }

    // A part of the file to replace, in the order of the file. codeLine is the line of its first line in the code.
    struct Part {
        int from = 0;
        int to = 0;
        QString text;
        int codeLine = 1;
    };
    // What to change for code of the model. where tells the user where it goes.
    QList<Part> parts(const QString &code, QString *where = nullptr) const;
    QString applied(const QList<Part> &parts) const;

    // The file with the place marked, for the prompt. Of a long file only what matters for the place and the
    // request is whole, and only the start of the other expressions.
    QString view(int maxChars, const QString &request) const;
    // The expression at the top level around the place, or nothing
    QString enclosing() const;
    // What the check finds in the selection or the whole file. outside gets the names that nothing here defines, as they
    // can come from another file of the project.
    QList<LispAiCheck::Issue> problems(const QString &context, const QString &platform, const QString &firmware,
                                       QStringList *outside) const;
    // If the request is about something in the file, a selection or the expression with the cursor. Otherwise it can be
    // for something new, for which the model needs all of the reference.
    bool isInside() const;
    // If the model needs the file for the request. A small model does worse with a file that has nothing to do with it,
    // so without a selection or a cursor in the code the request has to be about the file by its words. A short file
    // is always needed, as it costs little and the new code has to fit to it.
    bool isAbout(const QString &request) const;
    // If the place is in a loop that runs all the time
    bool isInLoop() const;
    // The code with its endless loop in a thread when there is more of the file after it, which would never run
    QString withThreads(const QString &code) const;
    // Globals outside of the selection that the parts change, which was not asked for
    QStringList changedGlobals(const QList<Part> &parts) const;

private:
    // Where new code goes: in place of an empty line, on a new line above that of pos or on a new line below it
    struct Place {
        enum Where { EmptyLine, Above, Below };
        Where where = EmptyLine;
        int pos = 0;
        int to = 0;
        int indent = 0;
        QString note;
    };
    Place place() const;
};

class QProcess;

struct LispAiTask
{
    QString id;
    // Those without a name are not in the panel, but are chosen from the request
    QString name;
    QString placeholder;
    QString instruction;
    QStringList symbols;
    QStringList sections;
    // The selection or file is put in the prompt
    bool usesCode = false;
    // The answer is code that is checked
    bool writesCode = true;
};

class LispAiPrompt
{
public:
    static QList<LispAiTask> tasks();
    static LispAiTask task(const QString &id);
    // The task with more specific help for a request to write code, such as for a plot, or the same task
    static LispAiTask taskFor(const LispAiTask &task, const QString &request, const LispAiEdit &edit);
    // edit is for a change of something in a file and explain for tasks that write no code
    static QString systemPrompt(bool edit = false, bool explain = false);
    // The first message of a conversation: the reference, the code and the request. context is other code that is in
    // scope, such as that of the imports. facts is what VESC Tool found in the file, as text that ends with an empty
    // line. inC is if the answer is to be a program in C, which gives the examples in C. It is set to false when
    // the request is about what only a controller has or about a library among the packages, as their documentation
    // has its examples in LispBM.
    static QString userMessage(const LispAiTask &task, const QString &request, const QString &code,
                               const LispAiEdit &edit, const QString &target, const QString &platform,
                               const QString &firmware, int budgetChars, QStringList *usedDocs = nullptr,
                               const QString &context = QString(), const QString &facts = QString(),
                               bool *inC = nullptr);
    // A later message of a conversation, with reference that the earlier ones did not have
    static QString followUpMessage(const LispAiTask &task, const QString &request, const LispAiEdit &edit, bool withFile,
                                   const QString &platform, const QString &firmware, int budgetChars,
                                   QStringList *usedDocs, const QString &context = QString(),
                                   const QString &facts = QString());
    // If the request is for a new function that may only calculate with numbers and bytes. Small models write those
    // better in C, which VESC Tool translates to LispBM.
    static bool asksForFunction(const LispAiTask &task, const QString &request, const LispAiEdit &edit);
    // If the function of code that the request is for is one of the helper functions word for word
    static bool isHelper(const QString &code, const QString &request);
    // If the request is for a new program, which small models write better in C: VESC Tool translates the answer to
    // LispBM, which is what is checked, tried and shown. The first message then has its examples in C, and the system
    // prompt is the one for a program in C. Not a change of code that is there, a single function or a request that
    // is about what only LispBM has, such as lists.
    // When the program in C cannot be translated or still has errors after the repairs, the request is asked once
    // more in LispBM.
    static bool asksForCProgram(const LispAiTask &task, const QString &request, const QString &code,
                                const LispAiEdit &edit);
    static QString cProgramSystemPrompt();
    // The messages that ask for such a function in C
    static QString cSystemPrompt();
    static QString cMessage(const QString &request, const QString &name, const QStringList &params);
};

// Files with what the assistant is asked and what it answers, for finding out why an answer was not good. They are
// only written when the setting lispAi/log is on. Each run of VESC Tool that asks something writes a file of its
// own in a folder of the data of VESC Tool, and LISPAI_LOG names one file in place of that, or turns it off when
// it is empty. Each line is a JSON object with the time and a kind: request is what the user asked, model is one
// request to the model with all its messages and what came back, answer is what the user got with the result of
// the check and the trial run, inLisp is that a program in C could not be used and is asked for in LispBM, and
// failed is an error in place of an answer. The questions of the help panel are
// in it too, as requests to the model. The messages have the code of the user in them, and never the key of the
// server.
class LispAiLog
{
public:
    static bool enabled();
    static void setEnabled(bool on);
    // The folder of the files. The oldest are removed when it has more than 200 MB.
    static QString dir();
    // The file of this run, which starts a new one at 20 MB
    static QString file();
    static void add(const QString &kind, QJsonObject entry);
    // For the settings: how many files there are and how large they are together, removing them all, and writing
    // them all to a zip file, which is false when that failed
    static int count(qint64 *bytes = nullptr);
    static void clear();
    static bool exportZip(const QString &path);
};

// A client for the chat completions of an OpenAI-compatible server, such as llama-server of llama.cpp,
// Ollama or LM Studio. It can start llama-server itself with a model file.
class LispAiClient : public QObject
{
    Q_OBJECT

public:
    explicit LispAiClient(QObject *parent = nullptr);
    ~LispAiClient();

    // temperature overrides the one in the settings when it is not negative. frequencyPenalty keeps text from repeating
    // itself. It is not for code, which has to.
    void chat(const QJsonArray &messages, double temperature = -1.0, double frequencyPenalty = 0.0);
    void abort();
    bool isBusy() const { return !mReply.isNull() || mWaitingForServer; }
    // If the last answer ended at the longest answer of the settings or at the end of the context
    bool cutOff() const { return mCutOff; }
    void stopServer();

    static QString settingUrl();
    static bool settingStartServer();

    // Looks if there is a model to use, without starting one
    void checkAvailable();

signals:
    // name is empty when there is none
    void available(QString name, bool onThisComputer);
    void status(QString text);
    void token(QString text);
    void finished(QString text, QString error);

private:
    QNetworkAccessManager mNet;
    QPointer<QNetworkReply> mReply;
    QPointer<QNetworkReply> mHealthReply;
    QPointer<QNetworkReply> mModelsReply;
    QProcess *mServer = nullptr;
    QString mServerLog;
    QByteArray mBuffer;
    QByteArray mOther;
    QString mText;
    bool mInThink = false;
    bool mThought = false;
    bool mCutOff = false;
    QString mStreamError;
    QJsonArray mPending;
    double mTemperature = -1.0;
    double mFrequencyPenalty = 0.0;
    bool mWaitingForServer = false;
    // The local model did not start on the graphics card
    bool mNoGpu = false;
    QTimer mHealthTimer;
    QElapsedTimer mServerStarted;
    QElapsedTimer mRequestTime;
    QString mStats;

    void send();
    void checkHealth();
    void startServerAndSend();
    void processLine(const QByteArray &line);
    void fail(const QString &error);
    void log(const QString &error) const;
};

// A conversation with the model about a task: the prompt, the answers, the check of their code and the requests
// to fix it, the same for the panel of the Lisp page and for the command line
class LispAiConversation : public QObject
{
    Q_OBJECT

public:
    explicit LispAiConversation(QObject *parent = nullptr);

    LispAiClient *client() const { return mClient; }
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
        QList<LispAiCheck::Issue> issues;
        bool fixing = false;
        int attempt = 0;
        // The code ran in the simulation without errors
        bool tried = false;
        // The issues are those of the code that the answer explains
        bool reviewed = false;
        // The file with the code in it, and where that is, when the request was about a file
        QString file;
        QString where;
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
    LispAiClient *mClient;
    LispAiTrial *mTrial;
    Answer mAnswer;
    QString mDbcCode;
    QJsonArray mMessages;
    LispAiTask mTask;
    QString mTaskId;
    QString mContext;
    QString mPlatform;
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
    // The request is for a function that the model also writes in C when its answer in LispBM only calculates.
    // That is asked with messages of their own, and the translation becomes the answer to the request in mMessages.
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
    QList<LispAiCheck::Issue> mReview;
    enum TrialOf { NoTrial, FileTrial, AnswerTrial };
    TrialOf mTrialOf = NoTrial;
    bool mTrialWaits = false;

    void setEdit(const LispAiEdit &edit, const QString &context);
    void tryFile(const QString &file);
    void send(const QString &file);
    QString fileFacts(const QString &file) const;
    QString contextOf(const QString &code) const;
    QList<LispAiCheck::Issue> checkCode(const QString &code);
    bool canTry(const QString &code) const;
    QString runCode() const;
    void startTrial();
    void trialFinished(const LispAiTrial::Result &r);
    static QString problemKey(const QString &text);
    void begin(const LispAiTask &task, const QString &request, const QString &code, const LispAiEdit &edit,
               const QString &context, const QString &target, const QString &platform, const QString &firmware,
               Way way, const QString &hint);
    void follow(const QString &request, const LispAiEdit &edit, const QString &context, bool again,
                const QString &hint);
    void clientFinished(const QString &reply, const QString &error);
    void askInLisp(const QString &why);
    void finishAnswer();
};

#endif // LISPAI_H
