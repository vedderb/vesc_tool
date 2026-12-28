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

#include "lispbytecode.h"
#include "lispBM/lispBM/utils/lbmc/lbmc.h"
#include "lispBM/lispBM/include/lbm_bc_format.h"

#include <QRegularExpression>
#include <QSet>
#include <cmath>
#include <deque>
#include <vector>

namespace {

struct Node {
    lbmc_kind_t kind = LBMC_NODE_OTHER;
    int start = 0;
    int end = 0;
    QByteArray name;
    lbmc_number_t num {};
    std::vector<const Node*> elems;
    int line = 0;
    int col = 0;
};

const Node *N(lbmc_node n) { return static_cast<const Node*>(n); }

// The syntax of the LispBM reader, which lbmc leaves to the front end
struct Reader {
    QByteArray text;
    int pos = 0;
    int line = 1;
    int col = 1;
    int quoteDepth = 0;
    // lbmc compiles a dot in a match pattern, as in (ok . _)
    int patternDepth = 0;
    bool readingClause = false;
    int depth = 0;
    std::deque<Node> nodes;
    QString error;
    // lbmc cannot see these, so the top-level form that has one is not compiled
    QString unsupported;

    int peek() const { return pos < text.size() ? (unsigned char)text[pos] : -1; }

    void adv() {
        if (text[pos] == '\n') {
            line++;
            col = 1;
        } else {
            col++;
        }
        pos++;
    }

    void skipWs() {
        for (int c = peek();c == ';' || c == ' ' || c == '\t' || c == '\n' || c == '\r';c = peek()) {
            if (c == ';') {
                while (peek() != -1 && peek() != '\n') {
                    adv();
                }
            } else {
                adv();
            }
        }
    }

    static bool isDelim(int c) {
        return c == -1 || QByteArray(" \t\n\r(){}[];\"'`,").contains(char(c));
    }

    const Node *fail(const QString &msg, int l, int c) {
        error = QString("Line %1, column %2: %3").arg(l).arg(c).arg(msg);
        return nullptr;
    }

    const Node *symbol(const QByteArray &name) {
        Node n;
        n.kind = LBMC_NODE_SYMBOL;
        n.name = name;
        nodes.push_back(n);
        return &nodes.back();
    }

