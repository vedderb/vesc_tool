#include "../../ctolisp.h"

#include <QFile>
#include <QTextStream>

int main(int argc, char **argv)
{
    bool blocks = argc == 3 && QString(argv[1]) == "--blocks";
    if (argc != 2 && !blocks) {
        QTextStream(stderr) << "usage: ctolisp [--blocks] file\n";
        return 2;
    }
    QFile f(argv[argc - 1]);
    if (!f.open(QIODevice::ReadOnly)) {
        QTextStream(stderr) << "cannot open " << argv[argc - 1] << "\n";
        return 2;
    }
    QString src = QString::fromUtf8(f.readAll());
    CToLisp r = blocks ? CToLisp::expandBlocks(src) : CToLisp::translate(src);
    if (!r.error.isEmpty()) {
        QTextStream(stderr) << argv[argc - 1] << ":" << r.errorLine << ": " << r.error << "\n";
        return 1;
    }
    QTextStream(stdout) << r.lisp;
    return 0;
}
