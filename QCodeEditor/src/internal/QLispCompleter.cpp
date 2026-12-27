/*
    Copyright 2021 Benjamin Vedder	benjamin@vedder.se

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

#include <QLispCompleter>
#include <QLanguage>
#include <QStringListModel>
#include <QFile>
#include <QFileInfo>
#include <QStandardItemModel>
#include <QAbstractItemView>
#include <QRegularExpression>
#include <QSet>
#include <QHash>
#include <QScreen>
#include <QApplication>
#include <QMouseEvent>
#include <QScrollBar>
#include <QTextBlock>
#include <QPlainTextEdit>
#include <QAbstractTextDocumentLayout>
#include <QDesktopServices>
#include <QLineEdit>
#include <QListWidget>
#include <QVBoxLayout>
#include "utility.h"
#include "widgets/knowledgebase.h"

// Where the symbol at a position in a line starts and ends
static QPair<int, int> symbolAt(const QString &line, int pos)
{
    const QString separators = " \t()[]{}'\"`,";
    int start = pos;
    int end = pos;
    while (start > 0 && !separators.contains(line.at(start - 1))) {
        start--;
    }
    while (end < line.size() && !separators.contains(line.at(end))) {
        end++;
    }
    return {start, end};
}

QLispCompleter::QLispCompleter(const QStringList &docPaths, QObject *parent) :
    QCompleter(parent)
{
    QStandardItemModel *model = new QStandardItemModel(this);
    QVector<QStandardItem *> parents(10);
    parents[0] = model->invisibleRootItem();
    int level = 0;
    QStringList level0Names;

    auto addItem = [&](QString text) {
        if (level == 0) {
            if (level0Names.contains(text)) {
                return;
            }

            level0Names.append(text);
        }

        QStandardItem *item = new QStandardItem;
        item->setText(text);
        parents[level]->appendRow(item);
        parents[level + 1] = item;

        if (parents.size() <= (level + 1)) {
            parents.resize(parents.size() * 2);
        }
    };

    Q_INIT_RESOURCE(qcodeeditor_resources);
    QFile fl(":/languages/lisp.xml");

    if (fl.open(QIODevice::ReadOnly)) {
        QLanguage language(&fl);

        if (language.isLoaded()) {
            auto keys = language.keys();
            foreach (auto&& key, keys) {
                for (auto name: language.names(key)) {
                    addItem(name);
                }
            }
        }

        fl.close();
    }

    QHash<QString, QStandardItem*> items;
    for (int i = 0; i < model->rowCount(); i++) {
        items[model->item(i)->text()] = model->item(i);
    }

    for (auto &entry: readDoc(docPaths)) {
        if (!items.contains(entry.name)) {
            addItem(entry.name);
            items[entry.name] = model->item(model->rowCount() - 1);
        }

        items[entry.name]->setData(entry.doc, Qt::UserRole);
        items[entry.name]->setData(entry.path, Qt::UserRole + 1);
    }

    setCompletionMode(QCompleter::PopupCompletion);

    setModel(model);
    setModelSorting(QCompleter::UnsortedModel);
    setCaseSensitivity(Qt::CaseInsensitive);
    setWrapAround(true);

    m_mainDoc = docPaths.value(0);
    createDoc();
    popup()->installEventFilter(this);

    // Window deactivation is not used for closing, as window managers send it while moving or resizing
    connect(qApp, &QApplication::focusChanged, this, [this](QWidget *, QWidget *now) {
        if (now && m_doc->windowType() == Qt::Tool && now != m_doc && !m_doc->isAncestorOf(now)) {
            m_doc->hide();
        }
    });
    connect(popup()->selectionModel(), &QItemSelectionModel::currentChanged, this, &QLispCompleter::updateDoc);
    connect(this, QOverload<const QString&>::of(&QCompleter::activated), this, [this](const QString &name) {
        if (auto edit = qobject_cast<QLineEdit*>(widget())) {
            const auto symbol = symbolAt(edit->text(), edit->cursorPosition());
            const QSignalBlocker blocker(edit); // What is inserted counts as edited and would be completed again
            edit->setSelection(symbol.first, symbol.second - symbol.first);
            edit->insert(name);
        }
    });
}

QLispCompleter::~QLispCompleter()
{
    // While pinned the doc box is parented to the editor window instead of the popup
    delete m_doc;
}

QList<LispDoc> QLispCompleter::readDoc(const QStringList &docPaths)
{
    // Parsed once and shared by the completer, the highlighter and all editors. The modification
    // times make an archive update with new docs take effect in editors opened after it.
    static QString cacheKey;
    static QList<LispDoc> cache;

    QString key;
    for (const auto &path: docPaths) {
        key += path + QFileInfo(path).lastModified().toString(Qt::ISODateWithMs) + "\n";
    }

    if (key == cacheKey) {
        return cache;
    }

    QList<LispDoc> res;
    QSet<QString> names;

    // Entries are headings that are a single lowercase symbol, which leaves out chapter titles,
    // operators and placeholders such as bufget-\[x\]
    QRegularExpression entryRx(R"(^[a-z][^\s\\A-Z]*$)");
    QRegularExpression headingRx(R"(^(#+) +(.*?) *$)", QRegularExpression::MultilineOption);

    for (const auto &path: docPaths) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            continue;
        }

        auto text = QString::fromUtf8(file.readAll());
        QList<QRegularExpressionMatch> heads;
        auto it = headingRx.globalMatch(text);
        while (it.hasNext()) {
            heads.append(it.next());
        }

        auto isEntry = [&](int i) { return entryRx.match(heads[i].captured(2).remove('`')).hasMatch(); };

        for (int i = 0; i < heads.size(); i++) {
            auto name = heads[i].captured(2).remove('`');
            int level = heads[i].capturedLength(1);
            if (!isEntry(i) || names.contains(name)) {
                continue;
            }

            int end = text.size();
            bool isGroup = false;
            for (int j = i + 1; j < heads.size(); j++) {
                bool deeper = heads[j].capturedLength(1) > level;
                if (!deeper || isEntry(j)) {
                    end = heads[j].capturedStart();
                    isGroup = deeper;
                    break;
                }
            }

            // Headings that group entries, such as the display drivers, are not entries themselves
            if (isGroup) {
                continue;
            }

            int start = heads[i].capturedStart();
            names.insert(name);
            auto doc = text.mid(start, end - start).section("\n---", 0, 0);

            res.append({name, resolveImages(doc, path), path});
        }
    }

    cacheKey = key;
    cache = res;
    return res;
}

QString QLispCompleter::resolveImages(QString doc, const QString &path)
{
    // Images downloaded next to the doc are preferred, and the bundled ones cover failed downloads.
    // src is quoted as the download directory can contain spaces, and markdown image titles are
    // dropped as maddy would read them as part of the path.
    auto imgPath = [&](const QString &name) {
        QString local = QFileInfo(path).absolutePath() + "/images/" + name;
        return QFile::exists(local) ? local : ":/res/LispBM/doc/images/" + name;
    };

    auto replaceImages = [&](const QRegularExpression &rx, const QString &format) {
        QString out;
        int last = 0;
        auto imgIt = rx.globalMatch(doc);
        while (imgIt.hasNext()) {
            auto m = imgIt.next();
            out += doc.mid(last, m.capturedStart() - last) + format.arg(imgPath(m.captured(1)));
            last = m.capturedEnd();
        }
        doc = out + doc.mid(last);
    };

    replaceImages(QRegularExpression(R"rx(src="?\.?/?images/([^\s">)]+)"?)rx"), "src=\"%1\"");
    replaceImages(QRegularExpression(R"(\]\(\.?/?images/([^\s)]+)[^)]*\))"), "](%1)");

    // The drawings of the documentation of VESC Tool
    doc.replace("](img/", "](" + QFileInfo(path).absolutePath() + "/img/");
    return doc;
}

void QLispCompleter::createDoc()
{
    auto old = m_doc;

    // Qt::ToolTip keeps keyboard focus in the editor while the box is shown
    m_doc = new QTextBrowser(popup());
    m_doc->setWindowFlags(Qt::ToolTip);
    m_doc->setMinimumSize(200, 100);
    m_doc->resize(old ? old->size() : QSize(500, 350));

    auto doc = m_doc;
    auto addButton = [doc](QString icon, QString toolTip) {
        auto button = new QToolButton(doc);
        button->setIcon(Utility::getIcon(icon));
        button->setIconSize(QSize(20, 20));
        button->setAutoRaise(true);
        button->setToolTip(toolTip);
        button->resize(button->sizeHint());
        button->hide();
        return button;
    };

    auto pin = addButton("icons/Pin-96.png", tr("Pin: keep this window open and show further documentation in a new window"));
    auto full = addButton("icons/Document-96.png", tr("Show the full document"));
    auto forward = addButton("icons/Right-96.png", tr("Forward"));
    auto back = addButton("icons/Left-96.png", tr("Back"));
    auto outlineButton = addButton("icons/Outline-96.png", tr("Outline"));
    forward->setObjectName("forward");
    back->setObjectName("back");
    outlineButton->setObjectName("outlineButton");
    outlineButton->setCheckable(true);
    outlineButton->setChecked(true);

    auto outline = new QFrame(doc);
    auto filter = new QLineEdit;
    auto headings = new QListWidget;
    outline->setObjectName("outline");
    outline->setFrameShape(QFrame::StyledPanel);
    outline->setBackgroundRole(QPalette::Window);
    outline->setAutoFillBackground(true);
    outline->hide();
    filter->setPlaceholderText(tr("Filter headings"));
    filter->setClearButtonEnabled(true);
    headings->setFrameShape(QFrame::NoFrame);
    auto palette = headings->palette();
    palette.setColor(QPalette::Base, palette.color(QPalette::Window));
    headings->setPalette(palette);
    auto layout = new QVBoxLayout(outline);
    layout->setContentsMargins(4, 4, 4, 4);
    layout->addWidget(filter);
    layout->addWidget(headings);

    connect(outlineButton, &QToolButton::toggled, doc, [doc]() { placeControls(doc); });
    connect(filter, &QLineEdit::textChanged, headings, [headings](const QString &text) {
        for (int i = 0; i < headings->count(); i++) {
            headings->item(i)->setHidden(!headings->item(i)->text().contains(text.trimmed(), Qt::CaseInsensitive));
        }
    });
    connect(headings, &QListWidget::itemClicked, doc, [doc](QListWidgetItem *item) {
        auto block = doc->document()->findBlock(item->data(Qt::UserRole).toInt());
        doc->verticalScrollBar()->setValue(int(doc->document()->documentLayout()->blockBoundingRect(block).top()));
    });
    connect(filter, &QLineEdit::returnPressed, headings, [headings]() {
        for (int i = 0; i < headings->count(); i++) {
            if (!headings->item(i)->isHidden()) {
                emit headings->itemClicked(headings->item(i));
                break;
            }
        }
    });

    // The pinned window is no longer used by the completer, so it stays until it is closed
    connect(pin, &QToolButton::clicked, this, [this, doc, pin]() {
        pin->hide();
        placeControls(doc);
        doc->setAttribute(Qt::WA_DeleteOnClose);
        createDoc();
    });

    // The window is the context so that pinned windows keep the button when the completer is replaced
    connect(full, &QToolButton::clicked, doc, [doc]() {
        setHistory(doc, doc->property("back").toList() << docState(doc), {});
        showFullDoc(doc);
    });
    connect(back, &QToolButton::clicked, doc, [doc]() { navigate(doc, false); });
    connect(forward, &QToolButton::clicked, doc, [doc]() { navigate(doc, true); });

    // The links are relative to the repositories, so QTextBrowser would load them as empty pages
    doc->setOpenLinks(false);
    connect(doc, &QTextBrowser::anchorClicked, doc, [doc](const QUrl &url) { openLink(doc, url); });

    // The viewport also resizes when the scroll bar appears, which moves the corner
    doc->viewport()->installEventFilter(this);
}

void QLispCompleter::placeControls(QTextBrowser *doc)
{
    auto r = doc->viewport()->geometry();
    int x = r.right() - 4;
    for (auto button: doc->findChildren<QToolButton*>(QString(), Qt::FindDirectChildrenOnly)) {
        if (!button->isHidden()) {
            x -= button->width();
            button->move(x, r.top() + 4);
            button->raise();
        }
    }

    // The outline covers the right side of the viewport, so the text wraps before it
    auto outline = doc->findChild<QWidget*>("outline", Qt::FindDirectChildrenOnly);
    auto button = doc->findChild<QToolButton*>("outlineButton");
    button->setEnabled(doc->property("docFull").toBool());
    outline->setVisible(!button->isHidden() && button->isEnabled() && button->isChecked());
    int top = r.top() + button->height() + 8;
    int width = qMin(250, r.width() / 2);
    outline->setGeometry(r.right() - width - 4, top, width, r.bottom() - top - 4);
    outline->raise();

    auto format = doc->document()->rootFrame()->frameFormat();
    qreal margin = doc->document()->documentMargin() + (outline->isVisible() ? width + 8 : 0);
    if (format.rightMargin() != margin) {
        format.setRightMargin(margin);
        doc->document()->rootFrame()->setFrameFormat(format);
    }
}

void QLispCompleter::setMarkdown(QTextBrowser *doc, const QString &md)
{
    // The pictures are as wide as the text at most, which leaves room for the outline
    int width = doc->viewport()->width();
    if (doc->property("docFull").toBool() && doc->findChild<QToolButton*>("outlineButton")->isChecked()) {
        width -= qMin(250, width / 2) + 8;
    }
    width -= 2 * int(doc->document()->documentMargin());
    doc->setHtml(KnowledgeBase::drawings(Utility::md2html(md), width, doc->devicePixelRatioF()));
}

void QLispCompleter::showFullDoc(QTextBrowser *doc)
{
    QString path = doc->property("docPath").toString();
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return;
    }

    doc->setProperty("docFull", true);

    // Make room for the outline once, keeping the right edge where it was
    auto button = doc->findChild<QToolButton*>("outlineButton");
    if (button->isChecked() && !doc->property("boxSize").isValid()) {
        doc->setProperty("boxSize", doc->size());
        auto geo = doc->geometry().adjusted(-qMax(0, 800 - doc->width()), 0, 0, qMax(0, 500 - doc->height()));
        geo.moveLeft(qMax(geo.left(), doc->screen()->availableGeometry().left()));
        doc->setGeometry(geo);
    }

    QApplication::setOverrideCursor(Qt::WaitCursor);
    // Pages of the documentation of VESC Tool start with their title and keywords between lines with ---
    static const QRegularExpression frontRx("^---\\n.*?\\n---\\n", QRegularExpression::DotMatchesEverythingOption);
    setMarkdown(doc, resolveImages(QString::fromUtf8(file.readAll()).remove(frontRx), path));
    QApplication::restoreOverrideCursor();
    doc->setWindowTitle(QFileInfo(path).fileName());

    auto headings = doc->findChild<QListWidget*>();
    headings->clear();
    for (auto block = doc->document()->begin(); block.isValid(); block = block.next()) {
        int level = block.blockFormat().headingLevel();
        if (level > 0 && !block.text().trimmed().isEmpty()) {
            auto item = new QListWidgetItem(QString(level * 3 - 3, ' ') + block.text().trimmed(), headings);
            item->setData(Qt::UserRole, block.position());
        }
    }
    doc->findChild<QLineEdit*>()->clear();
    placeControls(doc);

    QString name = doc->property("docName").toString();
    for (auto block = doc->document()->begin(); block.isValid(); block = block.next()) {
        // GitHub anchors are the lowercase heading with dashes instead of spaces
        QString text = block.text().trimmed();
        QString anchor = text.toLower().remove(QRegularExpression(R"([^\w\- ])")).replace(' ', '-');
        if (!name.isEmpty() && block.blockFormat().headingLevel() > 0 && (text == name || anchor == name)) {
            doc->verticalScrollBar()->setValue(int(doc->document()->documentLayout()->blockBoundingRect(block).top()));
            break;
        }
    }
}

void QLispCompleter::openLink(QTextBrowser *doc, const QUrl &url)
{
    if (url.scheme().startsWith("http")) {
        QDesktopServices::openUrl(url);
        return;
    }

    // The docs are stored in one folder, so a link into another folder is found by its file name
    QString current = doc->property("docPath").toString();
    QString dir = QFileInfo(current).absolutePath();
    QString path = url.path();
    QString target = path.isEmpty() ? current : QString();
    for (auto p: {dir + "/" + path, dir + "/" + QFileInfo(path).fileName()}) {
        if (target.isEmpty() && p.endsWith(".md") && QFileInfo(p).isFile()) {
            target = p;
        }
    }

    if (!target.isEmpty()) {
        setHistory(doc, doc->property("back").toList() << docState(doc), {});
        doc->setProperty("docPath", target);
        doc->setProperty("docName", url.fragment());
        showFullDoc(doc);
    }
}

QVariantMap QLispCompleter::docState(QTextBrowser *doc)
{
    // Full documents are rendered again from their file rather than kept in memory
    return {
        {"path", doc->property("docPath")},
        {"name", doc->property("docName")},
        {"title", doc->windowTitle()},
        {"scroll", doc->verticalScrollBar()->value()},
        {"html", doc->property("docFull").toBool() ? QString() : doc->toHtml()}
    };
}

void QLispCompleter::setHistory(QTextBrowser *doc, const QVariantList &back, const QVariantList &forward)
{
    doc->setProperty("back", back);
    doc->setProperty("forward", forward);
    doc->findChild<QToolButton*>("back")->setEnabled(!back.isEmpty());
    doc->findChild<QToolButton*>("forward")->setEnabled(!forward.isEmpty());
}

void QLispCompleter::navigate(QTextBrowser *doc, bool forward)
{
    auto source = doc->property(forward ? "forward" : "back").toList();
    if (source.isEmpty()) {
        return;
    }

    auto dest = doc->property(forward ? "back" : "forward").toList() << docState(doc);
    auto state = source.takeLast().toMap();
    setHistory(doc, forward ? dest : source, forward ? source : dest);

    doc->setProperty("docPath", state["path"]);
    doc->setProperty("docName", state["name"]);
    if (state["html"].toString().isEmpty()) {
        showFullDoc(doc);
    } else {
        doc->setHtml(state["html"].toString());
        doc->setWindowTitle(state["title"].toString());
        doc->setProperty("docFull", false);
        placeControls(doc);
    }
    doc->verticalScrollBar()->setValue(state["scroll"].toInt());
}

bool QLispCompleter::eventFilter(QObject *obj, QEvent *event)
{
    if (auto doc = qobject_cast<QTextBrowser*>(obj->parent())) {
        if (event->type() == QEvent::Resize) {
            placeControls(doc);
        }

        auto button = event->type() == QEvent::MouseButtonPress ? static_cast<QMouseEvent*>(event)->button() : Qt::NoButton;
        if (button == Qt::BackButton || button == Qt::ForwardButton) {
            navigate(doc, button == Qt::ForwardButton);
            return true;
        }
    }

    if (obj == popup()) {
        // The completer popup grabs the mouse, so clicks on the doc box arrive here
        if (event->type() == QEvent::MouseButtonPress && m_doc->isVisible() &&
                m_doc->geometry().contains(static_cast<QMouseEvent*>(event)->globalPosition().toPoint())) {
            auto geo = m_doc->geometry();
            auto title = popup()->currentIndex().data().toString();
            popup()->hide();
            showDocWindow(geo, title);
            return true;
        }

        if (event->type() == QEvent::Hide) {
            m_doc->hide();
        } else if (event->type() == QEvent::Show || event->type() == QEvent::Move) {
            updateDoc();
        }
    }

    return QCompleter::eventFilter(obj, event);
}

void QLispCompleter::showDocWindow(const QRect &geo, const QString &title)
{
    // A tool window of the editor can be moved, resized and focused for selecting and copying
    m_doc->setParent(widget()->window(), Qt::Tool);
    m_doc->setWindowTitle(title);
    m_doc->setGeometry(geo);
    setHistory(m_doc, {}, {});
    m_doc->show();
    m_doc->activateWindow();
    for (auto button: m_doc->findChildren<QToolButton*>(QString(), Qt::FindDirectChildrenOnly)) {
        button->show();
    }
    placeControls(m_doc);
}

// Suggests symbols in a line such as the REPL. The editor uses the completer again when it gets the focus.
void QLispCompleter::completeLine(QLineEdit *edit)
{
    if (widget() != edit) {
        setWidget(edit);
    }

    const QString line = edit->text().left(edit->cursorPosition());
    const QString name = line.mid(symbolAt(line, line.size()).first);
    if (name.size() < 2 || line.count('"') % 2 == 1) {
        popup()->hide();
        return;
    }

    // A complete name is selected if there is one, as Enter runs the line then
    setCompletionPrefix(name);
    const auto first = completionModel()->index(0, 0);
    popup()->setCurrentIndex(completionModel()->match(first, Qt::DisplayRole, name, 1,
                                                      Qt::MatchFixedString | Qt::MatchCaseSensitive).value(0, first));

    auto rect = edit->inputMethodQuery(Qt::ImCursorRectangle).toRect();
    rect.setWidth(popup()->sizeHintForColumn(0) + popup()->verticalScrollBar()->sizeHint().width());
    complete(rect);
}

// For the symbol in the editor or in a line such as the REPL
void QLispCompleter::showDocAtCursor(QWidget *edit)
{
    if (widget() != edit) {
        setWidget(edit);
    }

    auto lineEdit = qobject_cast<QLineEdit*>(edit);
    const auto cursor = lineEdit ? QTextCursor() : qobject_cast<QPlainTextEdit*>(edit)->textCursor();
    const QString line = lineEdit ? lineEdit->text() : cursor.block().text();
    const auto symbol = symbolAt(line, lineEdit ? lineEdit->cursorPosition() : cursor.positionInBlock());
    const QString name = line.mid(symbol.first, symbol.second - symbol.first);
    QModelIndex index;
    for (int i = 0; i < model()->rowCount(); i++) {
        auto ind = model()->index(i, 0);
        if (ind.data().toString() == name && !ind.data(Qt::UserRole).toString().isEmpty()) {
            index = ind;
            break;
        }
    }

    popup()->hide();
    QPoint pos = edit->mapToGlobal(QPoint(edit->width() - m_doc->width(), lineEdit ? -m_doc->height() : 0));
    showDocWindow(QRect(pos, m_doc->size()), name);

    // Without documentation for the symbol at the cursor the main document is shown
    if (index.isValid()) {
        m_doc->setProperty("docFull", false);
        setMarkdown(m_doc, index.data(Qt::UserRole).toString());
        placeControls(m_doc);
        m_doc->setProperty("docName", name);
        m_doc->setProperty("docPath", index.data(Qt::UserRole + 1));
    } else {
        m_doc->setProperty("docName", QString());
        m_doc->setProperty("docPath", m_mainDoc);
        showFullDoc(m_doc);
    }
}

void QLispCompleter::updateDoc()
{
    auto doc = popup()->currentIndex().data(Qt::UserRole).toString();
    if (doc.isEmpty() || !popup()->isVisible()) {
        m_doc->hide();
        return;
    }

    if (m_doc->windowType() != Qt::ToolTip) {
        m_doc->setParent(popup(), Qt::ToolTip);
        if (m_doc->property("boxSize").isValid()) {
            m_doc->resize(m_doc->property("boxSize").toSize());
            m_doc->setProperty("boxSize", QVariant());
        }
        for (auto button: m_doc->findChildren<QToolButton*>(QString(), Qt::FindDirectChildrenOnly)) {
            button->hide();
        }
    }

    m_doc->setProperty("docFull", false);
    setMarkdown(m_doc, doc);
    placeControls(m_doc);
    m_doc->setProperty("docName", popup()->currentIndex().data());
    m_doc->setProperty("docPath", popup()->currentIndex().data(Qt::UserRole + 1));

    auto geo = popup()->geometry();
    QPoint pos = geo.topRight() + QPoint(2, 0);
    auto screen = QGuiApplication::screenAt(geo.center());
    if (screen && pos.x() + m_doc->width() > screen->availableGeometry().right()) {
        pos = geo.topLeft() - QPoint(m_doc->width() + 2, 0);
    }

    m_doc->move(pos);
    m_doc->show();
}

void QLispCompleter::setDefinitions(const QList<LispDoc> &definitions)
{
    // Nothing changes when a tab is shown again, or with an edit that does not move or change a definition
    if (std::equal(definitions.begin(), definitions.end(), m_definitions.begin(), m_definitions.end(),
                   [](const LispDoc &a, const LispDoc &b) { return a.name == b.name && a.doc == b.doc; })) {
        return;
    }
    m_definitions = definitions;

    // Definitions are marked so that they can be replaced, and go first as they are what the user is working on
    auto items = static_cast<QStandardItemModel*>(model());
    for (int i = items->rowCount() - 1; i >= 0; i--) {
        if (items->item(i)->data(Qt::UserRole + 2).toBool()) {
            items->removeRow(i);
        }
    }

    QSet<QString> names;
    for (int i = 0; i < items->rowCount(); i++) {
        names.insert(items->item(i)->text());
    }

    int row = 0;
    for (const auto &def: definitions) {
        if (names.contains(def.name)) {
            continue;
        }

        names.insert(def.name);
        auto item = new QStandardItem(def.name);
        item->setData(def.doc, Qt::UserRole);
        item->setData(true, Qt::UserRole + 2);
        items->insertRow(row++, item);
    }
}