    const Node *read() {
        skipWs();
        Node n;
        n.start = pos;
        n.line = line;
        n.col = col;
        int c = peek();

        if (c == -1) {
            return fail("unexpected end of input", line, col);
        } else if (depth > 500) {
            // More would use up the stack, also where the code is used after this
            return fail("too many nested expressions", line, col);
        } else if (c == '(' || c == '{') {
            n.kind = LBMC_NODE_LIST;
            adv();
            if (c == '{') {
                n.elems.push_back(symbol("progn"));
            }
            bool clause = readingClause;
            readingClause = false;
            // As in the LispBM reader, ) and } close lists opened with either
            for (skipWs();peek() != ')' && peek() != '}';skipWs()) {
                if (peek() == -1) {
                    return fail("unterminated list", n.line, n.col);
                }
                readingClause = !n.elems.empty() && n.elems[0]->kind == LBMC_NODE_SYMBOL &&
                        ((n.elems.size() >= 2 && (n.elems[0]->name == "match" || n.elems[0]->name == "recv-to")) ||
                         n.elems[0]->name == "recv");
                bool pattern = clause && n.elems.empty();
                patternDepth += pattern;
                depth++;
                auto e = read();
                depth--;
                patternDepth -= pattern;
                if (!e) {
                    return nullptr;
                }
                if (e->kind == LBMC_NODE_SYMBOL && e->name == "." && quoteDepth == 0 && patternDepth == 0) {
                    unsupported = "dotted pair";
                }
                n.elems.push_back(e);
            }
            adv();
        } else if (c == '\'' || c == '`' || c == ',') {
            adv();
            if (c != '\'') {
                unsupported = "quasiquotation";
                if (peek() == '@') {
                    adv();
                }
            }
            quoteDepth++;
            depth++;
            auto q = read();
            depth--;
            quoteDepth--;
            if (!q) {
                return nullptr;
            }
            n.kind = LBMC_NODE_LIST;
            n.elems = {symbol("quote"), q};
        } else if (c == '"') {
            n.kind = LBMC_NODE_STRING;
            for (adv();peek() != -1 && peek() != '"';adv()) {
                if (peek() == '\\') {
                    adv();
                }
            }
            if (peek() == -1) {
                return fail("unterminated string", n.line, n.col);
            }
            adv();
        } else if (c == '[') {
            // Byte arrays and [| |] arrays are copied verbatim
            int depth = 0;
            do {
                depth += peek() == '[' ? 1 : peek() == ']' ? -1 : 0;
                adv();
            } while (depth > 0 && peek() != -1);
            if (depth) {
                return fail("unterminated array", n.line, n.col);
            }
        } else if (c == '\\' && pos + 2 < text.size() && text[pos + 1] == '#') {
            // A character is a byte, like a number with the b suffix
            adv();
            adv();
            n.kind = LBMC_NODE_NUMBER;
            n.num.type = LBMC_NUM_BYTE;
            n.num.v.u = (unsigned char)text[pos];
            if (peek() == '\\') {
                adv();
                // The escapes of the reader of LispBM (translate_escape_char in tokpar.c)
                const QByteArray esc = "0abtnvfres\"\\d", val("\0\a\b\t\n\v\f\r\x1b \"\\\x7f", 13);
                int i = esc.indexOf(char(peek()));
                if (i < 0) {
                    return fail("unknown character escape", line, col);
                }
                n.num.v.u = (unsigned char)val[i];
            }
            adv();
        } else if (c == ')' || c == '}' || c == ']') {
            return fail("unexpected closing bracket", line, col);
        } else {
            while (!isDelim(peek())) {
                adv();
            }
            auto tok = text.mid(n.start, pos - n.start);
            static const QRegularExpression numberStartRe(R"(^(-?[0-9]|-\.))");
            if (int len = int(lbmc_parse_number(tok.constData(), tok.size(), &n.num))) {
                // The reader reads the rest of the token as a token of its own, so 5e-3 is 5 and then e-3
                col -= tok.size() - len;
                pos = n.start + len;
                tok.truncate(len);
                n.kind = LBMC_NODE_NUMBER;

                // lbmc reads floats with strtod, which uses the decimal separator of the C locale. Qt sets that
                // from the system on Unix, so with e.g. a decimal comma 1.5 would become 1.
                bool ok = false;
                double d = 0.0;
                if (n.num.type == LBMC_NUM_F32 || n.num.type == LBMC_NUM_F64) {
                    d = (tok.endsWith("f32") || tok.endsWith("f64") ? tok.chopped(3) : tok).toDouble(&ok);
                }
                if (ok) {
                    if (n.num.type == LBMC_NUM_F32) {
                        n.num.v.f = float(d);
                    } else {
                        n.num.v.d = d;
                    }
                }
            } else if (numberStartRe.match(tok).hasMatch()) {
                // A read error in LispBM, such as 5f32 or 1.5i
                return fail("invalid number literal", n.line, n.col);
            } else {
                n.kind = LBMC_NODE_SYMBOL;
                n.name = tok;
            }
        }

        n.end = pos;
        nodes.push_back(n);
        return &nodes.back();
    }
};

struct Compiler {
    Reader rd;
    QSet<QByteArray> macros;
    LispBytecode res;
    LispBytecode::Function fn;
    QByteArray text;
    QStringList consts;

    QByteArray src(const Node *n) const { return rd.text.mid(n->start, n->end - n->start); }

    void notApplied(const Node *form, const QString &why, const Node *at) {
        fn.reason = why;
        fn.atLine = at->line;
        fn.atCol = at->col;
        fn.atSrc = QString::fromUtf8(src(at));
        text = src(form);
    }

