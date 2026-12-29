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

#include "lispaiconversation.h"
#include "lispindex.h"
#include "lisptrial.h"
#include "dashsim/dashcheck.h"
#include "llm/llmclient.h"
#include <QFile>
#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSettings>

LispAiConversation::LispAiConversation(QObject *parent) : QObject(parent)
{
    mClient = new LlmClient(this);
    // While the model writes a function in C, its answer in LispBM stays the one that shows
    connect(mClient, &LlmClient::status, this, [this](QString text) {
        if (!mInC) {
            emit status(text);
        }
    });
    connect(mClient, &LlmClient::token, this, [this](QString text) {
        if (!mInC) {
            emit token(text);
        }
    });
    connect(mClient, &LlmClient::finished, this, &LispAiConversation::clientFinished);

    mTrial = new LispTrial(this);
    connect(mTrial, &LispTrial::finished, this, &LispAiConversation::trialFinished);

    // What the user gets, for the log
    connect(this, &LispAiConversation::answered, this, [](const Answer &a) {
        if (!LlmLog::enabled()) {
            return;
        }
        QJsonArray issues;
        for (const auto &i: a.issues) {
            issues.append(QJsonObject({{"line", i.line}, {"text", i.text}, {"error", i.error}}));
        }
        LlmLog::add("answer", {{"code", a.code}, {"issues", issues}, {"askedToFix", a.fixing},
                                  {"attempt", a.attempt}, {"tried", a.tried}, {"fromC", a.fromC}, {"where", a.where}});
    });
    connect(this, &LispAiConversation::failed, this, [](const QString &, const QString &error) {
        LlmLog::add("failed", {{"error", error}});
    });
}

int LispAiConversation::budget()
{
    return qEnvironmentVariableIsSet("LISPAI_CONTEXT_CHARS") ? qEnvironmentVariableIntValue("LISPAI_CONTEXT_CHARS") :
                                                               QSettings().value("lispAi/contextChars", 6000).toInt();
}

int LispAiConversation::maxFixAttempts()
{
    return qEnvironmentVariableIsSet("LISPAI_FIX_ATTEMPTS") ? qEnvironmentVariableIntValue("LISPAI_FIX_ATTEMPTS") :
                                                              QSettings().value("lispAi/fixAttempts", 2).toInt();
}

bool LispAiConversation::cPrograms()
{
    return qEnvironmentVariableIsSet("LISPAI_CPROG") ? qEnvironmentVariableIntValue("LISPAI_CPROG") > 0 :
                                                       QSettings().value("lispAi/cPrograms", true).toBool();
}

bool LispAiConversation::cFunctions()
{
    return qEnvironmentVariableIsSet("LISPAI_C") ? qEnvironmentVariableIntValue("LISPAI_C") > 0 :
                                                   QSettings().value("lispAi/cFunctions", true).toBool();
}

void LispAiConversation::start(const LispAiTask &task, const QString &request, const QString &code,
                               const LispAiEdit &edit, const QString &context, const QString &target,
                               const QString &platform, const QString &firmware)
{
    mTriedC = false;
    mTriedLisp = false;
    mCFailed = false;
    mLastInC = false;
    mAgain = [this, task, request, code, edit, context, target, platform, firmware]
            (Way way, const QString &hint) {
        begin(task, request, code, edit, context, target, platform, firmware, way, hint);
    };
    mAgain(AsSet, QString());
}

// What the user says about an answer that was not right goes after the request that is asked again
static QString withHint(const QString &message, const QString &hint)
{
    return hint.trimmed().isEmpty() ? message : message + "\n\nAn earlier answer to this request was not right. The "
                                                          "user says about it: " + hint.trimmed();
}

void LispAiConversation::retry(const QString &hint)
{
    if (canRetry()) {
        // A new program the other way than the answer that the user has, unless C gave no program that could be
        // used for this request
        mAgain(mLastInC || mCFailed ? InLisp : InC, hint);
    }
}

void LispAiConversation::begin(const LispAiTask &task, const QString &request, const QString &code,
                               LispAiEdit edit, const QString &context, const QString &target,
                               const QString &platform, const QString &firmware, Way way, const QString &hint)
{
    // Until the request is sent, which can wait for a trial run of the file
    mMessages = QJsonArray();
    mTask = LispAiPrompt::taskFor(task, request, edit);
    mTaskId = task.id;
    // Without a device the platform is that of the file, and the request can name another one
    mConnected = !firmware.isEmpty();
    mFirmware = firmware;
    mUsedDocs.clear();
    mRequest = request.trimmed();
    mFileShown = !task.writesCode || (!edit.isEmpty() && edit.isAbout(request));
    const QString named = mConnected ? QString() : LispAiPrompt::namedPlatform(mRequest);
    // Not when the connected device is an ESC, which a dash can be next to
    const QString other = LispAiPrompt::dash(mRequest);
    mDash = mConnected && platform != "Express" ? QString() : other.isEmpty() ? LispAiPrompt::dash(target) : other;
    const QString tgt = !mDash.isEmpty() ? LispAiPrompt::dashTarget(target, mDash, edit.isEmpty()) :
                                           named.isEmpty() ? target : LispAiPrompt::namedTarget(named);
    mTarget = tgt;
    mPlatform = named.isEmpty() ? platform : named;
    mNamed = !named.isEmpty();
    LlmLog::add("request", {{"task", mTask.id}, {"request", mRequest}, {"target", tgt}, {"platform", mPlatform},
                               {"firmware", firmware}, {"inFile", !edit.isEmpty()}, {"again", way != AsSet},
                               {"hint", hint}});
    if (task.writesCode) {
        edit.without = LispAiPrompt::unwanted(mRequest, edit.hasSelection() ? edit.selection() : edit.file);
    }
    setEdit(edit, context);
    mCProgram = (way == InC || (way == AsSet && cPrograms())) &&
            LispAiPrompt::asksForCProgram(mTask, request, code, edit);
    mAsksC = !mCProgram && cFunctions() && LispAiPrompt::asksForFunction(mTask, request, edit);
    mInC = false;
    mFromC = false;
    mCAttempt = 0;
    mLispReply.clear();
    if (!task.writesCode && edit.isEmpty()) {
        // A follow-up only gets the file again when it changed
        mEdit = LispAiEdit(code, 0, 0);
    }

    mSend = [this, task, request, code, edit, context, tgt, hint]() {
        QString user = withHint(LispAiPrompt::userMessage(mTask, request, code, edit, tgt, mPlatform, mFirmware,
                                                          budget(), &mUsedDocs, context, fileFacts(mEdit.file),
                                                          &mCProgram), hint);
        user = LispAiPrompt::forDash(user, mDash);
        review(mEdit, context);
        QString system = mCProgram ? LispAiPrompt::cProgramSystemPrompt() :
                                     LispAiPrompt::systemPrompt(mInFile && edit.isInside(), !task.writesCode);
        if (mCProgram) {
            mLispUser = withHint(LispAiPrompt::userMessage(mTask, request, code, edit, tgt, mPlatform, mFirmware,
                                                           budget(), nullptr, context, fileFacts(mEdit.file)), hint);
            mLispUser = LispAiPrompt::forDash(mLispUser, mDash);
        }
        // Asked the same way as before, the answer has to vary more to be another one
        const bool vary = mCProgram ? mTriedC : mTriedLisp;
        (mCProgram ? mTriedC : mTriedLisp) = true;
        mMessages = QJsonArray({QJsonObject({{"role", "system"}, {"content", system}}),
                                QJsonObject({{"role", "user"}, {"content", user}})});
        mClient->chat(mMessages, vary ? 0.7 : -1.0, mTask.writesCode ? 0.0 : 0.5);
    };
    send(mEdit.file);
}

void LispAiConversation::followUp(const QString &request, const LispAiEdit &edit, const QString &context)
{
    // Asked again it starts from the conversation as it is now
    const QJsonArray messages = mMessages;
    const QStringList docs = mUsedDocs;
    const LispAiTask task = mTask;
    const bool shown = mFileShown;
    const QString platform = mPlatform;
    mAgain = [this, messages, docs, task, shown, platform, request, edit, context](Way, const QString &hint) {
        mPlatform = platform;
        mMessages = messages;
        mUsedDocs = docs;
        mTask = task;
        mFileShown = shown;
        follow(request, edit, context, true, hint);
    };
    follow(request, edit, context, false, QString());
}

