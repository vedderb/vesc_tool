#include "../../ctolisp.h"

#include <QFile>
#include <QTextStream>

int main(int argc, char **argv)
{
    bool blocks = argc == 3 && QString(argv[1]) == "--blocks";
    // With the names of LispBM: symbols in capitals and functions that are not declared
    bool lisp = argc == 3 && QString(argv[1]) == "--lisp";
    if (argc != 2 && !blocks && !lisp) {
        QTextStream(stderr) << "usage: ctolisp [--blocks|--lisp] file\n";
        return 2;
    }
    QFile f(argv[argc - 1]);
    if (!f.open(QIODevice::ReadOnly)) {
        QTextStream(stderr) << "cannot open " << argv[argc - 1] << "\n";
        return 2;
    }
    QString src = QString::fromUtf8(f.readAll());
    CToLisp r = blocks ? CToLisp::expandBlocks(src) : CToLisp::translate(src, lisp);
    if (!r.error.isEmpty()) {
        QTextStream(stderr) << argv[argc - 1] << ":" << r.errorLine << ": " << r.error << "\n";
        return 1;
    }
    QTextStream(stdout) << r.lisp;
    return 0;
}