    // So that macros are not compiled as calls
    void noteMacro(const Node *f) {
        if (f->kind != LBMC_NODE_LIST || f->elems.size() < 3 || f->elems[1]->kind != LBMC_NODE_SYMBOL) {
            return;
        }
        auto head = f->elems[0]->name;
        auto val = f->elems[2];
        if (head == "defmacro" ||
                ((head == "define" || head == "def") && val->kind == LBMC_NODE_LIST &&
                 !val->elems.empty() && val->elems[0]->name == "macro")) {
            macros.insert(f->elems[1]->name);
        }
    }
};

Compiler *C(void *p) { return static_cast<Compiler*>(p); }

// The LispBM reader has no exponent notation, so enough decimals are written for sig significant digits
QString real(double v, int sig, const char *suffix)
{
    int prec = v == 0.0 ? 1 : qMax(1, sig - 1 - int(std::floor(std::log10(std::fabs(v)))));
    return QString::number(v, 'f', prec) + suffix;
}

const lbmc_ast_api_t astApi = {
    [](void*, lbmc_node n) { return N(n)->kind; },
    [](void*, lbmc_node n, lbmc_iter_t *it) {
        it->s[0] = uintptr_t(n);
        it->s[1] = 0;
        return N(n)->kind == LBMC_NODE_LIST;
    },
    [](void*, lbmc_iter_t *it, lbmc_node *out) {
        auto &elems = N((lbmc_node)it->s[0])->elems;
        if (it->s[1] >= elems.size()) {
            return false;
        }
        *out = elems[it->s[1]++];
        return true;
    },
    [](void*, lbmc_node n, size_t *len) {
        *len = N(n)->name.size();
        return N(n)->name.constData();
    },
    [](void*, lbmc_node n, lbmc_number_t *out) {
        *out = N(n)->num;
        return true;
    },
    [](void*, lbmc_node n, uint32_t *line, uint32_t *col) {
        *line = N(n)->line;
        *col = N(n)->col;
        return true;
    },
    [](void *c, const char *name, size_t len) {
        return C(c)->macros.contains(QByteArray(name, len)) ? LBMC_SYM_MACRO : LBMC_SYM_UNKNOWN;
    }
};

const lbmc_sink_t sink = {
    [](void *c, const char *name, size_t len) {
        C(c)->fn.name = QString::fromUtf8(name, len);
        C(c)->consts.clear();
        return true;
    },
    [](void *c, const lbmc_number_t *v) {
        QString s;
        switch (v->type) {
        case LBMC_NUM_BYTE: s = QString("%1b").arg(v->v.u); break;
        case LBMC_NUM_I: s = QString::number(v->v.i); break;
        case LBMC_NUM_U: s = QString("%1u").arg(v->v.u); break;
        case LBMC_NUM_I32: s = QString("%1i32").arg(v->v.i); break;
        case LBMC_NUM_U32: s = QString("%1u32").arg(v->v.u); break;
        case LBMC_NUM_I64: s = QString("%1i64").arg(v->v.i); break;
        case LBMC_NUM_U64: s = QString("%1u64").arg(v->v.u); break;
        case LBMC_NUM_F32: s = real(v->v.f, 9, "f32"); break;
        case LBMC_NUM_F64: s = real(v->v.d, 17, "f64"); break;
        }
        C(c)->consts.append(s);
        return true;
    },
    [](void *c, const char *name, size_t len) {
        C(c)->consts.append(QString::fromUtf8(name, len));
        return true;
    },
    [](void *c, lbmc_node d) {
        C(c)->consts.append(QString::fromUtf8(C(c)->src(N(d))));
        return true;
    },
    [](void *c, const uint8_t *code, size_t len) {
        auto &fn = C(c)->fn;
        fn.compiled = true;
        fn.code = QByteArray((const char*)code, len);
        fn.consts = C(c)->consts.isEmpty() ? "nil" : "[| " + C(c)->consts.join(" ") + " |]";
        return true;
    },
    [](void *c, lbmc_node form, lbmc_reason_t why, lbmc_node at) {
        // The reason names eval, setvar and rest-args together, so the one that is used is named instead
        auto sym = N(at)->kind == LBMC_NODE_LIST && !N(at)->elems.empty() ? N(at)->elems[0] : N(at);
        C(c)->notApplied(N(form), why == LBMC_ENV_DEPENDENT ? "uses " + QString::fromUtf8(sym->name) :
                                                              QString(lbmc_reason_str(why)), N(at));
        return true;
    },
    [](void *c) {
        C(c)->consts.append("(");
        return true;
    },
    [](void *c) {
        C(c)->consts.append(")");
        return true;
    }
};

}

int LispBytecode::compiledNum() const
{
    int n = 0;
    for (const auto &f: functions) {
        n += f.compiled;
    }
    return n;
}

static const QRegularExpression noCompileRe(R"(^\s*;+\s*no-compile(-file)?\s*$)");

bool LispBytecode::isNoCompileFlag(const QString &line)
{
    return noCompileRe.match(line).hasMatch();
}

