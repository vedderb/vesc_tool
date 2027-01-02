/*
    Copyright 2016 - 2017 Benjamin Vedder	benjamin@vedder.se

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

#include "helpdialog.h"
#include "ui_helpdialog.h"
#include <QDebug>
#include <QMessageBox>
#include <QTextBlock>
#include "utility.h"
#include "helppanel.h"
#include "knowledgebase.h"
#include "vescinterface.h"

HelpDialog::HelpDialog(QString title, QString text, QWidget *parent) :
    QDialog(parent),
    ui(new Ui::HelpDialog)
{
    ui->setupUi(this);

    this->setWindowIcon(Utility::getIcon("icons/Help-96.png"));
    ui->label->setPixmap(Utility::getIcon("icons/Help-96.png"));

    setAttribute(Qt::WA_DeleteOnClose);
    setWindowTitle(title);
    ui->titleLabel->setText(title);

    if (text.trimmed().startsWith('#')) {
        ui->textEdit->setHtml(Utility::md2html(text));
    } else {
        ui->textEdit->setText(KnowledgeBase::drawings(text, 400, devicePixelRatioF()));
    }

    ui->textEdit->viewport()->setAutoFillBackground(false);
    ui->textEdit->document()->setDocumentMargin(0);
    setReadingSpacing(ui->textEdit);
}

HelpDialog::~HelpDialog()
{
    delete ui;
}

// Where the parameter is edited, such as App / ADC / General, as parameters of different apps have the same name
QString HelpDialog::paramLocation(ConfigParams *params, const QString &name)
{
    QStringList path;
    if (auto vesc = qobject_cast<VescInterface*>(params->parent())) {
        if (params == vesc->mcConfig()) {
            path << QObject::tr("Motor");
        } else if (params == vesc->appConfig()) {
            path << QObject::tr("App");
        }
    }

    for (const auto &group: params->getGrouping()) {
        for (const auto &subgroup: group.second) {
            if (subgroup.second.contains(name)) {
                return (path << group.first << subgroup.first).join(" / ");
            }
        }
    }
    return path.join(" / ");
}

void HelpDialog::showHelp(QWidget *parent, ConfigParams *params, QString name, bool modal)
{
    ConfigParam *param = params->getParam(name);

    if (param) {
        QString title = param->longName;
        // The name of a parameter, not of a help text, which is in a config that is not serialized
        if (!params->getSerializeOrder().isEmpty()) {
            QString muted = Utility::getAppHexColor("mutedText");
            title = QString("%1&nbsp;&nbsp;<span style=\"font-family:'Roboto Mono'; font-size:9pt; font-weight:400; color:%2\">%3</span>").
                    arg(param->longName.toHtmlEscaped(), muted, name.toHtmlEscaped());

            QString location = paramLocation(params, name);
            if (!location.isEmpty()) {
                title.prepend(QString("<span style=\"font-size:9pt; font-weight:400; color:%1\">%2</span><br>").
                              arg(muted, location.toHtmlEscaped()));
            }
        }

        if (HelpPanel *p = HelpPanel::find()) {
            p->showText(title, param->description, false, param->longName, paramLocation(params, name));
            return;
        }

        HelpDialog *h = new HelpDialog(param->longName,
                                       param->description,
                                       parent);
        h->ui->titleLabel->setText(title);
        if (modal) {
            h->exec();
        } else {
            h->show();
        }
    } else {
        QMessageBox::warning(parent,
                             tr("Show help"),
                             tr("Help text for %1 not found.").arg(name));
    }
}

void HelpDialog::showHelp(QWidget *parent, QString title, QString text)
{
    if (HelpPanel *p = HelpPanel::find()) {
        p->showText(title, text);
        return;
    }

    HelpDialog *h = new HelpDialog(title, text, parent);
    h->exec();
}

void HelpDialog::showFwChangelog(QWidget *parent)
{
    if (HelpPanel *p = HelpPanel::find()) {
        p->showPage(KnowledgeBase::changelogs() + "firmware.md");
    } else {
        showHelp(parent, "Firmware Changelog", Utility::fwChangeLog());
    }
}

void HelpDialog::showExpressChangelog(QWidget *parent)
{
    if (HelpPanel *p = HelpPanel::find()) {
        p->showPage(KnowledgeBase::changelogs() + "vesc-express.md");
    } else {
        showHelp(parent, "VESC Express Changelog", Utility::expressChangeLog());
    }
}

void HelpDialog::showVescToolChangelog(QWidget *parent)
{
    if (HelpPanel *p = HelpPanel::find()) {
        p->showPage(KnowledgeBase::changelogs() + "vesc-tool.md");
    } else {
        showHelp(parent, "VESC® Tool Changelog", Utility::vescToolChangeLog());
    }
}

void HelpDialog::showHelpMonospace(QWidget *parent, QString title, QString text)
{
    if (HelpPanel *p = HelpPanel::find()) {
        p->showText(title, text, true);
        return;
    }

    HelpDialog *h = new HelpDialog(title, text, parent);
    QFont font = QFont("DejaVu Sans Mono");
    h->setFont(font);
    h->exec();
}

// Translucent as the tables of the markdown help, so that they work in both themes. The text of a cell also gets
// the background of the cell, which is twice as dark then, so the text of a header goes in a transparent span.
QString HelpDialog::tableStyle()
{
    return "<style>"
           "table { border-collapse: collapse; margin-top: 8px; }"
           "th, td { border: 1px solid rgba(128, 128, 128, 0.5); padding: 4px 8px; }"
           "th { background-color: rgba(128, 128, 128, 0.2); text-align: left; }"
           "th span { background-color: transparent; }"
           "</style>";
}

// Spaces long rich text for reading: taller lines of text, a smaller gap than a full line for an empty line
// between sections, and list items close together
void HelpDialog::setReadingSpacing(QTextEdit *edit)
{
    // In one step, as the text is laid out again after each
    QTextCursor cursor(edit->document());
    cursor.beginEditBlock();
    for (QTextBlock b = edit->document()->begin();b.isValid();b = b.next()) {
        QTextBlockFormat f = b.blockFormat();
        if (b.text().isEmpty()) {
            f.setLineHeight(10, QTextBlockFormat::FixedHeight);
        } else if (b.text().trimmed() != QString(QChar::ObjectReplacementCharacter)) { // Not for a picture
            f.setLineHeight(112, QTextBlockFormat::ProportionalHeight);
        }
        if (b.textList()) {
            f.setTopMargin(2);
            f.setBottomMargin(2);
        }
        cursor.setPosition(b.position());
        cursor.setBlockFormat(f);
    }
    cursor.endEditBlock();
}

void HelpDialog::showEvent(QShowEvent *event)
{
    QSize s = ui->textEdit->document()->size().toSize();
    int tot = (this->height() - ui->textEdit->height()) + s.height() + 5;

    if (tot < 140) {
        this->resize(this->width(), 140);
    } else if (tot > 450) {
        this->resize(this->width(), 450);
    } else {
        this->resize(this->width(), tot);
    }

    QDialog::showEvent(event);
}

void HelpDialog::on_okButton_clicked()
{
    close();
}
