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

#include "canlistitem.h"
#include "utility.h"
#include <QHBoxLayout>

CANListItem::CANListItem(FW_RX_PARAMS p,
                         int ID,
                         bool ok,
                         QWidget *parent) : QWidget(parent)
{
    mIconLabel = new QLabel;
    mNameLabel = new QLabel;
    mIdLabel = new QLabel;
    mIdLabel->setObjectName("canId");
    mSpaceStart = new QSpacerItem(6, 0);

    static QStringList vlDevs = {
        "duet",
        "classic",
        "Classicp",
        "DUET XS60",
        "DUET XS100",
        "Maxim_120",
        "Maxim_150",
        "Maxim_120_PH",
        "Maxim_150_PH",
        "Maximp_120",
        "Maximp_150",
        "Maximp_120_PH",
        "Maximp_150_PH",
        "Minim",
        "Minim W60",
        "Pronto",
        "rmcore",
        "duet expr",
        "vbms16",
        "Dash16",
        "VL Link",
        "Nanolog",
        "Rmcore",
        "VL Scope",
        "VBMS32",
        "VDisp 900",
        "Wcore"
    };

    QString name, icon;
    QString theme = Utility::getThemePath();

    QString img = "";
    if (vlDevs.contains(p.hw, Qt::CaseInsensitive)) {
        img = "<img src=\"" + theme + "icons/v_icon-96.png\" height = 11/> ";
    }

    if (ok) {
        if (p.hwType == HW_TYPE_VESC) {
            icon = theme +"icons/motor_side.png";
            if (p.hw.contains("STORMCORE", Qt::CaseInsensitive)) {
                name = "<p align=\"right\"> <img src=\"" + theme + "icons/stormcore-96.png\" height = 9/> " +
                        p.hw.remove("STORMCORE_");
            } else {
                if (p.fwName.isEmpty()) {
                    name = img + p.hw;
                } else {
                    name = img + p.hw + "-" + p.fwName;
                }
            }
        } else if (p.hwType == HW_TYPE_VESC_BMS) {
            icon = theme +"icons/icons8-battery-100.png";
            name = img + "BMS (" + p.hw + ")";
        } else {
            icon = theme + "icons/Electronics-96.png";
            if (p.fwName.isEmpty()) {
                name = img + p.hw;
            } else {
                name = img + p.hw + "-" + p.fwName;
            }
        }
    } else {
        icon = theme +"icons/Help-96.png";
        name = "Unknown";
    }

    mIconLabel->setScaledContents(true);

    setName(name);
    setIcon(icon);
    setID(ID);

    QHBoxLayout *layout = new QHBoxLayout;
    layout->setContentsMargins(0, 0, 0, 0);

    layout->addSpacerItem(mSpaceStart);
    layout->addWidget(mIconLabel);
    layout->addWidget(mNameLabel);
    layout->addStretch();
    layout->addWidget(mIdLabel);
    layout->addSpacing(4);

    this->setLayout(layout);

    // Adjust palette for CANListItem
    QPalette canListPalette = parent->palette();
    canListPalette.setColor(QPalette::Active,QPalette::Highlight,Utility::getAppQColor("brightHighlightActive"));
    canListPalette.setColor(QPalette::Inactive,QPalette::Highlight,Utility::getAppQColor("brightHighlightInactive"));
    parent->setPalette(canListPalette);
}

void CANListItem::setName(const QString &name)
{
    mName = name;
    mNameLabel->setText(name);
    QFont f = mNameLabel->font();
    f.setStyleStrategy(QFont::PreferAntialias);
    mNameLabel->setAlignment(Qt::AlignCenter);
    mNameLabel->setFont(f);
}

// The icon is drawn in the muted text color, or in the accent color for the selected device
void CANListItem::setIcon(const QString &path)
{
    mIconPath = path;
    if (!path.isEmpty()) {
        mIconLabel->setPixmap(Utility::tinted(QPixmap(path), Utility::getAppQColor(property("selected").toBool() ? "accentText" : "mutedText")));

        QFontMetrics fm(this->font());
        int height = fm.height()*1.1;

        mIconLabel->setFixedSize(height, height);
    } else {
        mIconLabel->setPixmap(QPixmap());
    }
}

void CANListItem::setID(int canID)
{
    this->ID = canID;
    mIdLabel->setText(canID == -1 ? "local" : QString::number(canID));
    mIdLabel->setAlignment(Qt::AlignCenter);
}

int CANListItem::getID()
{
    return this->ID;
}

QString CANListItem::name()
{
    return mName;
}

void CANListItem::setBold(bool bold)
{
    QFont f = mNameLabel->font();
    f.setBold(bold);
    mNameLabel->setFont(f);
}

// A name that does not fit ends with an ellipsis. The logo in front of it is an image in the text.
void CANListItem::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    layout()->activate();
    mNameLabel->setText(mName);
    // Up to where the ID starts at its full width, so that the name gives way and not the ID
    int idX = width() - 4 - mIdLabel->sizeHint().width();
    int over = mNameLabel->sizeHint().width() - (idX - layout()->spacing() - mNameLabel->x());
    if (over > 0) {
        QString text = mName.section("/> ", -1);
        QFontMetrics fm(mNameLabel->font());
        mNameLabel->setText(mName.chopped(text.size()) + fm.elidedText(text, Qt::ElideRight, fm.horizontalAdvance(text) - over));
    }
}

// The icon of the selected device is in the accent color. Sized again when polished, as the font in the
// constructor is not yet the one of the list and the icons would change size when the selection resizes them.
bool CANListItem::event(QEvent *event)
{
    if (event->type() == QEvent::Polish || (event->type() == QEvent::DynamicPropertyChange &&
            static_cast<QDynamicPropertyChangeEvent*>(event)->propertyName() == "selected")) {
        setIcon(mIconPath);
    }
    return QWidget::event(event);
}

void CANListItem::setIndented(bool indented)
{
    mSpaceStart->changeSize(indented ? 15 : 2, 0);
}