LispBytecode LispBytecode::compile(const QString &program, const QString &tag, QByteArray lbc, bool importLbc)
{
    Compiler c;
    c.res.tag = tag;
    c.rd.text = program.toUtf8();

    // Code that has to stay interpreted, e.g. to be read as source, is marked with a comment
    auto lines = program.split('\n');
    bool noCompileFile = false;
    for (const auto &l: lines) {
        noCompileFile |= !noCompileRe.match(l).captured(1).isEmpty();
    }

    std::vector<std::pair<const Node*, QString>> forms;
    for (c.rd.skipWs();c.rd.peek() != -1;c.rd.skipWs()) {
        c.rd.unsupported.clear();
        auto f = c.rd.read();
        if (!f) {
            c.res.error = c.rd.error;
            return c.res;
        }

        int prev = f->line - 2;
        while (prev >= 0 && lines[prev].trimmed().isEmpty()) {
            prev--;
        }
        if (noCompileFile || (prev >= 0 && noCompileRe.match(lines[prev]).hasMatch())) {
            c.rd.unsupported = noCompileFile ? "no-compile-file" : "no-compile";
        }
        forms.push_back({f, c.rd.unsupported});
    }

    lbmc_env_t env = {
        [](void*, size_t n) { return malloc(n); },
        [](void*, void *p) { free(p); },
        nullptr, 200
    };

    QByteArray out;
    auto import = importLbc ? QString("(import \"%1.lbc\" '%1) ").arg(tag).toUtf8() : QByteArray();
    int outLine = 1;
    const QByteArray header = QByteArray("LBC") + char(LBM_BC_FORMAT_VERSION);
    if (lbc.isEmpty()) {
        lbc = header;
    }

    for (const auto &[form, unsupported]: forms) {
        c.noteMacro(form);
        c.fn = Function();
        c.fn.line = form->line;
        c.text.clear();

        // A top-level loopwhile-thd gets its loop compiled as a function of its own, which is spawned in its place
        bool thread = form->kind == LBMC_NODE_LIST && form->elems.size() == 4 &&
                form->elems[0]->kind == LBMC_NODE_SYMBOL && form->elems[0]->name == "loopwhile-thd";
        auto thdName = "loopwhile-thd-" + QByteArray::number(form->line);
        if (thread) {
            c.fn.name = thdName;
        }

        auto r = thread ? lbmc_compile_thread(&astApi, &c, thdName.constData(), thdName.size(), form, &sink, &c, &env) :
                          lbmc_compile_toplevel(&astApi, &c, form, &sink, &c, &env);
        if (r == LBMC_NO_MEMORY || r == LBMC_SINK_ERROR) {
            c.res.error = QString("Line %1: %2").arg(form->line).arg(lbmc_reason_str(r));
            return c.res;
        }

        if (c.fn.compiled && !unsupported.isEmpty()) {
            c.fn.compiled = false;
            c.fn.code.clear();
            c.notApplied(form, unsupported, form);
        }

        if (c.fn.compiled) {
            c.text = QString("(define %1 (bytecode %2 %3 %4))").
                    arg(c.fn.name, tag, c.fn.consts, QString::number(lbc.size())).toUtf8();
            lbc.append(c.fn.code);

            if (thread) {
                // As the macro, which splices the stack argument when it is a list
                auto stk = form->elems[1];
                QByteArrayList args;
                for (auto a: stk->kind == LBMC_NODE_LIST ? stk->elems : std::vector<const Node*>{stk}) {
                    args << c.src(a);
                }
                args << thdName;
                c.text += " (spawn " + args.join(' ') + ")";
            }
        }

        if (r != LBMC_NOT_A_FUNCTION) {
            if (c.fn.name.isEmpty() && form->elems.size() > 1) {
                c.fn.name = QString::fromUtf8(form->elems[1]->name);
            }
            c.res.functions.append(c.fn);
        }

        // On their own lines, so that errors in interpreted code point at the right line
        if (outLine >= form->line && !out.isEmpty()) {
            out.append(' ');
        }
        for (;outLine < form->line;outLine++) {
            out.append('\n');
        }
        // Not on a line with another import, as VESC Tool finds one import per line
        if (!import.isEmpty() && !(form->kind == LBMC_NODE_LIST && !form->elems.empty() &&
                                   form->elems[0]->name == "import")) {
            out.append(import);
            import.clear();
        }
        out.append(c.text);
        outLine += c.text.count('\n');
    }

    c.res.lbc = lbc;
    if (c.res.compiledNum() > 0 || (importLbc && lbc.size() > header.size())) {
        c.res.lisp = QString::fromUtf8(out);
    } else {
        c.res.lisp = program;
    }

    return c.res;
}

QString LispBytecode::disassemble(const QByteArray &code)
{
    QByteArray buf(code.size() * 64 + 256, '\0');
    lbmc_disassemble((const uint8_t*)code.constData(), code.size(), buf.data(), buf.size());
    return QString::fromUtf8(buf.constData());
}
