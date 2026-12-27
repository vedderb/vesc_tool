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

#ifndef LLMMODELS_H
#define LLMMODELS_H

#include <QDialog>
#include <QHash>

class QRadioButton;
class QPushButton;
class QLabel;
class QProgressBar;
class QCheckBox;
class QVBoxLayout;
class QFrame;
class QLineEdit;
class QSpinBox;
class QDoubleSpinBox;
class QTabBar;
class QStackedWidget;
class LlmSpeed;

// All settings of the language model for the Lisp Assistant and the help: downloads a model to this computer, chooses
// between it and a server, how the model answers, and the log of what it is asked. A choice is used at once. A
// download goes on when the window is closed.
class LlmModels : public QDialog
{
    Q_OBJECT

public:
    explicit LlmModels(QWidget *parent = nullptr);
    // The window that is open already comes to the front
    static void open(QWidget *parent);
    // Asks for a file and writes the reports and questions of the help to it. Returns false when that failed, and
    // message is what to tell the user, or nothing when it was canceled.
    static bool exportHelp(QWidget *parent, QString *message);

protected:
    void keyPressEvent(QKeyEvent *event) override;

private:
    struct Row {
        QRadioButton *use;
        QPushButton *button;
        // Small capitals after the name: what it is used for, or how far the download is
        QLabel *badge;
        QLabel *info;
        // Under the text of the model, and only while it is downloaded
        QWidget *download;
        QProgressBar *bar;
        QLabel *progress;
    };

    QHash<QString, Row> mRows;
    QTabBar *mTabs;
    QStackedWidget *mPages;
    int mFitHeight = 0;
    QRadioButton *mServer;
    QLabel *mStatus;

    // On the card of the server, while it is used
    QWidget *mServerSettings;
    QLineEdit *mUrl;
    QLineEdit *mName;
    QLineEdit *mKey;
    QCheckBox *mStart;
    QWidget *mStartSettings;
    QLineEdit *mProgram;
    QLineEdit *mFile;
    QLineEdit *mArguments;
    QWidget *mTest;

    // On the page with the settings
    QCheckBox *mGpu;
    LlmSpeed *mSpeed;
    QPushButton *mSpeedButton;
    QLabel *mSpeedText;
    // Which model the text is about
    QString mSpeedModel;
    QDoubleSpinBox *mTemperature;
    QSpinBox *mMaxTokens;
    QSpinBox *mContext;
    QSpinBox *mFixes;
    QCheckBox *mNoThinking;
    QCheckBox *mCFunctions;
    QCheckBox *mSpelling;

    // On the page with the log
    QCheckBox *mLog;
    // The files with code questions, those with help questions, and all of them
    QLabel *mLogCodeText;
    QPushButton *mLogCodeExport;
    QPushButton *mLogCodeClear;
    QLabel *mLogHelpText;
    QPushButton *mLogHelpExport;
    QPushButton *mLogHelpClear;
    QLabel *mLogText;
    QPushButton *mLogExport;
    QPushButton *mLogClear;

    QVBoxLayout *addPage(const QString &name);
    QVBoxLayout *addCard(QVBoxLayout *layout, QRadioButton *use, QLabel *badge, QPushButton *button, QLabel *info);
    QWidget *serverSettings();
    QWidget *moreSettings();
    QWidget *logSettings();
    void save();
    void fit();
    void scrollTo(QWidget *widget);
    void showError(const QString &error);
    void update();
    void clicked(const QString &id);
    void chooseFile();
    void showSpeed();
    void showLog();
};

#endif // LLMMODELS_H
