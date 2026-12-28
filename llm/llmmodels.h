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

#include <QHash>
#include <QWidget>

class LlmSpeed;
class QCheckBox;
class QGridLayout;
class QLabel;
class QLineEdit;
class QProgressBar;
class QPushButton;
class QRadioButton;
class QVBoxLayout;

// The page of the preferences for the language model of the Lisp Assistant and the help: downloads a model to this
// computer, or chooses between it and a server, and how it runs. A choice is used at once. A download goes on when the
// preferences are closed.
class LlmModels : public QWidget
{
    Q_OBJECT

public:
    explicit LlmModels(QWidget *parent = nullptr);

protected:
    void hideEvent(QHideEvent *event) override;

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
    QRadioButton *mNone;
    QRadioButton *mServer;
    // Below the models, what came of the last thing that was done
    QLabel *mStatus;

    // On the card of the server, while it is used
    QWidget *mServerSettings;
    QLineEdit *mUrl;
    QLineEdit *mName;
    QLineEdit *mKey;
    QPushButton *mShowKey;
    QCheckBox *mStart;
    QWidget *mStartSettings;
    QLineEdit *mProgram;
    QLineEdit *mFile;
    QLineEdit *mArguments;
    QWidget *mTest;

    // Only when a model can run on this computer
    LlmSpeed *mSpeed = nullptr;
    QCheckBox *mGpu;
    QPushButton *mSpeedButton;
    QLabel *mSpeedText;
    // Which model the text is about
    QString mSpeedModel;

    QVBoxLayout *addCard(QVBoxLayout *layout, QRadioButton *use, QLabel *badge, QPushButton *button, QLabel *info);
    QWidget *newServerSettings();
    QWidget *newRunSettings();
    void addSpeed(QGridLayout *rows);
    void storeServer();
    void refresh();
    void showStatus(const QString &text, bool isError);
    void clicked(const QString &id);
    void chooseFile();
    void showSpeed();
};

#endif // LLMMODELS_H
