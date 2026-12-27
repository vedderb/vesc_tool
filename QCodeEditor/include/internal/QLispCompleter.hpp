#pragma once

#include <QCompleter>
#include <QTextBrowser>
#include <QToolButton>

class QLineEdit;

struct LispDoc
{
    QString name;
    QString doc;
    QString path;
};

class QLispCompleter : public QCompleter
{
    Q_OBJECT

public:
    explicit QLispCompleter(const QStringList &docPaths = QStringList(), QObject* parent=nullptr);
    ~QLispCompleter();
    static QList<LispDoc> readDoc(const QStringList &docPaths);
    void showDocAtCursor(QWidget *edit);
    void completeLine(QLineEdit *edit);
    void setDefinitions(const QList<LispDoc> &definitions);

protected:
    bool eventFilter(QObject *obj, QEvent *event) override;

private:
    QTextBrowser *m_doc = nullptr;
    QList<LispDoc> m_definitions;
    QString m_mainDoc;
    void showDocWindow(const QRect &geo, const QString &title);
    void createDoc();
    void updateDoc();
    static void placeControls(QTextBrowser *doc);
    static void setMarkdown(QTextBrowser *doc, const QString &md);
    static void showFullDoc(QTextBrowser *doc);
    static void openLink(QTextBrowser *doc, const QUrl &url);
    static QVariantMap docState(QTextBrowser *doc);
    static void setHistory(QTextBrowser *doc, const QVariantList &back, const QVariantList &forward);
    static void navigate(QTextBrowser *doc, bool forward);
    static QString resolveImages(const QString &doc, const QString &path);

};