void LispAiConversation::follow(const QString &request, LispAiEdit edit, const QString &context, bool again,
                                const QString &hint)
{
    // The model has seen the file, but not what changed in it since. For code it also needs the place as it is now,
    // and the file when this request is the first that is about it.
    bool withFile = edit.hasSelection() || edit.file != mEdit.file ||
            (mTask.writesCode && !edit.isEmpty() && (mFileShown ? edit.from != mEdit.from : edit.isAbout(request)));
    mFileShown = mFileShown || (withFile && !edit.isEmpty());
    mRequest = request.trimmed();
    const bool tells = mTask.writesCode && LispAiPrompt::onlyTells(mRequest);
    if (mTaskId == "ask" && !tells) {
        // What the trial run expects, which goes on until the request is about something else
        static const QRegularExpression ends("\\b(instead|rather than|without|remove|no longer|any ?more|stop)\\b",
                                             QRegularExpression::CaseInsensitiveOption);
        auto t = LispAiPrompt::taskFor(LispAiPrompt::task(mTaskId), mRequest, edit);
        if (t.id != mTaskId || edit.isInside() || ends.match(mRequest).hasMatch()) {
            mTask = t;
        }
    }
    LlmLog::add("request", {{"task", mTask.id}, {"request", mRequest}, {"followUp", true},
                               {"inFile", !edit.isEmpty()}, {"again", again}, {"hint", hint}});
    // The Express is another device than the one of the code when that uses the outputs of the 39-pin connector
    const bool other = tells || (edit.file + mAnswer.code).contains("/lib_io_39p/");
    const QString named = mConnected ? QString() : other ? LispAiPrompt::toldPlatform(mRequest) :
                                                           LispAiPrompt::namedPlatform(mRequest);
    const QString dash = mConnected ? QString() : LispAiPrompt::dash(mRequest);
    const QString target = !dash.isEmpty() && dash != mDash ? LispAiPrompt::dashTarget(QString(), dash, edit.isEmpty()) :
                                                  named == mPlatform ? QString() : LispAiPrompt::namedTarget(named);
    mDash = dash.isEmpty() ? mDash : dash;
    mPlatform = named.isEmpty() ? mPlatform : named;
    mNamed = !named.isEmpty();
    // When it is for another platform after all, also what that does not have
    if (mTask.writesCode) {
        edit.without = LispAiPrompt::unwanted(mRequest, edit.hasSelection() ? edit.selection() : edit.file,
                                              target.isEmpty() ? QString() : named);
    }
    setEdit(edit, context);

    const QString news = tells ? LispAiPrompt::toldNumbers(mRequest, edit.isEmpty() ? mAnswer.code : edit.file) : QString();
    mSend = [this, request, edit, context, target, withFile, again, hint, news]() {
        QString user = LispAiPrompt::followUpMessage(mTask, request, edit, withFile, mPlatform, mFirmware, budget() / 2,
                                                     &mUsedDocs, context, fileFacts(edit.file) + news, target);
        user = LispAiPrompt::forDash(user, mDash);
        review(withFile ? edit : LispAiEdit(), context);
        mMessages.append(QJsonObject({{"role", "user"}, {"content", withHint(user, hint)}}));
        mClient->chat(mMessages, again ? 0.7 : -1.0, mTask.writesCode ? 0.0 : 0.5);
    };
    send(edit.file);
}

