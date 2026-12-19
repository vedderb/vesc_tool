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

#include "motorcalculator.h"
#include "utility.h"
#include <QFormLayout>
#include <QGroupBox>
#include <QLabel>
#include <QVBoxLayout>

MotorCalculator::MotorCalculator(ConfigParams *mcConf, QWidget *parent) :
    QDialog(parent), mMcConf(mcConf)
{
    setWindowTitle(tr("Motor Calculator"));
    setAttribute(Qt::WA_DeleteOnClose);

    mVoltageBox = new QDoubleSpinBox(this);
    mVoltageBox->setRange(1.0, 1000.0);
    mVoltageBox->setDecimals(1);
    mVoltageBox->setSuffix(" V");
    mVoltageBox->setValue(mMcConf->getParamDouble("l_max_vin"));

    auto voltageForm = new QFormLayout;
    voltageForm->setFieldGrowthPolicy(QFormLayout::FieldsStayAtSizeHint);
    voltageForm->addRow(tr("Input voltage"), mVoltageBox);
    auto layout = new QVBoxLayout(this);
    layout->setSizeConstraint(QLayout::SetFixedSize);
    layout->addLayout(voltageForm);

    connect(mVoltageBox, &QDoubleSpinBox::valueChanged, this, &MotorCalculator::calc);
    connect(mMcConf, &ConfigParams::paramChanged, this, &MotorCalculator::calc);
    connect(mMcConf, &ConfigParams::updated, this, &MotorCalculator::calc);
    calc();
}

void MotorCalculator::calc()
{
    const auto sections = Utility::motorCalc(mMcConf, mVoltageBox->value());

    QStringList texts;
    for (const auto &s: sections) {
        const auto section = s.toMap();
        for (const auto &r: section["rows"].toList()) {
            texts.append(r.toStringList()[1]);
        }
        texts.append(section["note"].toString());
    }

    // Only rebuilt when the rows change, as rebuilding makes the dialog flicker
    if (mContent && texts.size() == mTexts.size()) {
        for (int i = 0;i < texts.size();i++) {
            mTexts[i]->setText(texts[i]);
        }
        return;
    }

    delete mContent;
    mTexts.clear();
    mContent = new QWidget(this);
    auto contentLayout = new QVBoxLayout(mContent);
    contentLayout->setContentsMargins(0, 0, 0, 0);

    if (sections.isEmpty()) {
        auto missing = new QLabel(tr("Set the motor resistance, inductance, flux linkage and poles first, e.g. "
                                     "with the FOC detection."), mContent);
        missing->setWordWrap(true);
        contentLayout->addWidget(missing);
    }

    QList<QLabel*> names;
    QList<QPair<QFormLayout*, QLabel*>> notes;
    for (const auto &s: sections) {
        const auto section = s.toMap();
        auto group = new QGroupBox(section["title"].toString(), mContent);
        auto form = new QFormLayout(group);
        form->setHorizontalSpacing(24);

        for (const auto &r: section["rows"].toList()) {
            const auto row = r.toStringList();
            auto name = new QLabel(row[0], group);
            auto val = new QLabel(row[1], group);
            val->setTextInteractionFlags(Qt::TextSelectableByMouse);
            form->addRow(name, val);
            names.append(name);
            mTexts.append(val);
        }

        auto note = new QLabel(section["note"].toString(), group);
        note->setWordWrap(true);
        note->setForegroundRole(QPalette::PlaceholderText);
        notes.append({form, note});
        mTexts.append(note);
        contentLayout->addWidget(group);
    }

    // Same name column width in all groups, so that the values line up
    int nameWidth = 0;
    for (auto n: names) {
        nameWidth = qMax(nameWidth, n->sizeHint().width());
    }
    for (auto n: names) {
        n->setMinimumWidth(nameWidth);
    }

    // The notes wrap at the width of the widest row, so that they do not set the width of the dialog. A
    // wrapped label takes its height for its maximum width, so the fixed size of the dialog is the smallest.
    int rowWidth = 0;
    for (const auto &n: notes) {
        rowWidth = qMax(rowWidth, n.first->sizeHint().width());
    }
    for (const auto &n: notes) {
        n.second->setFixedWidth(rowWidth);
        n.first->addRow(n.second);
    }

    static_cast<QVBoxLayout*>(layout())->insertWidget(1, mContent);
}