// If a request is about something that does not work. An explanation is asked that in more ways.
static bool asksAboutFault(const QString &request, bool writes)
{
    static const QRegularExpression rx("\\b(why|wrong|bugs?|errors?|fix|fail\\w*|broken|crash\\w*|mistakes?|stuck|hangs?|"
                                       "(does|do|did|is|are|was)( not|n't) work\\w*|not working|no longer works?|"
                                       "nothing (happens|is \\w+|gets \\w+|comes)|stops? (with|after|working|right)|"
                                       "never (runs?|gets|prints?|sends?|works?))\\b",
                                       QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression more("\\b(correct|problems?|should|supposed|expected|instead)\\b",
                                         QRegularExpression::CaseInsensitiveOption);
    return rx.match(request).hasMatch() || (!writes && more.match(request).hasMatch());
}

// Sends the request that is prepared. One about something that does not work waits for the trial run of the file.
void LispAiConversation::send(const QString &file)
{
    mFixesFile = !file.trimmed().isEmpty() && asksAboutFault(mRequest, mTask.writesCode);
    if (mFixesFile) {
        tryFile(file);
        if (mTrialOf == FileTrial) {
            emit status(tr("Trial run of the file in the simulation..."));
            return;
        }
    }
    auto send = mSend;
    mSend = nullptr;
    send();
}

// Runs the file as it is in the simulation, once for each version of it
void LispAiConversation::tryFile(const QString &file)
{
    if (file == mTriedFile) {
        return;
    }
    if (mTrialOf == FileTrial) {
        // Of a version that the file had before
        stopTrial();
        mTrialOf = NoTrial;
    }
    mOldTrialProblems.clear();
    mFileFacts.clear();
    mTriedFile.clear();
    if (mTrialOf == NoTrial && canTry(file) && runTrial(file)) {
        mTriedFile = file;
        mTrialOf = FileTrial;
    }
}

// What VESC Tool knows about the file, for a request about something that does not work
QString LispAiConversation::fileFacts(const QString &file) const
{
    QStringList found;
    // An explanation gets the result of the check in any case
    for (const auto &i: mFixesFile && mTask.writesCode ? LispCheck::check(file, mContext, mPlatform, mFirmware) :
                                                         QList<LispCheck::Issue>()) {
        if (i.error && found.size() < 4) {
            found.append(i.text);
        }
    }
    if (mFixesFile && file == mTriedFile) {
        found += mFileFacts;
    }
    return found.isEmpty() ? QString() : "VESC Tool has checked the file as it is and run it in its simulation, and found "
                                         "this:\n- " + found.join("\n- ") + "\n\n";
}

void LispAiConversation::review(const LispAiEdit &edit, const QString &context)
{
    mReview.clear();
    mReviewed = !mTask.writesCode && !edit.isEmpty();
    if (!mReviewed) {
        return;
    }

    QStringList outside;
    mReview = edit.problems(context, mPlatform, mFirmware, &outside);
    for (const auto &f: mFixesFile && edit.file == mTriedFile ? mFileFacts : QStringList()) {
        mReview.append({0, f, true});
    }
    if (!outside.isEmpty()) {
        const int num = outside.size();
        mReview.append({0, tr("Not found in this file, its imports or the documentation, so another file has to define: %1.")
                           .arg(outside.mid(0, 12).join(", ") + (num > 12 ? tr(" and %1 more").arg(num - 12) : QString())),
                        false});
    }
}

// Prepares to check code in the file, for which the problems that the file has without it are needed
void LispAiConversation::setEdit(const LispAiEdit &edit, const QString &context)
{
    mFixAttempt = 0;
    mLostAttempt = -1;
    mContext = context;
    mInFile = !edit.isEmpty() && mTask.writesCode;
    mEdit = edit;

    if (!mInFile) {
        mContext += "\n" + edit.file;
        return;
    }

    auto issues = LispCheck::check(edit.file, context, mPlatform, mFirmware);
    if (LispCheck::isSyntaxError(issues)) {
        // Not finished, so the code is checked without the rest of the file
        mInFile = false;
        mContext += "\n" + edit.file;
        return;
    }

    if (mCheckedFile != edit.file) {
        mCheckedFile = edit.file;
        mOldProblems.clear();
        for (const auto &i: issues) {
            mOldProblems.insert(problemKey(i.text));
        }
    }
    tryFile(edit.file);
}

// A problem without the numbers, which are different when lines were added
QString LispAiConversation::problemKey(const QString &text)
{
    static const QRegularExpression numbers("(?<![\\w-])-?\\d+(\\.\\d+)?(?![\\w-])");
    return QString(text).remove(numbers);
}

// The code of the packages that the code imports itself, such as a library
static QString packageCode(const QString &code)
{
    static const QRegularExpression packageRx("\\(\\s*import\\s+\"pkg[^\"]*\"[^()]*\\)");
    QString imports;
    auto it = packageRx.globalMatch(code);
    while (it.hasNext()) {
        imports += it.next().captured() + "\n";
    }
    return imports.isEmpty() ? QString() : LispCheck::importedCode(imports, QString(), 1);
}

// The trial run loads packages, but not other files
bool LispAiConversation::canTry(const QString &code) const
{
    return LispTrial::isAvailable() && !LispCheck::needsContext(code + "\n" + packageCode(code), mContext);
}

// What runs in the trial of an answer: the file with the code in it, or the code with what it uses
QString LispAiConversation::runCode() const
{
    return mInFile ? mAnswer.file : mAnswer.code;
}

bool LispAiConversation::runTrial(const QString &code, bool limits)
{
#ifdef HAS_LISPBM
    if (!mDash.isEmpty()) {
        QFile file(mDashDir.filePath("main.lisp"));
        if (!file.open(QIODevice::WriteOnly)) {
            return false;
        }
        // The CAN ID of the simulated ESC, or the code would have no values to show
        static const QRegularExpression idRx("(\\(def(?:ine)? esc-id )\\d+\\)");
        file.write(QString(code).replace(idRx, "\\174)").toUtf8());
        file.close();
        mDashTrial = new DashCheck(this);
        connect(mDashTrial, &DashCheck::finished, this, [this]() {
            const auto run = mDashTrial->cases().first();
            stopTrial();
            LispTrial::Result r;
            r.ran = true;
            static const QRegularExpression timeRx("^\\[ *[\\d.]+\\] ");
            for (const auto &line: run.text.split('\n').filter(timeRx)) {
                r.prints.append(QString(line).remove(timeRx));
            }
            r.errors = LispTrial::errorsOf(r.prints);
            for (const auto &p: run.problems) {
                // The errors are there with more about them
                if (!p.contains("Error: ") && !p.contains("errors were printed")) {
                    r.display.append(QString(p).remove("Problem: "));
                }
            }
            for (const auto &n: run.notes) {
                mAnswer.issues.append({0, n, false});
            }
            trialFinished(r);
        });
        mDashTrial->start(mDash, file.fileName(), QString(), QString(), mDashDir.path(), true);
        return true;
    }
#endif
    return mTrial->start(code, LispTrial::defaultScenario(code, mTask.id, limits));
}

void LispAiConversation::stopTrial()
{
    mTrial->stop();
    if (mDashTrial) {
        mDashTrial->disconnect(this);
        mDashTrial->deleteLater();
        mDashTrial = nullptr;
    }
}

void LispAiConversation::startTrial()
{
    if (mTrialOf == FileTrial) {
        // Starts when that one is done
        mTrialWaits = true;
        return;
    }

    const QString all = runCode();
    static const QRegularExpression limitsRx("\\b(limit\\w*|at most|max(imum)?|(no|never) more than|up to)\\b",
                                             QRegularExpression::CaseInsensitiveOption);
    if (runTrial(all, mRequest.contains(limitsRx))) {
        mTrialOf = AnswerTrial;
    } else {
        finishAnswer();
    }
}

// A function of VESC that the simulation does not have stops the trial run there, which says nothing about the code.
// Those of the libraries among the packages are in their code, so without one the library is not loaded.
static bool isMissingInSimulation(const QString &error)
{
    static const QRegularExpression rx("^variable_not_bound, In: ([^,\\s]+)");
    auto f = LispIndex::instance().function(rx.match(error).captured(1));
    return f && !f->library;
}

// What the errors of LispBM usually come from
static QString errorHint(const QString &error, const QString &code)
{
    // The form of the function that got something wrong says more than the kind of the error
    static const QRegularExpression inRx("\\bIn: ([^,\\s]+)");
    static const QRegularExpression formRx("The form of an? `[^`]+` expression is `(\\([^`]+\\))`");
    auto f = LispIndex::instance().function(inRx.match(error).captured(1));
    QString form = f ? (f->signature.isEmpty() ? formRx.match(f->text).captured(1) : f->signature) : QString();
    if (!form.isEmpty()) {
        form = " " + QObject::tr("The form of `%1` is `%2`.").arg(f->name, form);
    }

    if (error.contains("In: str-from-n")) {
        return QObject::tr("`str-from-n` takes a number and a format with one place for it, such as "
                           "`(str-from-n x \"%.1f V\")`. For a float without decimals the format is \"%.0f\", and "
                           "\"%d\" is only for a whole number such as `(to-i x)`.");
    } else if (error.contains("In: str-join") || error.contains("In: str-merge")) {
        return QObject::tr("`str-merge` only takes text. Make text of a number with `(to-str x)`, or with "
                           "`(str-from-n x \"%.1f\")` for one decimal.");
    } else if (error.contains("In: hw-set-out")) {
        return QObject::tr("`hw-set-out` takes two numbers: the output 1, 2 or 3, and 1 for on or 0 for off. It does not "
                           "take t or nil, so write `(hw-set-out 1 (if condition 1 0))`.");
    } else if (error.contains("bound to: nil, In: ix") && code.contains("lib_io_39p")) {
        // The error is inside of the library, and models counted the outputs from 0 or 1
        return QObject::tr("`io-write` and `io-pwm` got a pin that is not an output. Their first argument is the number of "
                           "the pin on the connector, so pin 18 is `(io-pwm 18 500 0.5)`. The pins with PWM are 18, 19, 31, "
                           "32 and 35.");
    } else if (error.startsWith("out_of_stack")) {
        return QObject::tr("A thread ran out of stack. Give it a larger one, such as `(loopwhile-thd 150 t ...` or "
                           "`(spawn 150 function)`.");
    } else if (error.contains("not applicable")) {
        return QObject::tr("Something that is not a function is called, often from an extra pair of brackets around a "
                           "value.");
    } else if (error.startsWith("type_error")) {
        return QObject::tr("A function got the wrong type, such as nil or text instead of a number.") + form;
    } else if (error.startsWith("variable_not_bound")) {
        return QObject::tr("Something is used before it is defined. Definitions go to the top.");
    } else if (error.contains("number of arguments")) {
        return QObject::tr("A function was called with too few or too many arguments.") + form;
    }
    return QString();
}

void LispAiConversation::trialFinished(const LispTrial::Result &r)
{
    auto trialOf = mTrialOf;
    mTrialOf = NoTrial;
    // The file does not have to do what the request is about
    static const QRegularExpression servoRx("\\bservos?\\b", QRegularExpression::CaseInsensitiveOption);
    auto problems = LispTrial::problems(r, trialOf == FileTrial ? QString() : mTask.id,
                                        (mRequest + mEdit.file + mAnswer.code).contains(servoRx));
    problems += r.display;
    // Not when the request is to drive without the throttle, or says itself which voltage means that it is released
    static const QRegularExpression restRx("\\b(cruise|constant|hold|keep|without (the )?throttle|invert\\w*|revers\\w*|swap"
                                           "\\w*|opposite|boost|adds?|on top|\\d+(\\.\\d+)? ?v(olts?)?)\\b",
                                           QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression throttleRx("\\bthrottle\\b", QRegularExpression::CaseInsensitiveOption);
    if (r.drivesAtRest && (mInFile || mTask.id == "throttle" || mRequest.contains(throttleRx)) &&
            !restRx.match(mRequest).hasMatch()) {
        QString text = tr("The motor is driven while the throttle is released, which is 0.8 V on an ADC. The command "
                          "has to depend on the throttle and be 0 then.");
        if (runCode().contains("(gpio-read")) {
            // Else the model stops the motor when the button is pressed
            text += " " + tr("Where a button or switch changes the command, multiply the throttle by the limit, as in "
                             "`(* 0.5 throttle)`.");
        }
        problems.append(text);
    }

    static const QRegularExpression directionRx("\\b(revers\\w*|backwards?|both directions|brak\\w*|regen\\w*|negative|"
                                                "signed|direction|ppm|joystick|minus|left|sign)\\b|-\\d",
                                                QRegularExpression::CaseInsensitiveOption);
    if (!r.backwards.isEmpty() && !mInFile && !mRequest.contains(directionRx)) {
        problems.append(tr("The motor gets `%1` while the throttle is released, which is 0.8 V on an ADC, and that drives "
                           "it backwards. Set the value to 0 when it is below 0.").arg(r.backwards));
    }

    // Not when the request is about something else than the motor
    static const QRegularExpression otherRx("\\b(prints?|plots?|shows?|logs?|send|display|light|lamp|led|relay|servo)\\b",
                                            QRegularExpression::CaseInsensitiveOption);
    if (r.silent > 0.5 && r.ran && r.errors.isEmpty() && !r.incomplete && !mInFile && mPlatform != "Express" &&
            mRequest.contains(throttleRx) && !mRequest.contains(otherRx)) {
        problems.append(tr("The motor got no command for %1 seconds. Give it one in every round of the loop, also while a "
                           "button or switch is open or a condition does not hold, which is the throttle then.")
                        .arg(r.silent, 0, 'f', 1));
    }

    if (trialOf == FileTrial) {
        for (const auto &e: r.errors + problems) {
            mOldTrialProblems.insert(problemKey(e));
        }
        for (const auto &e: r.incomplete ? QStringList() : r.errors.mid(0, 2)) {
            if (!isMissingInSimulation(e)) {
                mFileFacts.append((tr("It stopped with this error in a trial run: %1.").arg(e) + " " +
                                   errorHint(e, mTriedFile)).trimmed());
            }
        }
        for (const auto &p: problems) {
            mFileFacts.append(tr("In a trial run: %1").arg(p));
        }
        if (mSend) {
            auto send = mSend;
            mSend = nullptr;
            send();
            return;
        }
        if (mTrialWaits) {
            mTrialWaits = false;
            startTrial();
        }
        return;
    }

    // Errors can come from the simulation when it does not have all that the code uses
    mAnswer.tried = r.ran && r.errors.isEmpty() && !r.incomplete;
    // What the file did already is not from the model, unless the request is to fix it
    const bool excuse = mInFile && !mFixesFile;
    for (const auto &e: r.errors.mid(0, 3)) {
        if (r.incomplete || isMissingInSimulation(e) || (excuse && mOldTrialProblems.contains(problemKey(e)))) {
            continue;
        }
        mAnswer.issues.append({0, (tr("The code stopped with an error in a trial run: %1.").arg(e) + " " +
                                   errorHint(e, runCode())).trimmed(), true});
    }
    for (const auto &p: problems) {
        if (!excuse || !mOldTrialProblems.contains(problemKey(p))) {
            mAnswer.issues.append({0, tr("In a trial run: %1").arg(p), true});
            mAnswer.tried = false;
        }
    }
    finishAnswer();
}

// The context of the file, and the packages of the answer, so that the functions of those are known too
QString LispAiConversation::contextOf(const QString &code) const
{
    return mContext + packageCode(code);
}

// Small models take the channel of pwm-start for the pin, which only what the request says can tell
static QList<LispCheck::Issue> pwmPinIssues(const QString &request, const QString &code)
{
    static const auto opt = QRegularExpression::CaseInsensitiveOption;
    static const QRegularExpression pinRx("\\b(?:pin|gpio) ?(\\d+)\\b", opt);
    static const QRegularExpression startRx("\\(pwm-start(?:\\s+(?:\\([^()]*\\)|[^\\s()]+)){2}\\s+(\\d+)\\s+(\\d+)\\b");
    QStringList pins;
    for (auto it = pinRx.globalMatch(request); it.hasNext();) {
        pins.append(it.next().captured(1));
    }
    QList<LispCheck::Issue> res;
    for (auto it = startRx.globalMatch(code); it.hasNext();) {
        const auto m = it.next();
        if (pins.contains(m.captured(1)) && !pins.contains(m.captured(2))) {
            const int line = int(code.left(m.capturedStart()).count('\n')) + 1;
            res.append({line, QObject::tr("Line %1: this output is on pin %2 and not on pin %3. The arguments are "
                                          "(pwm-start freq duty channel pin bits), so for pin %3 write 0 %3 in place of "
                                          "%3 %2, and 0 as the channel of `pwm-set-duty`.")
                        .arg(line).arg(m.captured(2), m.captured(1)), true});
        }
    }
    return res;
}

// Small models sometimes take a pin of the processor for an output of the 39-pin connector, which only its library has
static QList<LispCheck::Issue> outputIssues(const QStringList &pins, const QString &code)
{
    static const QRegularExpression libraryRx("\\(io-(write|pwm|read)\\s");
    if (pins.isEmpty() || code.contains(libraryRx)) {
        return QList<LispCheck::Issue>();
    }
    return {{0, QObject::tr("Pin %1 is an output of the 39-pin connector and not a pin of the processor, so use (io-write %1 1) "
                            "to turn it on, (io-write %1 0) to turn it off or (io-pwm %1 500 duty) to dim it.")
             .arg(pins.first()), true}};
}

// Models keep the pin of an example, or read an ADC input instead. all is the code with the rest of the file.
static QList<LispCheck::Issue> pinNameIssues(const QString &request, const QString &all)
{
    static const auto opt = QRegularExpression::CaseInsensitiveOption;
    static const QRegularExpression pinRx("\\b(rx|tx)\\b", opt);
    static const QRegularExpression otherRx("\\b(uart|i2c|spi|io)-", opt);
    for (auto it = pinRx.globalMatch(all.contains(otherRx) ? QString() : request); it.hasNext();) {
        const QString pin = it.next().captured(1).toLower();
        if (!all.contains("'pin-" + pin)) {
            return {{0, QObject::tr("The request has the %1 pin, which the code does not use. It is `'pin-%1`, as in "
                                    "`(gpio-read 'pin-%1)` and `(gpio-write 'pin-%1 1)`, and `(gpio-configure 'pin-%1 "
                                    "mode)` before the loop.").arg(pin), true}};
        }
    }
    // An output that the code only sets up, and then beeps with the motor or prints instead
    static const QRegularExpression switchesRx("\\((gpio-write|gpio-hold|pwm|rgbled|servo|set-servo)");
    for (auto it = pinRx.globalMatch(all.contains(switchesRx) ? QString() : request); it.hasNext();) {
        const QString pin = it.next().captured(1).toLower();
        if (all.contains("(gpio-configure 'pin-" + pin + " 'pin-mode-out")) {
            return {{0, QObject::tr("The code makes an output of the %1 pin and never switches it. Turn on what is connected to "
                                    "it with `(gpio-write 'pin-%1 1)` and off with `(gpio-write 'pin-%1 0)`.").arg(pin), true}};
        }
    }
    static const QRegularExpression buttonRx("\\b(button|switch) (is )?(connected )?(on|to|at|between) (the )?(rx|tx)\\b", opt);
    if (request.contains(buttonRx) && all.contains("(gpio-configure ") && !all.contains("(gpio-read")) {
        return {{0, QObject::tr("The code sets up the pin of the button or switch and never reads it, so it does not do "
                                "what the request says about that. `(= (gpio-read 'pin-%1) 0)` is true while it connects "
                                "the pin to ground.").arg(pinRx.match(request).captured(1).toLower()), true}};
    }
    return QList<LispCheck::Issue>();
}

// A pin that is read without a mode floats, and an output reads what it is set to, which is only meant when the code
// switches it. An input can not be switched. all is the code with the rest of the file, which can set up the pin too, as
// can the packages.
static QList<LispCheck::Issue> inputIssues(const QString &code, const QString &all, const QString &packages)
{
    static const QRegularExpression readRx("\\(gpio-read\\s+('[\\w-]+|\\d+)\\s*\\)");
    for (auto it = readRx.globalMatch(code); it.hasNext();) {
        const auto m = it.next();
        const QString pin = m.captured(1);
        auto has = [&](const QString &function, const QString &arg) {
            return (all + packages).contains(QRegularExpression("\\(" + function + "\\s+" + pin + arg));
        };
        const bool switches = has("gpio-write", "\\s+[^01\\s]") ||
                (has("gpio-write", "\\s+0\\b") && has("gpio-write", "\\s+1\\b"));
        const bool isOutput = has("gpio-configure", "\\s+'pin-mode-out\\b") &&
                !has("gpio-configure", "\\s+'pin-mode-(?!out\\b)") && !switches;
        // The code can have the pin in a variable
        static const QRegularExpression variableRx("\\(gpio-configure\\s+[^'\\d\\s]");
        if (isOutput || (!has("gpio-configure", "\\s") && !all.contains(variableRx))) {
            const int line = int(code.left(m.capturedStart()).count('\n')) + 1;
            return {{line, QObject::tr("Line %1: the pin of `(gpio-read %3)` is %2. Before the loop, use "
                                       "`(gpio-configure %3 'pin-mode-in-pu)` when what is connected pulls it to "
                                       "ground, or `(gpio-configure %3 'pin-mode-in-pd)` when it pulls it to 3.3 V.")
                     .arg(line).arg(isOutput ? QObject::tr("an output") :
                                               QObject::tr("not set up as an input"), pin), true}};
        }
    }
    static const QRegularExpression writeRx("\\(gpio-write\\s+('[\\w-]+)");
    for (auto it = writeRx.globalMatch(code); it.hasNext();) {
        const auto m = it.next();
        const QString mode = "(gpio-configure " + m.captured(1) + " 'pin-mode-";
        if ((all + packages).contains(mode + "in") && !(all + packages).contains(mode + "out")) {
            const int line = int(code.left(m.capturedStart()).count('\n')) + 1;
            return {{line, QObject::tr("Line %1: `gpio-write` switches a pin that is set up as an input. Use "
                                       "`(gpio-configure %2 'pin-mode-out)` for it before the loop.")
                     .arg(line).arg(m.captured(1)), true}};
        }
    }
    return QList<LispCheck::Issue>();
}

// Code that reads its values once, for a request about what happens later. all is the code with the rest of the file.
static QList<LispCheck::Issue> onceIssues(const QString &request, const QString &code, const QString &all)
{
    static const auto opt = QRegularExpression::CaseInsensitiveOption;
    static const QRegularExpression laterRx("\\b(when(?! the (script|code|program))|whenever|while|as long as|"
                                            "(every|each) time|always)\\b", opt);
    static const QRegularExpression onceRx("\\b(once|script starts?|functions?|for \\d+|at the start)\\b", opt);
    static const QRegularExpression loopRx("loopwhile|loopfor|looprange|spawn|event-|import|recv|timer");
    static const QRegularExpression readsRx("\\((get-|gpio-read|canget-)");
    if (!laterRx.match(request).hasMatch() || onceRx.match(request).hasMatch() || all.contains(loopRx) ||
            !code.contains(readsRx)) {
        return QList<LispCheck::Issue>();
    }
    return {{0, QObject::tr("The code runs once and ends, so it only sees the values at the start. Put what the "
                            "request asks for in a loop that runs all the time, with `(sleep 0.1)` at its end."),
             true}};
}

// Code that only calculates what it should print, or that prints a line in parts. all is the code with the rest of the
// file, and c is the program that it is from or empty.
static QList<LispCheck::Issue> printIssues(const QString &request, const QString &all, const QString &c)
{
    static const QRegularExpression partRx("\\bprintf\\s*\\(\\s*\"(?:[^\"\\\\]|\\\\.)*?(?<!\\\\n)\"\\s*[,)]");
    static const QRegularExpression printfRx("\\bprintf\\s*\\(");
    if (c.count(printfRx) > 1 && c.contains(partRx)) {
        return {{0, QObject::tr("`print` always ends the line, so a line can not be printed in parts. Print all of the line at "
                                "once. When a part is not always there, use an `if` with one print for each of the two "
                                "lines."), true}};
    }
    static const auto opt = QRegularExpression::CaseInsensitiveOption;
    static const QRegularExpression printRx("\\bprints?\\b", opt);
    static const QRegularExpression withoutRx("\\b(instead of|rather than|without|not|no|don'?t|never|remove|stop)\\b"
                                              "[^,.;]*\\bprint", opt);
    static const QRegularExpression printsRx("\\((print|puts|log-|plot-|send-data)");
    if (!request.contains(printRx) || request.contains(withoutRx) || all.contains(printsRx)) {
        return QList<LispCheck::Issue>();
    }
    return {{0, QObject::tr("The request asks to print something, and the code prints nothing. Use `(print x)`."), true}};
}

// A change per second that is made in each round of the loop, and a time that counts from the start of the script when
// the request is about the time after something that happens later
static QList<LispCheck::Issue> timeIssues(const QString &request, const QString &platform, const QString &code)
{
    QList<LispCheck::Issue> res;
    static const QRegularExpression valueRx("\\((?:def|define|var|setq) (\\S+) -?(\\d+(?:\\.\\d+)?)\\)");
    auto is = [&](const QString &text, double value) {
        bool ok = false;
        const double number = text.toDouble(&ok);
        if (ok) {
            return qFuzzyCompare(number, value);
        }
        for (auto it = valueRx.globalMatch(code); it.hasNext();) {
            const auto m = it.next();
            if (m.captured(1) == text && qFuzzyCompare(m.captured(2).toDouble(), value)) {
                // Not what is changed itself, which can have the same number as its limit
                return !code.contains("(setq " + text + " (+ " + text) &&
                        !code.contains("(setq " + text + " (- " + text);
            }
        }
        return false;
    };

    // The new value of something, or what it is compared with
    static const QRegularExpression stepRx("\\((?:setq \\S+|[<>]=? \\S+) \\([+-] \\S+ ([^\\s()]+)\\)");
    static const QRegularExpression sleepRx("\\(sleep ([^\\s()]+)\\)");
    const QString round = sleepRx.match(code).captured(1);
    for (const auto &r: LispAiPrompt::rates(request)) {
        for (auto it = stepRx.globalMatch(code); it.hasNext() && res.isEmpty() && !is(round, 1.0);) {
            const auto m = it.next();
            // An integer is for counting
            if (is(m.captured(1), r.second) && m.captured(1) != "1") {
                const int line = int(code.left(m.capturedStart()).count('\n')) + 1;
                res.append({line, QObject::tr("Line %1: the value changes by %2 in each round of the loop, which runs "
                                              "many times per second. For \"%3\" it has to change by %2 times the "
                                              "seconds of one round, which are those in `(sleep %4)`.")
                            .arg(line).arg(r.second).arg(r.first, round), true});
            }
        }
    }

    // The milliseconds of the request as ticks, which are a tenth of that long on a motor controller, or as microseconds
    static const QRegularExpression ticksRx("\\([<>]=? (?:\\(- (?:\\(to-\\w+ )?\\(systime\\)\\)? [^\\s()]+\\)|[a-z][^\\s()]*) "
                                            "([^\\s()]+)\\)");
    static const QRegularExpression msRx("\\b(\\d+) ?(ms|milliseconds?)\\b");
    const bool onlyTicks = platform != "Express" && code.contains("(systime)") && !code.contains("(secs-since ");
    for (auto it = msRx.globalMatch(onlyTicks ? request : QString()); it.hasNext();) {
        const double ms = it.next().captured(1).toDouble();
        for (auto im = ticksRx.globalMatch(code); im.hasNext() && res.isEmpty();) {
            const auto m = im.next();
            if (is(m.captured(1), ms) || is(m.captured(1), ms * 1000.0)) {
                const int line = int(code.left(m.capturedStart()).count('\n')) + 1;
                res.append({line, QObject::tr("Line %1: the difference of two times from `(systime)` is not in "
                                              "milliseconds. Use `(secs-since start)`, which is in seconds, and compare "
                                              "it with %2.").arg(line).arg(ms / 1000.0), true});
            }
        }
    }

    static const QRegularExpression startRx("\\((?:def|define|var) (\\S+) (?:\\(to-[\\w-]+ )?\\(systime\\)");
    static const QRegularExpression loopRx("\\(loopwhile\\S* (?:\\d+ )?(\\S+)");
    const auto m = startRx.match(code);
    // In a function for what happens a loop that ends comes next, and in the loop of the script it is set each time
    const bool once = m.hasMatch() && !code.contains("(setq " + m.captured(1) + " ") &&
            !code.left(m.capturedStart()).contains("(loopwhile") &&
            loopRx.match(code, m.capturedEnd()).captured(1) == "t";
    static const QRegularExpression buttonRx("\\b(button|switch|pressed|held)\\b", QRegularExpression::CaseInsensitiveOption);
    if (once && !LispAiPrompt::timesEvent(request) && request.contains(buttonRx) && code.contains("(gpio-read") &&
            code.contains("(secs-since " + m.captured(1) + ")")) {
        static const QRegularExpression readRx("\\(gpio-read \\S+\\)");
        res.append({0, QObject::tr("The time counts from the start of the script, as `%1` is only set there. Set it again as "
                                   "long as the button is not pressed, so that the time starts when it is. For a button to "
                                   "ground that is `(if (= %2 1) (setq %1 (systime)))` in the loop.")
                    .arg(m.captured(1), readRx.match(code).captured(0)), true});
    } else if (once && LispAiPrompt::timesEvent(request)) {
        res.append({0, QObject::tr("The time counts from the start of the script, as `%1` is only set there. Set `%1` "
                                   "to `(systime)` again in each round of the loop as long as what the request waits "
                                   "for has not happened, which is while the speed from `(get-speed)` is below 0.1 for "
                                   "a start from standstill.").arg(m.captured(1)), true});
    }

    // Turned around, so that it is set all the time while it moves. That is right for the time after a stop.
    static const QRegularExpression movingRx("\\(if \\(> (?:\\(abs )?\\(get-(?:speed|rpm)\\)\\)? [\\d.]+\\) "
                                             "\\(setq (\\S+) \\(systime\\)\\)\\)");
    static const QRegularExpression stopRx("\\bstop", QRegularExpression::CaseInsensitiveOption);
    const auto moving = movingRx.match(code);
    if (LispAiPrompt::timesEvent(request) && moving.hasMatch() && !request.contains(stopRx)) {
        res.append({0, QObject::tr("`%1` is set to the time now in each round while the motor turns, so the time since "
                                   "then is always 0. Set it while the speed from `(get-speed)` is below 0.1, and not "
                                   "above it.").arg(moving.captured(1)), true});
    }
    return res;
}

// A current in A that goes to set-current-rel can become the maximum current, and so can a speed that goes to a command
// for the current. What is in the file already is fine.
static QList<LispCheck::Issue> commandIssues(const QString &request, const QString &platform, const QString &code,
                                             const QString &file)
{
    static const auto opt = QRegularExpression::CaseInsensitiveOption;
    static const QRegularExpression currentRx("%|\\b(percent|relative|current|duty)\\b", opt);
    static const QRegularExpression amountRx("\\brelative\\b|\\bcurrent\\b[^.]*\\d ?(a|amps?|%|percent)(?!\\w)|"
                                             "\\d ?(a|amps?|%|percent)(?!\\w)[^.]*\\bcurrent\\b", opt);
    static const QRegularExpression relativeRx("\\(set-(current|brake)-rel\\s+(?!0(\\.0*)?[\\s)])");
    static const QRegularExpression notSpeedRx("\\((can)?set-current(-rel)?\\s+(?!0(\\.0*)?[\\s)])|\\(get-rpm-set\\s");
    static const QRegularExpression speedRx("\\((can)?set-rpm\\s");
    static const QRegularExpression ownRx("\\(set-(current|brake|duty|rpm|handbrake)(-rel)?\\s+(?!0(\\.0*)?[\\s)])");
    static const QRegularExpression ownAnyRx("\\(set-(current|brake|duty|rpm|handbrake)(-rel)?\\s");
    const QString otherId = LispAiPrompt::otherMotor(request, platform);
    auto isNew = [&](const QRegularExpression &rx) { return code.contains(rx) && !file.contains(rx); };

    QString issue;
    if (!otherId.isEmpty() && !(code + file).contains("(canset-") && code.contains(ownRx)) {
        issue = QObject::tr("The code has no command for the motor on CAN ID %1. Commands for that motor have the CAN "
                            "ID first, as in `(canset-current %1 x)`, `(canset-duty %1 x)` and `(canset-brake %1 x)`, "
                            "while `(set-current x)` and the others drive the motor of the controller that the code "
                            "runs on.").arg(otherId);
    } else if (LispAiPrompt::onlySends(request) && isNew(ownAnyRx)) {
        issue = QObject::tr("The request only sends values, and the code also gives commands to the motor. Leave them out, and "
                            "send in every round of the loop.");
    } else if (LispAiPrompt::limitsAmps(request, platform) && code.contains(ownRx) && !code.contains("(conf-set")) {
        issue = QObject::tr("The request limits the current of the motor, and the code drives the motor by itself, also when "
                            "nobody uses the throttle. `(conf-set 'l-current-max x)` sets the limit to x A, and the "
                            "throttle works as before, so do not send commands to the motor.");
    } else if (LispAiPrompt::namesAmps(request) && !(code + file).contains("l-current-m") && isNew(relativeRx)) {
        issue = QObject::tr("The request has the current in A, which `(set-current x)` takes with x as the number of A, "
                            "and `(set-brake x)` for braking. `(set-current-rel x)` and `(set-brake-rel x)` take a part "
                            "of the maximum current in the settings of the motor, which can be another one than that of "
                            "the request, so do not use them here.");
    } else if (LispAiPrompt::setsDuty(request) && !request.contains(amountRx) && isNew(relativeRx) &&
               !code.contains("set-duty")) {
        issue = QObject::tr("The request sets the duty cycle of the motor, which is `(set-duty x)` with x from -1.0 to 1.0. "
                            "`(set-current-rel x)` sets a current instead.");
    } else if (LispAiPrompt::setsRpm(request, platform) && !request.contains(currentRx) && isNew(notSpeedRx) &&
               !code.contains(speedRx)) {
        issue = QObject::tr("The request has the speed of the motor, which `(set-rpm x)` takes with x in ERPM, and "
                            "`(canset-rpm id x)` for another controller. Commands for the current and `get-rpm-set` do "
                            "not set it.");
    }
    static const QRegularExpression wordRx("\\b((two|2) bytes|u?int16|16[- ]?bits?)\\b", opt);
    static const QRegularExpression setsWordRx("\\(bufset-[ui]16 ");
    static const QRegularExpression setsFloatRx("\\(bufset-f32 ");
    if (issue.isEmpty() && request.contains(wordRx) && isNew(setsFloatRx) && !code.contains(setsWordRx)) {
        issue = QObject::tr("`bufset-f32` writes a float with 32 bits. The request has a whole number in two bytes, which is "
                            "`(bufset-i16 buf pos (to-i x))`, or `bufset-u16` for one that is never negative.");
    }
    return issue.isEmpty() ? QList<LispCheck::Issue>() : QList<LispCheck::Issue>({{0, issue, true}});
}

// The problems of the code of an answer, with the lines as they are in that code
QList<LispCheck::Issue> LispAiConversation::checkCode(const QString &code)
{
    const QString context = contextOf(code);
    const auto requestIssues = (mPlatform == "Express" ? pwmPinIssues(mRequest, code) :
            outputIssues(LispAiPrompt::outputs(mRequest, mRequest + " " + mTarget + " " + mEdit.file, mPlatform),
                         code + (mInFile ? mEdit.file : QString())) +
            commandIssues(mRequest, mPlatform, code, mEdit.file) +
            pinNameIssues(mRequest, code + mEdit.file + context)) +
            inputIssues(code, code + mEdit.file, context) + onceIssues(mRequest, code, code + mEdit.file) +
            timeIssues(mRequest, mPlatform, code) + printIssues(mRequest, code + mEdit.file + context, mAnswer.c);
    if (!mInFile) {
        return LispCheck::check(code, context, mPlatform, mFirmware) + requestIssues;
    }

    auto parts = mEdit.parts(code, &mAnswer.where);
    mAnswer.file = mEdit.applied(parts);
    mAnswer.without = mEdit.without;
    if (mAnswer.file == mEdit.file) {
        mAnswer.where = tr("nothing to do, the file has this code already");
    }
    auto issues = LispCheck::check(mAnswer.file, context, mPlatform, mFirmware);
    if (LispCheck::isSyntaxError(issues)) {
        auto own = LispCheck::check(code, context, mPlatform, mFirmware);
        if (LispCheck::isSyntaxError(own)) {
            return own;
        }
    }

    const QStringList lines = mAnswer.file.split('\n');
    QList<LispCheck::Issue> res = requestIssues;
    for (const auto &name: mEdit.changedGlobals(parts)) {
        res.append({0, tr("`%1` is a global that the rest of the file uses with another value. Leave it as it is and use a "
                          "new name or the number itself in the selected code.").arg(name), true});
    }
    // What a new version of code in the file no longer does, which is seldom meant when the request does not say so.
    // Asked once, as it can be what the request needs.
    static const QRegularExpression commandRx("^(set-|canset-|can-send|canmsg-send|gpio-write|pwm-set|eeprom-store|"
                                              "uart-write|conf-set|foc-beep|foc-play|send-data|plot-send|rgbled-|"
                                              "esp-now-send|app-)");
    static const QRegularExpression removesRx("\\b(instead|replac\\w*|remov\\w*|without|no longer|not|never|stop\\w*|"
                                              "delet\\w*|drop|only|rewrit\\w*|simpl\\w*|disabl\\w*|off)\\b|n't",
                                              QRegularExpression::CaseInsensitiveOption);
    // How often code calls a function, without the comments
    auto calls = [](QString text, const QString &name) {
        static const QRegularExpression comments(";[^\n]*");
        return text.remove(comments).count(QRegularExpression("\\(\\s*" + QRegularExpression::escape(name) + "(?![\\w-])"));
    };
    QString replaced;
    for (const auto &p: parts) {
        replaced += mEdit.file.mid(p.from, p.to - p.from) + "\n";
    }
    // An output that the new code switches with a function that only the controller has, such as hw-set-out on the
    // VESC Minim, is moved there and not lost
    static const QRegularExpression outputRx("^(gpio-write|set-aux|pwm-set)");
    bool movedOutput = false;
    for (const auto &name: LispIndex::symbols(code)) {
        auto f = LispIndex::instance().function(name);
        if (f && !f->hardware.isEmpty() && calls(code, name) > 0 && calls(replaced, name) == 0) {
            movedOutput = true;
        }
    }
    QStringList lost;
    for (const auto &name: LispIndex::symbols(replaced)) {
        if (name.contains(commandRx) && !mRequest.contains(name) && !mEdit.without.contains(name) &&
                LispIndex::instance().function(name) &&
                !(movedOutput && name.contains(outputRx))) {
            const int before = calls(replaced, name);
            const int now = calls(code, name);
            if (now == 0) {
                lost.append(tr("calls `%1`, and the new code does not").arg(name));
            } else if (now < before) {
                lost.append(tr("calls `%1` %2 times, and the new code only %3").arg(name).arg(before)
                            .arg(now == 1 ? tr("once") : tr("%1 times").arg(now)));
            }
        }
    }
    static const QRegularExpression countedRx("\\((looprange|loopfor|loopforeach) ");
    static const QRegularExpression endlessRx("\\(loopwhile t\\b");
    static const QRegularExpression foreverRx("\\b(all the time|(for ?)?ever|endless\\w*|keep\\w*|repeat\\w*|continu\\w*|"
                                              "loop\\w*|always|while|every|each|per)\\b", QRegularExpression::CaseInsensitiveOption);
    const bool endless = replaced.contains(countedRx) && !replaced.contains(endlessRx) && code.contains(endlessRx) &&
            !mRequest.contains(foreverRx);
    if (endless) {
        lost.append(tr("has a loop that ends, and the new one runs for ever"));
    }
    if (!lost.isEmpty() && !mFixesFile && (endless || !removesRx.match(mRequest).hasMatch())) {
        if (mLostAttempt < 0) {
            mLostAttempt = mFixAttempt;
        }
        res.append({0, tr("The code that this replaces %1. Keep all that the request does not ask to change.")
                    .arg(lost.join(tr(". It also "))), mLostAttempt == mFixAttempt});
    }

    for (const auto &name: mEdit.without) {
        // One of several calls can be what the request is about
        const auto f = LispIndex::instance().function(name, mPlatform);
        const int now = calls(mAnswer.file, name);
        if (now > 0 && (now >= calls(mEdit.file, name) || (f && !LispIndex::isAvailable(*f, mPlatform, QString())))) {
            res.append({0, tr("The file still calls `%1`, which it has to do without now. Give the complete new version "
                              "of the function or loop that calls it, without that call.").arg(name), true});
        }
    }

    // A question can be answered with the code as it is, and something that is only told can fit to it already
    static const QRegularExpression question("^\\s*(why|what|how|where|which|explain)\\b|\\bwhy\\b[^.]*\\?\\s*$|"
                                             "^\\s*(does|do|did|is|are|was|were|when|should|will|can|could)\\b"
                                             "(?! (you|we|i|not)\\b)[^?]*\\?\\s*$",
                                             QRegularExpression::CaseInsensitiveOption);
    if (mAnswer.file == mEdit.file && !question.match(mRequest).hasMatch() && !LispAiPrompt::onlyTells(mRequest)) {
        res.append({0, tr("This is the code that the file has already, without a change. Write the code that does this: "
                          "%1").arg(mRequest), true});
    }
    for (auto i: issues) {
        const bool old = mOldProblems.contains(problemKey(i.text));
        // What the file had already is not from the model, except for a name that LispBM does not have and that is in
        // the new code again, which then does not run either
        if (old && !mFixesFile && !i.text.endsWith(" instead.")) {
            continue;
        }
        if (mEdit.isInLoop() && (i.text.contains("this endless loop is inside") || i.text.contains("starts a new thread"))) {
            i.text = QString("Line %1: %2 is already inside a loop that runs all the time. Leave out the loop and the "
                             "sleep, and write only the expression that goes there, such as (if condition a b).")
                    .arg(i.line).arg(mEdit.hasSelection() ? "the selected code" : "the marked place");
        }

        bool found = i.line <= 0;
        int moved = 0;
        for (const auto &p: parts) {
            int first = mEdit.file.left(p.from).count('\n') + 1 + moved;
            int num = p.text.count('\n');
            if (!found && i.line >= first && i.line <= first + num) {
                int line = qMax(1, i.line - first + p.codeLine);
                i.text.replace(QString("Line %1").arg(i.line), QString("Line %1").arg(line));
                i.line = line;
                found = true;
            }
            moved += num - int(mEdit.file.mid(p.from, p.to - p.from).count('\n'));
        }
        if (!found && old) {
            continue;
        }
        // The new code is outside of the function that has the variable
        static const QRegularExpression localRx("`(\\S+)` is a local variable of line "
                                                "(\\d+), which does not exist here\\.");
        const auto local = localRx.match(i.text);
        if (found && local.hasMatch()) {
            static const QRegularExpression functionRx("^\\(def(?:un|unret|ine)?\\s+\\(?([^\\s()]+)");
            int num = local.captured(2).toInt() - 1;
            while (num > 0 && !lines.value(num).contains(functionRx)) {
                num--;
            }
            const QString name = functionRx.match(lines.value(num)).captured(1);
            if (!name.isEmpty()) {
                i.text = tr("Line %1: `%2` only exists inside of `%3`. To change what `%3` does, give the complete new "
                            "version of `%3`.").arg(i.line).arg(local.captured(1), name);
                i.error = true;
            }
        }
        if (!found) {
            i.text.replace(QString("Line %1:").arg(i.line), tr("In the rest of the file, at `%1`:")
                           .arg(lines.value(i.line - 1).trimmed().left(60)));
            i.line = 0;
        }
        res.append(i);
    }
    return res;
}

void LispAiConversation::stop()
{
    // The messages stay requests with their answers, as the next request follows them
    if (mClient->isBusy() && !mMessages.isEmpty()) {
        // Without the request that got no answer, which can be sent again
        mMessages.removeLast();
        if (mMessages.size() <= 1) {
            mMessages = QJsonArray();
        }
    } else if (mTrialOf == AnswerTrial || mTrialWaits) {
        // The answer is shown already, and only its trial run is missing
        mMessages.append(QJsonObject({{"role", "assistant"}, {"content", mAnswer.text}}));
    }

    mClient->abort();
    stopTrial();
    if (mTrialOf == FileTrial) {
        // What is wrong with the file is not known then
        mTriedFile.clear();
    }
    mTrialOf = NoTrial;
    mTrialWaits = false;
    mSend = nullptr;
    mInC = false;
    mAsksC = false;
}

void LispAiConversation::clear()
{
    stop();
    mAgain = nullptr;
    mMessages = QJsonArray();
    mTask = LispAiTask();
    mTaskId.clear();
    mEdit = LispAiEdit();
}

void LispAiConversation::clientFinished(const QString &reply, const QString &error)
{
    QString text = reply;
    bool bad = !error.isEmpty();
    if (mAsksC && !bad) {
        // The answer in LispBM shows what the function needs. One that reads a value of the device or works with
        // lists or text stays as it is, as the model would write C that only looks like it. So does a helper
        // function that the model took from its examples, which is right as it is.
        mAsksC = false;
        const QString code = LispAiFix::fixBrackets(LispAiFix::extractCode(LispAiFix::withCodeBlock(reply)));
        if (LispAiFix::onlyCalculates(code, mRequest) && !LispAiPrompt::isHelper(code, mRequest)) {
            mInC = true;
            mLispReply = reply;
            // In C it is the same function, with the parameters of the request or else of this answer
            mCName = LispAiFix::requestedFunction(mRequest, code, &mCParams);
            mCMessages = QJsonArray({QJsonObject({{"role", "system"}, {"content", LispAiPrompt::cSystemPrompt()}}),
                                     QJsonObject({{"role", "user"}, {"content", LispAiPrompt::cMessage(mRequest, mCName, mCParams)}})});
            emit status(tr("Writing the function in C too..."));
            mClient->chat(mCMessages, -1.0, 0.0);
            return;
        }
    } else if (mInC) {
        QString reason;
        const QString lisp = bad ? QString() : LispAiFix::translateC(reply, mCName, mCParams, &reason);
        if (lisp.isEmpty() && mCAttempt < 1 && !bad) {
            mCAttempt++;
            mCMessages.append(QJsonObject({{"role", "assistant"}, {"content", reply}}));
            mCMessages.append(QJsonObject({{"role", "user"}, {"content", "VESC Tool cannot translate this C code to "
                                           "LispBM. " + reason + "\n\nGive the complete code again without that."}}));
            mClient->chat(mCMessages, -1.0, 0.0);
            return;
        }
        // Without a translation the answer in LispBM is the answer, as without this step
        mInC = false;
        bad = false;
        mFromC = !lisp.isEmpty();
        text = mFromC ? "```lisp\n" + lisp + "```" : mLispReply;
        if (mFromC) {
            // In place of the answer that shows
            emit discarded();
            emit token(text);
        }
    }
    mAsksC = false;

    if (mCProgram && bad && mClient->cutOff()) {
        // A program in C that the model did not end
        askInLisp("The answer was cut off");
        return;
    }
    if (mCProgram && !bad && mFixAttempt == 0 && !reply.contains("```") && !reply.contains("main(")) {
        // An answer without code, as to a question, is shown as it is. What follows is asked as if the request
        // had been answered in LispBM.
        mCProgram = false;
        mMessages = QJsonArray({QJsonObject({{"role", "system"}, {"content", LispAiPrompt::systemPrompt()}}),
                                QJsonObject({{"role", "user"}, {"content", mLispUser}})});
    }
    if (mCProgram && !bad) {
        // The model goes on with its code in C, and its translation is what is checked, tried and shown
        QString reason;
        const QString lisp = LispAiFix::translateCProgram(reply, &reason);
        mCReply = reply;
        if (lisp.isEmpty() && mFixAttempt < maxFixAttempts()) {
            mFixAttempt++;
            mMessages.append(QJsonObject({{"role", "assistant"}, {"content", reply}}));
            mMessages.append(QJsonObject({{"role", "user"}, {"content", "VESC Tool cannot translate this C code to "
                                          "LispBM. " + reason + "\n\nGive the complete code again without that."}}));
            emit discarded();
            emit status(tr("The C code could not be translated, asking again..."));
            mClient->chat(mMessages, -1.0, 0.0);
            return;
        }
        if (lisp.isEmpty()) {
            askInLisp(reason);
            return;
        }
        mFromC = true;
        // What the model says before its code stays, with the names as LispBM has them, unless it is about the C
        static const QRegularExpression aboutCRx("\\b(main|s?n?printf|u?int\\d+_t|lbm_value|in C|C code)\\b");
        static const QRegularExpression nameRx("\\b[a-z][a-z0-9]*(?:_[a-z0-9]+)+\\b");
        QString said = reply.contains("```") ? reply.section("```", 0, 0).trimmed() : QString();
        if (said.contains(aboutCRx)) {
            said.clear();
        }
        auto names = nameRx.globalMatch(said);
        while (names.hasNext()) {
            const auto m = names.next();
            said.replace(m.capturedStart(), m.capturedLength(), m.captured().replace('_', '-'));
        }
        text = (said.isEmpty() ? QString() : said + "\n\n") + "```lisp\n" + lisp + "```";
        emit discarded();
        emit token(text);
    }

    if (bad) {
        if (text.isEmpty() && !mMessages.isEmpty()) {
            // The request can be sent again
            mMessages.removeLast();
            if (mMessages.size() <= 1) {
                clear();
            }
        } else {
            mMessages.append(QJsonObject({{"role", "assistant"}, {"content", text}}));
        }
        emit failed(text, error);
        return;
    }

    mAnswer = Answer();
    mAnswer.text = mTask.writesCode ? LispAiFix::withCodeBlock(text) : text;
    QString raw;
    mAnswer.code = LispAiFix::extractCode(mAnswer.text, &raw);
    mAnswer.attempt = mFixAttempt;
    mAnswer.reviewed = mReviewed;
    mAnswer.fromC = mFromC;
    mAnswer.replaced = mFromC ? mLispReply : QString();
    mAnswer.c = mCProgram ? mCReply : QString();
    mFromC = false;
    mTried = false;
    mAnswer.issues = mReview;

    if (!mAnswer.code.isEmpty() && mTask.writesCode) {
        auto &a = mAnswer;
        auto setCode = [&](const QString &code) {
            a.text.replace(raw, code);
            a.code = raw = code;
            a.issues = checkCode(code);
        };
        auto syntaxError = [&]() {
            return LispCheck::isSyntaxError(a.issues);
        };

        setCode(a.code);
        QList<LispCheck::Issue> notes;
        if (a.fromC) {
            notes.append({0, mCProgram ? tr("The model wrote this program in C, and VESC Tool translated it to "
                                            "LispBM.") :
                                         tr("The model wrote this function in C, and VESC Tool translated it to "
                                            "LispBM."), false});
        }
        if (mNamed && mPlatform == "Express") {
            notes.append({0, tr("No device is connected. Going by the request, the code is for VESC Express (ESP32)."),
                          false});
        }
        // A name in capitals that the C code does not define became a symbol. One that the documentation and the
        // examples do not have is made up, as a font is that was not imported.
        const QString made = a.fromC && mCProgram ? LispAiFix::madeUpSymbols(a.code) : QString();
        if (!made.isEmpty()) {
            notes.append({0, made, true});
        }
        if (syntaxError()) {
            QString fixed = LispAiFix::fixBrackets(a.code);
            if (!fixed.isEmpty() && fixed != a.code) {
                setCode(fixed);
                notes.append({0, tr("Some brackets did not match and were corrected from the indentation, so check "
                                    "that the parts of the code are where they should be."), false});
            }
        }

        // A function without arguments still has the list for them, which small models leave out before a block
        static const QRegularExpression noArgsRx("\\(defun\\s+([^\\s(){}]+)\\s*\\{");
        if (a.code.contains(noArgsRx)) {
            setCode(QString(a.code).replace(noArgsRx, "(defun \\1 () {"));
        }

        bool sleeps = false;
        QString fixed = LispAiFix::fixBodies(a.code, &sleeps);
        if (fixed != a.code && !syntaxError()) {
            setCode(fixed);
            if (sleeps) {
                notes.append({0, tr("The `sleep` after `recv` was removed, as `recv` waits for the next event by itself and "
                                    "events would be handled late with it."), false});
            }
        }

        QStringList renamed;
        fixed = syntaxError() ? a.code : LispAiFix::fixNames(a.code, mPlatform, mFirmware, &renamed);
        if (fixed != a.code) {
            setCode(fixed);
            notes.append({0, tr("`%1` cannot be the name of a variable in LispBM, as it has that itself. It got a 2 at "
                                "its end.").arg(renamed.join("`, `")), false});
        }

        // An import as the value of a definition, which small models write for a font: import defines the name itself
        static const QRegularExpression importRx(
                    "\\(def\\s+([^\\s()]+)\\s+(?:\\(import\\s+(\"[^\"]+\")(?:\\s+'[^\\s()]+)?\\s*\\)|"
                    "(\"pkg(?:::[\\w-]+)?@[^\"]+\"))\\s*\\)");
        fixed = a.code;
        fixed.replace(importRx, "(import \\2\\3 '\\1)");
        if (fixed != a.code && !syntaxError()) {
            setCode(fixed);
            notes.append({0, tr("An import was written as the value of a definition, and was changed to the form of "
                                "`import`, which takes the file and the name to define."), false});
        }

        // A library among the packages that the code uses without the lines that import it, which small models leave
        // out. Only for a whole program, as their place in a file is its start.
        const QString imports = mInFile || syntaxError() ? QString() : LispIndex::instance().libraryImports(a.code);
        if (!imports.isEmpty()) {
            setCode(imports + "\n" + a.code);
            notes.append({0, tr("The lines that import the library were added, as the code uses its functions."), false});
        }
        fixed = mInFile || syntaxError() ? a.code : LispAiFix::fixImports(a.code);
        if (fixed != a.code) {
            setCode(fixed);
            notes.append({0, tr("The lines that import the library were moved to the start, as the code used its "
                                "functions before them."), false});
        }

        fixed = mInFile || syntaxError() ? a.code : LispAiFix::fixDash(a.code, mDash);
        if (fixed != a.code) {
            setCode(fixed);
            notes.append({0, tr("The code that starts the display or reads its buttons was added."), false});
        }

        // The library of the 39-pin connector has to be started too, which small models leave out even when told
        if (!mInFile && !syntaxError() && LispIndex::instance().libraryInit(a.code, QString()) == "io-init") {
            static const QRegularExpression loadRx("\\(import\\s+\"[^\"]*/lib_io_39p/[^\"]*\"\\s+'([^\\s()]+)\\s*\\)\\s*"
                                                   "\\(read-eval-program\\s+\\1\\s*\\)");
            const auto load = loadRx.match(a.code);
            if (load.hasMatch()) {
                setCode(QString(a.code).insert(load.capturedEnd(), "\n\n(io-init 2)"));
                notes.append({0, tr("`(io-init 2)` was added, which starts the library. 2 is the CAN ID of the Express that "
                                    "is built into the controller, so change it if yours is different."), false});
            }
        }

        // A program in a main, as in C, does nothing without its call. Not for a file, as that can call it.
        static const QRegularExpression mainRx("\\(defun\\s+main\\s*\\(\\s*\\)");
        const QString notMain = QString(a.code).remove(mainRx);
        if (mEdit.isEmpty() && !syntaxError() && notMain != a.code && !LispIndex::symbols(notMain).contains("main")) {
            setCode(a.code.trimmed() + "\n\n(main)");
            notes.append({0, tr("`(main)` was added, as the function was defined but not called."), false});
        }

        QStringList added;
        QString shown;
        for (const auto &m: std::as_const(mMessages)) {
            shown += m.toObject().value("role").toString() == "user" ? m.toObject().value("content").toString() : QString();
        }
        fixed = syntaxError() ? a.code : LispAiFix::fixCalls(a.code, contextOf(a.code) + "\n" +
                                                               (mInFile ? mEdit.file : QString()), &added, shown);
        if (fixed != a.code) {
            setCode(fixed);
            if (!added.isEmpty()) {
                notes.append({0, tr("LispBM has no `%1`, so a function for it was added.").arg(added.join("`, `")), false});
            }
        }

        // A long name with one letter wrong, such as disp-load-ss1306, when only one function is that close to it
        static const QRegularExpression unknownRx("`([^`]+)` is not a LispBM or VESC function and it is not defined");
        fixed = a.code;
        QStringList spelled;
        for (const auto &i: std::as_const(a.issues)) {
            const QString name = unknownRx.match(i.text).captured(1);
            const QString close = name.size() < 8 || syntaxError() ? QString() :
                                      LispIndex::instance().oneLetterFrom(name, mPlatform, mFirmware);
            if (!close.isEmpty() && !spelled.contains(close)) {
                fixed.replace(QRegularExpression("\\(" + QRegularExpression::escape(name) + "(?=[\\s)])"), "(" + close);
                spelled.append(close);
            }
        }
        if (fixed != a.code) {
            setCode(fixed);
            notes.append({0, tr("The name of a function was one letter off, and was changed to `%1`.")
                          .arg(spelled.join("`, `")), false});
        }

        // An endless loop at the top level would stop the rest of the file from running
        fixed = mInFile && !syntaxError() ? mEdit.withThreads(a.code) : a.code;
        if (fixed != a.code) {
            setCode(fixed);
            notes.append({0, tr("The loop runs in a thread of its own, so that the rest of the file runs too."), false});
        }
        a.issues += notes;

        if (!LispCheck::hasErrors(a.issues) && canTry(runCode())) {
            emit status(mDash.isEmpty() ? tr("Trial run in the simulation...") : tr("Trial run on the simulated display..."));
            mTried = true;
            startTrial();
            return;
        }
    }

    finishAnswer();
}

// The request again in LispBM, when the program in C could not be translated or still has errors after the repairs.
// It starts over without the C, which the model would otherwise keep repairing.
void LispAiConversation::askInLisp(const QString &why)
{
    LlmLog::add("inLisp", {{"why", why}});
    mCProgram = false;
    mCFailed = true;
    mTriedLisp = true;
    mFixAttempt = 0;
    mLostAttempt = -1;
    mFailedCode.clear();
    mMessages = QJsonArray({QJsonObject({{"role", "system"}, {"content", LispAiPrompt::systemPrompt()}}),
                            QJsonObject({{"role", "user"}, {"content", mLispUser}})});
    emit discarded();
    emit status(tr("The program in C did not work, asking for it in LispBM..."));
    mClient->chat(mMessages, -1.0, 0.0);
}

void LispAiConversation::finishAnswer()
{
    mMessages.append(QJsonObject({{"role", "assistant"}, {"content", mCProgram ? mCReply : mAnswer.text}}));

    // Another object, as the receiver can start the next answer
    Answer a = mAnswer;
    if (LispCheck::hasErrors(a.issues) && mTask.writesCode && mFixAttempt < maxFixAttempts()) {
        mFixAttempt++;
        a.fixing = true;
        a.attempt = mFixAttempt;
        emit answered(a);
        QString request = LispAiFix::repairRequest(a.issues);
        if (mCProgram) {
            request = LispAiFix::inCTerms(request.replace("```lisp", "```c").replace(
                                                "I checked your code with the LispBM compiler",
                                                "I translated your code to LispBM, ran it and checked it with the "
                                                "LispBM compiler"));
        }
        // The same code again means that the model is stuck, so let it vary more
        bool stuck = mFixAttempt > 1 && a.code.simplified() == mFailedCode.simplified();
        if (stuck) {
            request += " This is the same code as before the last fix, so solve it in a different and simpler way.";
        }
        mFailedCode = a.code;
        mMessages.append(QJsonObject({{"role", "user"}, {"content", request}}));
        mClient->chat(mMessages, stuck ? 0.7 : -1.0);
        return;
    }

    if (mCProgram && mTask.writesCode && LispCheck::hasErrors(a.issues)) {
        a.fixing = true;
        emit answered(a);
        askInLisp("Errors after the repairs");
        return;
    }

    mLastInC = mCProgram;
    if (mCProgram) {
        // What follows is about the code in LispBM that the user has, so the conversation goes on as if it had
        // been in LispBM
        mCProgram = false;
        mMessages = QJsonArray({QJsonObject({{"role", "system"}, {"content", LispAiPrompt::systemPrompt()}}),
                                QJsonObject({{"role", "user"}, {"content", mLispUser}}),
                                QJsonObject({{"role", "assistant"}, {"content", a.text}})});
    }

    if (mTried) {
        // In place of that of the trial run
        emit status(tr("Done"));
    }
    emit answered(a);
}
