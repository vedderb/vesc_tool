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

#include "ctolisp.h"

#include <QHash>
#include <QSet>
#include <QStringList>
#include <QRegularExpression>
#include <algorithm>
#include <cstring>
#include <memory>
#include <vector>

extern "C" {
#include "lispBM/lispBM/utils/lbmc/lbmc_internal.h"
}

namespace {

// Common VESC extensions, so that they can be called without declaring them. The names become LispBM
// names with - for _, the types are those the firmware returns and optional arguments are declared once
// for each argument count.
const char *vescPrototypes = R"(
void timeout_reset(void);
void sleep(float seconds);
void yield(int us);
uint32_t systime(void);
float secs_since(uint32_t timestamp);
void select_motor(int motor);
int get_selected_motor(void);
int get_fault(void);
float get_ppm(void);
float get_ppm_age(void);
float get_vin(void);
float get_adc(void);
float get_adc(int ch);
float get_adc_decoded(void);
float get_adc_decoded(int ch);
void set_servo(float value);
void send_data(uint8_t *data);
void send_data(uint8_t *data, int interface);
void send_data(uint8_t *data, int interface, int can_id);
int crc16(uint8_t *data);
int crc16(uint8_t *data, int len);
uint32_t crc32(uint8_t *data, uint32_t init);
uint32_t crc32(uint8_t *data, uint32_t init, int len);
void shutdown(void);
void shutdown(bool save_backup);
void set_aux(int ch, int state);
void override_temp_motor(float temp);
void set_odometer(float meters);
void stats_reset(void);
int shutdown_btn_read(void);
void override_speed(int ovr, float speed);
void override_led(int led_id, float intensity);
void set_bms_chg_allowed(int allow);
void bms_force_balance(int balance);
void bms_zero_offset(void);
void send_bms_can(void);
int rand(void);
int rand(int seed);
int rand_max(void);
float throttle_curve(float value, float accel, float brake, int mode);

void app_adc_detach(int mode, int state);
void app_adc_override(int mode, float value);
void app_adc_override_dec(float thr, float brake);
bool app_adc_range_ok(void);
void app_ppm_detach(int state);
void app_ppm_override(float value);
void set_remote_state(float js_y, float js_x, int bt_c, int bt_z, int is_rev);
void app_disable_output(int ms);
bool app_is_output_disabled(void);
float app_pas_get_rpm(void);

void set_current(float current);
void set_current(float current, float off_delay);
void set_current_rel(float current);
void set_current_rel(float current, float off_delay);
void set_duty(float duty);
void set_brake(float current);
void set_brake_rel(float current);
void set_handbrake(float current);
void set_handbrake_rel(float current);
void set_rpm(float rpm);
void set_pos(float pos);
void foc_openloop(float current, float rpm);
void foc_openloop_phase(float current, float phase);
void set_kill_sw(int state);
void foc_beep(float freq, float time, float voltage);
void foc_play_tone(int channel, float freq, float voltage);
void foc_play_stop(void);

float get_current(void);
float get_current(int filter);
float get_current_dir(void);
float get_current_in(void);
float get_current_in(int filter);
float get_id(void);
float get_id(int filter);
float get_iq(void);
float get_iq(int filter);
float get_id_set(void);
float get_iq_set(void);
float get_id_target(void);
float get_iq_target(void);
float get_vd(void);
float get_vd(int filter);
float get_vq(void);
float get_vq(int filter);
float get_est_lambda(void);
float get_est_res(void);
float get_est_ind(void);
float get_duty(void);
float get_duty_abs(void);
float get_rpm(void);
float get_rpm_fast(void);
float get_rpm_faster(void);
float get_rpm_set(void);
float get_pos(void);
float get_temp_fet(void);
float get_temp_fet(int fet);
float get_temp_mot(void);
float get_temp_mot_res(void);
float get_speed(void);
float get_speed_set(void);
float get_dist(void);
float get_dist_abs(void);
float get_batt(void);
float get_ah(void);
float get_wh(void);
float get_ah_chg(void);
float get_wh_chg(void);

float get_encoder(void);
void set_encoder(float degrees);
float get_encoder_error_rate(void);
int encoder_index_found(void);
float pos_pid_now(void);
float pos_pid_set(void);
float pos_pid_error(void);
float phase_motor(void);
float phase_encoder(void);
float phase_hall(void);
float phase_observer(void);
float observer_error(void);
int enc_corr(int ind);
int enc_corr(int ind, int corr);
int enc_corr_en(void);
int enc_corr_en(int en);

float setup_ah(void);
float setup_ah_chg(void);
float setup_wh(void);
float setup_wh_chg(void);
float setup_current(void);
float setup_current_in(void);
int setup_num_vescs(void);

void canset_current(int id, float current);
void canset_current(int id, float current, float off_delay);
void canset_current_rel(int id, float current);
void canset_current_rel(int id, float current, float off_delay);
void canset_duty(int id, float duty);
void canset_brake(int id, float current);
void canset_brake_rel(int id, float current);
void canset_rpm(int id, float rpm);
void canset_pos(int id, float pos);
float canget_current(int id);
float canget_current_dir(int id);
float canget_current_in(int id);
float canget_duty(int id);
float canget_rpm(int id);
float canget_temp_fet(int id);
float canget_temp_motor(int id);
float canget_speed(int id);
float canget_dist(int id);
float canget_ppm(int id);
float canget_vin(int id);
int can_local_id(void);

float ioboard_get_adc(int can_id, int channel);
int ioboard_get_digital(int can_id, int channel);
void ioboard_set_digital(int can_id, int channel, int state);
void ioboard_set_pwm(int can_id, int channel, float duty);

void icu_start(int freq_hz, int pol);
int icu_width(void);
int icu_period(void);
void pwm_stop(void);
int pwm_start(float freq, float duty);
int pwm_start(float freq, float duty, int express_channel, int express_pin);
int pwm_start(float freq, float duty, int express_channel, int express_pin, int express_bits);
float pwm_set_duty(float duty);
float pwm_set_duty(float duty, int express_channel);

void uart_start(int baudrate);
uint32_t uart_read(uint8_t *data, int num);
uint32_t uart_read(uint8_t *data, int num, int offset);
uint32_t uart_read(uint8_t *data, int num, int offset, int stop_at);
uint32_t uart_read(uint8_t *data, int num, int offset, int stop_at, float timeout);
int i2c_tx_rx(int addr, uint8_t *tx);
int i2c_tx_rx(int addr, uint8_t *tx, uint8_t *rx);

void conf_set_pid_offset(float offset);
void conf_set_pid_offset(float offset, bool store);

void plot_set_graph(int ind);
void plot_send_points(float x, float y);

float gnss_height(void);
float gnss_speed(void);
float gnss_hdop(void);
float gnss_age(void);
)";

// Ordered like the LispBM type promotion on 32-bit targets
enum class T { Void, Bool, Byte, I8, I16, U16, I, I32, U32, I64, U64, Float };

struct TInfo {
    const char *suffix;
    const char *conv;
    const char *buf;
    int size;
};

const TInfo tInfo[] = {
    {"", "", "", 0},
    {"", "", "u8", 1},
    {"b", "to-byte", "u8", 1},
    {"", "", "i8", 1},
    {"", "", "i16", 2},
    {"", "", "u16", 2},
    {"", "to-i", "i32", 4},
    {"i32", "to-i32", "i32", 4},
    {"u32", "to-u32", "u32", 4},
    {"i64", "to-i64", "", 8},
    {"u64", "to-u64", "", 8},
    {"", "to-float", "f32", 4},
};

const TInfo &info(T t) { return tInfo[int(t)]; }

// The 8 and 16-bit types other than byte are i values that are wrapped around when converted to
bool isNarrow(T t) { return t == T::I8 || t == T::I16 || t == T::U16; }
bool isI(T t) { return isNarrow(t) || t == T::I; }

qint64 wrap(qint64 v, T t)
{
    switch (t) {
    case T::Byte: return quint8(v);
    case T::I8: return qint8(v);
    case T::I16: return qint16(v);
    case T::U16: return quint16(v);
    default: return v;
    }
}

// Arrays are byte buffers, which have no bool type
T bufType(T t) { return t == T::Bool ? T::Byte : t; }

struct CType {
    T t = T::I;
    bool array = false;
    int len = 0;
    // A pointer parameter that is moved has an offset variable
    bool moved = false;
};

struct Err {
    int line;
    QString msg;
};

struct Tok {
    enum Kind { End, Id, Num, Str, Punct, Pre } kind;
    QString text;
    int line;
};

struct Node {
    enum Kind { Num, Id, Str, Unary, Binary, Assign, Cond, Call, Index, Cast, SizeofType, SizeofExpr, PostInc,
                List, Block, Decls, Decl, Expr, If, While, Do, For, Break, Continue, Return, Switch, Case, Empty,
                Func, Define } kind;
    int line;
    QString op;
    CType type;
    QList<Node *> k;
};

struct E {
    QString s;
    T t;
};

using Lines = QStringList;

// A function, global or define with the line it starts on
struct Item {
    int line;
    bool func;
    Lines lines;
};

enum class Ctx { Loop, Wrapped, Switch };

const QSet<QString> typeWords = {
    "void", "char", "short", "int", "long", "float", "double", "signed", "unsigned", "bool", "_Bool",
    "const", "volatile", "static", "inline", "int8_t", "uint8_t", "int16_t", "uint16_t", "int32_t",
    "uint32_t", "int64_t", "uint64_t", "size_t", "struct", "union", "enum", "typedef"
};

const QHash<QString, int> binPrec = {
    {"||", 1}, {"&&", 2}, {"|", 3}, {"^", 4}, {"&", 5}, {"==", 6}, {"!=", 6}, {"<", 7}, {">", 7},
    {"<=", 7}, {">=", 7}, {"<<", 8}, {">>", 8}, {"+", 9}, {"-", 9}, {"*", 10}, {"/", 10}, {"%", 10}
};

// LispBM folds symbols to lower case and separates words with -. A leading _ stays, as -1 would be a number.
QString lispForm(const QString &c)
{
    QString l = c.toLower();
    int lead = 0;
    while (lead < l.size() && l[lead] == '_') lead++;
    return l.left(lead) + l.mid(lead).replace('_', '-');
}

bool isFloatLit(const QString &s)
{
    return !s.contains('x', Qt::CaseInsensitive) && (s.contains('.') || s.contains('e', Qt::CaseInsensitive));
}

double numValue(QString s)
{
    bool neg = s.startsWith('-');
    if (neg) {
        s.remove(0, 1);
    }
    bool flt = isFloatLit(s);
    s.remove(QRegularExpression(flt ? "[fFlL]$" : "[uUlL]+$"));
    double v = flt ? s.toDouble() : double(s.toULongLong(nullptr, 0));
    return neg ? -v : v;
}

T numType(const QString &s)
{
    if (isFloatLit(s)) {
        return T::Float;
    }
    double v = qAbs(numValue(s));
    if (s.contains('u', Qt::CaseInsensitive)) {
        return v > 0xFFFFFFFFLL ? T::U64 : T::U32;
    }
    return v <= 0x7FFFFFF ? T::I : v <= 0x7FFFFFFF ? T::I32 : v <= 0xFFFFFFFFLL ? T::U32 : T::I64;
}

QString lit(const QString &s, T t)
{
    double d = numValue(s);
    if (t == T::Float) {
        // LispBM needs a decimal point and reads no plus sign in exponents
        QString f = QString::number(d, 'g', 9).remove('+');
        if (!f.contains('.')) {
            f.insert(f.contains('e') ? f.indexOf('e') : f.size(), ".0");
        }
        return f;
    }
    qint64 v = wrap(qint64(d), t);
    if (t == T::Bool) {
        return v ? "t" : "nil";
    }
    // Literals without suffix are read as the 28-bit i
    if (t == T::I && (v > 0x7FFFFFF || v < -0x8000000)) {
        t = T::I32;
    }
    return QString::number(v) + info(t).suffix;
}

int charValue(const QString &s)
{
    QString c = s.mid(1, s.size() - 2);
    if (!c.startsWith('\\')) {
        return c.isEmpty() ? 0 : c[0].unicode();
    }
    static const QHash<QChar, int> esc = {{'n', 10}, {'t', 9}, {'r', 13}, {'0', 0}};
    if (c.size() > 2 && c[1] == 'x') {
        return c.mid(2).toInt(nullptr, 16);
    }
    return esc.value(c[1], c[1].unicode());
}

Lines byteLiteral(const QString &head, const QStringList &bytes, const QString &tail)
{
    if (bytes.size() <= 16) {
        return {head + "[" + bytes.join(" ") + "]" + tail};
    }
    Lines l = {head + "["};
    for (int i = 0; i < bytes.size(); i += 16) {
        l << "    " + bytes.mid(i, 16).join(" ");
    }
    l << "]" + tail;
    return l;
}

void attach(Lines &l, const Lines &part)
{
    l.last() += " " + part.first();
    l += part.mid(1);
}

Lines braces(const QList<Lines> &s)
{
    if (s.isEmpty()) {
        return {"nil"};
    }
    // var is only allowed inside a progn
    if (s.size() == 1 && !s[0][0].startsWith("(var ")) {
        return s[0];
    }
    Lines l = {"{"};
    for (const Lines &x: s) {
        for (const QString &line: x) {
            l << "    " + line;
        }
    }
    l << "}";
    return l;
}

bool hasContinue(Node *n)
{
    if (!n || n->kind == Node::While || n->kind == Node::Do || n->kind == Node::For) {
        return false;
    }
    if (n->kind == Node::Continue) {
        return true;
    }
    for (Node *k: n->k) {
        if (hasContinue(k)) {
            return true;
        }
    }
    return false;
}

bool movesPointer(Node *n, const QString &p)
{
    if (!n) {
        return false;
    }
    bool update = n->kind == Node::Assign || n->kind == Node::PostInc ||
            (n->kind == Node::Unary && (n->op == "++" || n->op == "--"));
    if (update && n->k[0]->kind == Node::Id && n->k[0]->op == p) {
        return true;
    }
    for (Node *k: n->k) {
        if (movesPointer(k, p)) {
            return true;
        }
    }
    return false;
}

bool dropBreak(QList<Node *> &b)
{
    if (b.isEmpty()) {
        return false;
    }
    if (b.last()->kind == Node::Break) {
        b.removeLast();
        return true;
    }
    return b.last()->kind == Node::Block && dropBreak(b.last()->k);
}

class Translator
{
public:
    QList<Item> run(const QString &src);

private:
    QList<Tok> mToks;
    int mPos = 0;
    std::vector<std::unique_ptr<Node>> mNodes;
    QHash<QString, QSet<QString>> mIds;
    QSet<QString> mReserved;
    // LispBM functions can be declared once for each argument count, as extensions take optional arguments
    QMultiHash<QString, Node *> mFuncs;
    QHash<QString, Node *> mDefines;
    Node *mOne = nullptr;

    QList<QHash<QString, CType>> mScopes;
    QList<Ctx> mCtx;
    T mRet = T::Void;
    bool mNeedRet = false;
    int mTmp = 0;
    int mLine = 0;

    QList<Tok> lex(const QString &src, int line);
    const Tok &peek(int o = 0) { return mToks[qMin(mPos + o, mToks.size() - 1)]; }
    Tok next() { Tok t = peek(); mPos = qMin(mPos + 1, mToks.size() - 1); return t; }
    bool is(const QString &s, int o = 0);
    bool accept(const QString &s);
    void expect(const QString &s);
    QString expectId();
    bool isType(int o = 0) { return peek(o).kind == Tok::Id && typeWords.contains(peek(o).text); }
    Node *mk(Node::Kind k, int line, const QString &op = "", const QList<Node *> &kids = {});

    QList<Node *> program();
    Node *directive(const Tok &t);
    Node *parseExpr(const QList<Tok> &toks, int line, const QString &error);
    QList<Tok> preprocess(const QList<Tok> &toks);
    Node *function(const CType &ret, const QString &name, int line);
    CType type(bool local);
    Node *declarator(const CType &base, bool param);
    Node *decls(bool local);
    Node *block();
    Node *statement();
    Node *paren();
    Node *expr();
    Node *binary(int minPrec);
    Node *unary();
    Node *primary();
    Node *postfix(Node *n);

    QString name(const QString &c);
    QString ofs(const QString &c) { return name(c) + "_ofs"; }
    const CType *find(const QString &n);
    void declare(const QString &n, const CType &c) { mScopes.last()[n] = c; }
    QList<Node *> params(Node *f);
    qint64 constant(Node *n);

    QString conv(const E &e, T t);
    QString as(Node *n, T t) { return n->kind == Node::Num ? lit(n->op, t) : conv(ex(n), t); }
    E ex(Node *n);
    E arith(const QString &op, E a, E b);
    E unaryEx(Node *n);
    bool splitUpdate(Node *e, Node **target, QString *op, Node **rhs);
    QString newValue(const E &cur, const QString &op, Node *rhs);
    E update(Node *target, const QString &op, Node *rhs, bool stmt = false);
    QString exStmt(Node *e);
    E index(Node *n, QString *buf = nullptr, QString *off = nullptr);
    E call(Node *n);
    E printf(Node *n);

    Lines decl(Node *d, bool global);
    // The bytes of a constant initializer, or none when an element is not constant
    QStringList initBytes(Node *init, T t, int len);
    QList<Lines> stmts(const QList<Node *> &list, bool tail);
    QList<Lines> scoped(Node *n, bool tail);
    Lines stmt(Node *n, bool tail);
    void dropContinue(QList<Node *> &b);
    Lines loop(const QString &head, Node *body, const QList<Lines> &after);
    Lines forLoop(Node *n);
    Lines switchStmt(Node *n, bool tail);
    Lines functionDef(Node *f);
};

QList<Tok> Translator::lex(const QString &src, int line)
{
    static const QStringList puncts = {"<<=", ">>=", "->", "++", "--", "<<", ">>", "<=", ">=", "==", "!=",
                                       "&&", "||", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^="};
    QList<Tok> toks;
    bool lineStart = true;
    int i = 0;
    while (i < src.size()) {
        QChar c = src[i];
        if (c == '\n') {
            line++;
            lineStart = true;
            i++;
            continue;
        }
        if (c.isSpace()) {
            i++;
            continue;
        }
        if (src.mid(i, 2) == "//") {
            while (i < src.size() && src[i] != '\n') i++;
            continue;
        }
        if (src.mid(i, 2) == "/*") {
            int e = src.indexOf("*/", i + 2);
            if (e < 0) {
                throw Err{line, "Unterminated comment"};
            }
            line += src.mid(i, e - i).count('\n');
            i = e + 2;
            continue;
        }

        int s = i;
        Tok t{Tok::Punct, "", line};
        if (c == '#' && lineStart) {
            while (i < src.size() && (src[i] != '\n' || src[i - 1] == '\\')) i++;
            t.kind = Tok::Pre;
            t.text = src.mid(s + 1, i - s - 1);
            line += t.text.count('\n');
            t.text.replace("\\\n", " ");
        } else if (c.isLetter() || c == '_') {
            while (i < src.size() && (src[i].isLetterOrNumber() || src[i] == '_')) i++;
            t.kind = Tok::Id;
        } else if (c.isDigit() || (c == '.' && i + 1 < src.size() && src[i + 1].isDigit())) {
            bool hex = src.mid(i, 2).toLower() == "0x";
            while (i < src.size() && (src[i].isLetterOrNumber() || src[i] == '.' ||
                                      (!hex && (src[i] == '+' || src[i] == '-') && src[i - 1].toLower() == 'e'))) i++;
            t.kind = Tok::Num;
        } else if (c == '"' || c == '\'') {
            i++;
            while (i < src.size() && src[i] != c && src[i] != '\n') i += src[i] == '\\' ? 2 : 1;
            if (i >= src.size() || src[i] != c) {
                throw Err{line, "Unterminated string"};
            }
            i++;
            t.kind = Tok::Str;
        } else {
            i++;
            for (const QString &p: puncts) {
                if (src.mid(s, p.size()) == p) {
                    i = s + p.size();
                    break;
                }
            }
        }

        if (t.text.isEmpty()) {
            t.text = src.mid(s, i - s);
        }
        if (t.kind == Tok::Id) {
            mIds[lispForm(t.text)].insert(t.text);
        }
        toks << t;
        lineStart = false;
    }
    toks << Tok{Tok::End, "", line};
    return toks;
}

bool Translator::is(const QString &s, int o)
{
    const Tok &t = peek(o);
    return (t.kind == Tok::Id || t.kind == Tok::Punct) && t.text == s;
}

bool Translator::accept(const QString &s)
{
    if (!is(s)) {
        return false;
    }
    next();
    return true;
}

void Translator::expect(const QString &s)
{
    if (!accept(s)) {
        throw Err{peek().line, QString("Expected '%1'").arg(s)};
    }
}

QString Translator::expectId()
{
    if (peek().kind != Tok::Id) {
        throw Err{peek().line, "Expected a name"};
    }
    return next().text;
}

Node *Translator::mk(Node::Kind k, int line, const QString &op, const QList<Node *> &kids)
{
    mNodes.emplace_back(new Node{k, line, op, CType(), kids});
    return mNodes.back().get();
}

QList<Node *> Translator::program()
{
    QList<Node *> items;
    while (peek().kind != Tok::End) {
        if (peek().kind == Tok::Pre) {
            if (Node *d = directive(next())) {
                items << d;
            }
            continue;
        }
        if (!isType()) {
            throw Err{peek().line, QString("Unexpected '%1'").arg(peek().text)};
        }

        int start = mPos;
        CType t = type(false);
        bool ptr = false;
        while (accept("*")) ptr = true;
        int line = peek().line;
        QString name = expectId();
        if (accept("(")) {
            if (ptr) {
                throw Err{line, "Functions cannot return pointers"};
            }
            if (Node *f = function(t, name, line)) {
                items << f;
            }
            continue;
        }
        mPos = start;
        items << decls(false);
    }
    return items;
}

Node *Translator::directive(const Tok &t)
{
    QList<Tok> toks = lex(t.text, t.line);
    QString d = toks[0].text;
    if (d == "include" || d == "pragma") {
        return nullptr;
    }
    if (d != "define") {
        throw Err{t.line, QString("#%1 is not supported").arg(d)};
    }
    if (t.text.contains(QRegularExpression("^\\s*define\\s+\\w+\\("))) {
        throw Err{t.line, "Macros with arguments are not supported"};
    }
    if (toks[1].kind != Tok::Id) {
        throw Err{t.line, "Expected a name"};
    }
    QString name = toks[1].text;
    if (toks.size() == 3) {
        return nullptr;
    }

    Node *e = parseExpr(toks.mid(2), t.line, "Only #define of expressions is supported");
    mDefines[name] = e;
    return mk(Node::Define, t.line, name, {e});
}

Node *Translator::parseExpr(const QList<Tok> &toks, int line, const QString &error)
{
    QList<Tok> saved = mToks;
    int savedPos = mPos;
    mToks = toks;
    mPos = 0;
    Node *e = expr();
    if (peek().kind != Tok::End) {
        throw Err{line, error};
    }
    mToks = saved;
    mPos = savedPos;
    return e;
}

// Leaves out the code that #if, #ifdef, #ifndef, #elif and #else exclude, and those directives
QList<Tok> Translator::preprocess(const QList<Tok> &toks)
{
    struct Cond {
        bool active;
        bool taken;
        bool parentActive;
        int line;
    };
    QList<Cond> stack;
    QHash<QString, QList<Tok>> defs;
    QList<Tok> out;
    auto active = [&stack]() { return stack.isEmpty() || stack.last().active; };

    // As in C, names that are not defined are 0
    auto condition = [&](const QList<Tok> &d, int line) {
        if (d[0].text != "if" && d[0].text != "elif") {
            return defs.contains(d.value(1).text) == (d[0].text == "ifdef");
        }
        QList<Tok> in = d.mid(1), e;
        for (int i = 0, expansions = 0; i < in.size(); i++) {
            const Tok t = in[i];
            if (t.kind == Tok::Id && t.text == "defined") {
                bool paren = in.value(i + 1).text == "(";
                e << Tok{Tok::Num, defs.contains(in.value(i + 1 + paren).text) ? "1" : "0", line};
                i += paren ? 3 : 1;
            } else if (t.kind == Tok::Id && defs.contains(t.text) && expansions++ < 1000) {
                QList<Tok> body = defs[t.text];
                for (int j = 0; j < body.size(); j++) in.insert(i + 1 + j, body[j]);
            } else {
                e << (t.kind == Tok::Id ? Tok{Tok::Num, "0", line} : t);
            }
        }
        return constant(parseExpr(e, line, "Invalid #if expression")) != 0;
    };

    for (const Tok &t: toks) {
        if (t.kind != Tok::Pre) {
            if (active() || t.kind == Tok::End) {
                out << t;
            }
            continue;
        }

        QList<Tok> d = lex(t.text, t.line);
        QString w = d[0].text;
        if (w == "if" || w == "ifdef" || w == "ifndef") {
            bool parent = active();
            bool c = parent && condition(d, t.line);
            stack << Cond{c, c, parent, t.line};
        } else if (w == "elif" || w == "else" || w == "endif") {
            if (stack.isEmpty()) {
                throw Err{t.line, QString("#%1 without #if").arg(w)};
            }
            Cond &c = stack.last();
            if (w == "endif") {
                stack.removeLast();
            } else {
                c.active = c.parentActive && !c.taken && (w == "else" || condition(d, t.line));
                c.taken = c.taken || c.active;
            }
        } else if (active()) {
            if (w == "define" && d.value(1).kind == Tok::Id) {
                defs[d[1].text] = d.mid(2, d.size() - 3);
            }
            out << t;
        }
    }
    if (!stack.isEmpty()) {
        throw Err{stack.last().line, "#if without #endif"};
    }
    return out;
}

Node *Translator::function(const CType &ret, const QString &name, int line)
{
    Node *f = mk(Node::Func, line, name);
    f->type = ret;
    if (is("void") && is(")", 1)) {
        next();
    }
    while (!is(")")) {
        if (!f->k.isEmpty()) {
            expect(",");
        }
        f->k << declarator(type(true), true);
    }
    expect(")");
    if (accept(";")) {
        // Without a definition it is a LispBM function
        Node *old = mFuncs.value(name);
        if (old && params(old).size() != old->k.size()) {
            return nullptr;
        }
        for (Node *o : mFuncs.values(name)) {
            if (o->k.size() == f->k.size()) {
                mFuncs.remove(name, o);
            }
        }
        mFuncs.insert(name, f);
        return nullptr;
    }
    expect("{");
    f->k << block();
    mFuncs.remove(name);
    mFuncs.insert(name, f);
    return f;
}

CType Translator::type(bool local)
{
    int line = peek().line;
    QStringList w;
    while (isType()) w << next().text;
    if (w.isEmpty()) {
        throw Err{line, "Expected a type"};
    }
    for (const char *bad: {"struct", "union", "enum", "typedef"}) {
        if (w.contains(bad)) {
            throw Err{line, QString("'%1' is not supported").arg(bad)};
        }
    }
    if (local && w.contains("static")) {
        throw Err{line, "static local variables are not supported"};
    }

    CType c;
    bool u = w.contains("unsigned");
    if (w.contains("void")) c.t = T::Void;
    else if (w.contains("float") || w.contains("double")) c.t = T::Float;
    else if (w.contains("bool") || w.contains("_Bool")) c.t = T::Bool;
    else if (w.contains("char")) c.t = w.contains("signed") && !u ? T::I8 : T::Byte;
    else if (w.contains("uint8_t")) c.t = T::Byte;
    else if (w.contains("int8_t")) c.t = T::I8;
    else if (w.contains("uint16_t") || (u && w.contains("short"))) c.t = T::U16;
    else if (w.contains("int16_t") || w.contains("short")) c.t = T::I16;
    else if (w.contains("int32_t")) c.t = T::I32;
    else if (w.contains("uint32_t") || w.contains("size_t")) c.t = T::U32;
    else if (w.contains("int64_t")) c.t = T::I64;
    else if (w.contains("uint64_t")) c.t = T::U64;
    else if (w.count("long") == 2) c.t = u ? T::U64 : T::I64;
    else if (w.contains("long")) c.t = u ? T::U32 : T::I32;
    else if (u) c.t = T::U32;
    // int is the unboxed 28-bit i, which is much faster than i32
    else c.t = T::I;
    return c;
}

Node *Translator::declarator(const CType &base, bool param)
{
    Node *d = mk(Node::Decl, peek().line);
    d->type = base;
    d->k = {nullptr, nullptr};
    // Pointers are only supported as arrays
    while (accept("*")) d->type.array = true;
    d->op = expectId();
    if (accept("[")) {
        d->type.array = true;
        if (!is("]")) {
            d->k[1] = expr();
        }
        expect("]");
        if (is("[")) {
            throw Err{d->line, "Multi-dimensional arrays are not supported"};
        }
    }
    if (!param && accept("=")) {
        if (accept("{")) {
            Node *l = mk(Node::List, d->line);
            while (!accept("}")) {
                l->k << expr();
                if (!is("}")) {
                    expect(",");
                }
            }
            d->k[0] = l;
        } else {
            d->k[0] = expr();
        }
    }
    return d;
}

Node *Translator::decls(bool local)
{
    Node *n = mk(Node::Decls, peek().line);
    CType t = type(local);
    do {
        n->k << declarator(t, false);
    } while (accept(","));
    expect(";");
    return n;
}

Node *Translator::block()
{
    Node *b = mk(Node::Block, peek().line);
    while (!accept("}")) {
        if (peek().kind == Tok::End) {
            throw Err{peek().line, "Expected '}'"};
        }
        b->k << statement();
    }
    return b;
}

Node *Translator::statement()
{
    int line = peek().line;
    if (accept("{")) {
        return block();
    }
    if (accept("if")) {
        Node *n = mk(Node::If, line, "", {paren(), statement(), nullptr});
        if (accept("else")) {
            n->k[2] = statement();
        }
        return n;
    }
    if (accept("while")) {
        return mk(Node::While, line, "", {paren(), statement()});
    }
    if (accept("do")) {
        Node *body = statement();
        expect("while");
        Node *n = mk(Node::Do, line, "", {paren(), body});
        expect(";");
        return n;
    }
    if (accept("for")) {
        expect("(");
        Node *n = mk(Node::For, line, "", {nullptr, nullptr, nullptr, nullptr});
        if (isType()) {
            n->k[0] = decls(true);
        } else if (!accept(";")) {
            n->k[0] = mk(Node::Expr, line, "", {expr()});
            expect(";");
        }
        if (!is(";")) {
            n->k[1] = expr();
        }
        expect(";");
        if (!is(")")) {
            n->k[2] = expr();
        }
        expect(")");
        n->k[3] = statement();
        return n;
    }
    if (accept("switch")) {
        Node *v = paren();
        expect("{");
        return mk(Node::Switch, line, "", {v, block()});
    }
    if (accept("case")) {
        Node *n = mk(Node::Case, line, "", {expr()});
        expect(":");
        return n;
    }
    if (accept("default")) {
        expect(":");
        return mk(Node::Case, line);
    }
    if (accept("break")) {
        expect(";");
        return mk(Node::Break, line);
    }
    if (accept("continue")) {
        expect(";");
        return mk(Node::Continue, line);
    }
    if (accept("return")) {
        Node *n = mk(Node::Return, line, "", {is(";") ? nullptr : expr()});
        expect(";");
        return n;
    }
    if (accept(";")) {
        return mk(Node::Empty, line);
    }
    if (isType()) {
        return decls(true);
    }
    if (is("goto")) {
        throw Err{line, "goto is not supported"};
    }
    Node *n = mk(Node::Expr, line, "", {expr()});
    expect(";");
    return n;
}

Node *Translator::paren()
{
    expect("(");
    Node *e = expr();
    expect(")");
    return e;
}

Node *Translator::expr()
{
    static const QSet<QString> assignOps = {"=", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=", "<<=", ">>="};
    Node *c = binary(1);
    int line = peek().line;
    if (accept("?")) {
        Node *a = expr();
        expect(":");
        return mk(Node::Cond, line, "", {c, a, expr()});
    }
    if (peek().kind == Tok::Punct && assignOps.contains(peek().text)) {
        QString op = next().text;
        return mk(Node::Assign, line, op, {c, expr()});
    }
    return c;
}

Node *Translator::binary(int minPrec)
{
    Node *l = unary();
    for (;;) {
        int p = peek().kind == Tok::Punct ? binPrec.value(peek().text) : 0;
        if (p == 0 || p < minPrec) {
            return l;
        }
        Tok op = next();
        l = mk(Node::Binary, op.line, op.text, {l, binary(p + 1)});
    }
}

Node *Translator::unary()
{
    static const QSet<QString> ops = {"-", "+", "!", "~", "++", "--", "*", "&"};
    int line = peek().line;
    if (peek().kind == Tok::Punct && ops.contains(peek().text)) {
        QString op = next().text;
        if (op == "&") {
            throw Err{line, "Pointers are not supported"};
        }
        Node *x = unary();
        if (op == "+") {
            return x;
        }
        if (op == "-" && x->kind == Node::Num) {
            x->op = x->op.startsWith('-') ? x->op.mid(1) : "-" + x->op;
            return x;
        }
        if (op == "*") {
            return mk(Node::Index, line, "", {x, mk(Node::Num, line, "0")});
        }
        return mk(Node::Unary, line, op, {x});
    }
    if (accept("sizeof")) {
        if (is("(") && isType(1)) {
            next();
            Node *n = mk(Node::SizeofType, line);
            n->type = type(true);
            expect(")");
            return n;
        }
        return mk(Node::SizeofExpr, line, "", {unary()});
    }
    if (is("(") && isType(1)) {
        next();
        Node *n = mk(Node::Cast, line);
        n->type = type(true);
        if (is("*")) {
            throw Err{line, "Pointer casts are not supported"};
        }
        expect(")");
        n->k << unary();
        return n;
    }
    return postfix(primary());
}

Node *Translator::primary()
{
    Tok t = next();
    if (t.kind == Tok::Num) {
        return mk(Node::Num, t.line, t.text);
    }
    if (t.kind == Tok::Str && t.text.startsWith('\'')) {
        return mk(Node::Num, t.line, QString::number(charValue(t.text)));
    }
    if (t.kind == Tok::Str) {
        QString s = t.text.mid(1).chopped(1);
        while (peek().kind == Tok::Str && peek().text.startsWith('"')) s += next().text.mid(1).chopped(1);
        return mk(Node::Str, t.line, s);
    }
    if (t.kind == Tok::Id) {
        return mk(Node::Id, t.line, t.text);
    }
    if (t.text == "(") {
        Node *e = expr();
        expect(")");
        return e;
    }
    throw Err{t.line, t.kind == Tok::End ? "Unexpected end of code" : QString("Unexpected '%1'").arg(t.text)};
}

Node *Translator::postfix(Node *n)
{
    for (;;) {
        int line = peek().line;
        if (accept("[")) {
            n = mk(Node::Index, line, "", {n, expr()});
            expect("]");
        } else if (accept("(")) {
            if (n->kind != Node::Id) {
                throw Err{line, "Only named functions can be called"};
            }
            Node *c = mk(Node::Call, line, n->op);
            while (!accept(")")) {
                if (!c->k.isEmpty()) {
                    expect(",");
                }
                c->k << expr();
            }
            n = c;
        } else if (is("++") || is("--")) {
            n = mk(Node::PostInc, line, next().text, {n});
        } else if (is(".") || is("->")) {
            throw Err{line, "Structs are not supported"};
        } else {
            return n;
        }
    }
}

QString Translator::name(const QString &c)
{
    // Names that only differ in case would clash, and a name from the code never has a _ after its start
    QString l = lispForm(c);
    QStringList spellings = mIds.value(l).values();
    spellings.sort();
    if (mReserved.contains(l) || (c != c.toLower() && spellings.size() > 1)) {
        return l + "_" + QString::number(spellings.indexOf(c) + 1);
    }
    return l;
}

const CType *Translator::find(const QString &n)
{
    for (int i = mScopes.size() - 1; i >= 0; i--) {
        auto it = mScopes[i].constFind(n);
        if (it != mScopes[i].constEnd()) {
            return &it.value();
        }
    }
    return nullptr;
}

QList<Node *> Translator::params(Node *f)
{
    QList<Node *> p = f->k;
    if (!p.isEmpty() && p.last()->kind == Node::Block) {
        p.removeLast();
    }
    return p;
}

qint64 Translator::constant(Node *n)
{
    switch (n->kind) {
    case Node::Num:
        return qint64(numValue(n->op));
    case Node::Id:
        if (mDefines.contains(n->op)) {
            return constant(mDefines[n->op]);
        }
        break;
    case Node::SizeofType:
        return info(n->type.t).size;
    case Node::SizeofExpr: {
        Node *x = n->k[0];
        const CType *c = x->kind == Node::Id ? find(x->op) : nullptr;
        if (c && c->array) {
            return qint64(c->len) * info(c->t).size;
        }
        return info(ex(x).t).size;
    }
    case Node::Unary:
        if (n->op == "-") return -constant(n->k[0]);
        if (n->op == "!") return !constant(n->k[0]);
        if (n->op == "~") return ~constant(n->k[0]);
        break;
    case Node::Binary: {
        qint64 a = constant(n->k[0]), b = constant(n->k[1]);
        if (n->op == "+") return a + b;
        if (n->op == "-") return a - b;
        if (n->op == "*") return a * b;
        if (n->op == "/" && b != 0) return a / b;
        if (n->op == "%" && b != 0) return a % b;
        if (n->op == "<<") return a << b;
        if (n->op == ">>") return a >> b;
        if (n->op == "&") return a & b;
        if (n->op == "|") return a | b;
        if (n->op == "^") return a ^ b;
        if (n->op == "==") return a == b;
        if (n->op == "!=") return a != b;
        if (n->op == "<") return a < b;
        if (n->op == ">") return a > b;
        if (n->op == "<=") return a <= b;
        if (n->op == ">=") return a >= b;
        if (n->op == "&&") return a && b;
        if (n->op == "||") return a || b;
        break;
    }
    default:
        break;
    }
    throw Err{n->line, "Expected a constant"};
}

QString Translator::conv(const E &e, T t)
{
    if (e.t == t || t == T::Void) {
        return e.s;
    }
    if (e.t == T::Void) {
        throw Err{mLine, "A void value is used"};
    }
    // 0 is true in LispBM, only nil is false
    if (t == T::Bool) {
        return "(!= " + e.s + " 0)";
    }
    if (e.t == T::Bool) {
        return QString("(if %1 %2 %3)").arg(e.s, lit("1", t), lit("0", t));
    }
    if (isI(e.t) && t == T::I) {
        return e.s;
    }
    if (isNarrow(t)) {
        QString v = isI(e.t) ? e.s : "(to-i " + e.s + ")";
        if (t == T::U16) {
            return QString("(bitwise-and %1 65535)").arg(v);
        }
        // Sign extension
        int half = t == T::I8 ? 128 : 32768;
        return QString("(- (bitwise-and (+ %1 %2) %3) %2)").arg(v).arg(half).arg(2 * half - 1);
    }
    return QString("(%1 %2)").arg(info(t).conv, e.s);
}

E Translator::ex(Node *n)
{
    static const QHash<QString, QString> consts = {
        {"M_PI", "3.14159265"}, {"M_PI_2", "1.57079633"}, {"M_PI_4", "0.785398163"}, {"M_E", "2.71828183"}
    };

    mLine = n->line;
    switch (n->kind) {
    case Node::Num: {
        T t = numType(n->op);
        return {lit(n->op, t), t};
    }
    case Node::Id:
        if (const CType *c = find(n->op)) {
            if (c->array) {
                throw Err{n->line, QString("The array '%1' can only be indexed or passed to a function").arg(n->op)};
            }
            return {name(n->op), c->t};
        }
        if (n->op == "true" || n->op == "false") {
            return {n->op == "true" ? "t" : "nil", T::Bool};
        }
        if (consts.contains(n->op)) {
            return {consts[n->op], T::Float};
        }
        throw Err{n->line, QString("Unknown name '%1'").arg(n->op)};
    case Node::Str:
        throw Err{n->line, "Strings are only supported as printf formats"};
    case Node::Unary:
        return unaryEx(n);
    case Node::Binary:
        if (n->op == "&&" || n->op == "||") {
            return {QString("(%1 %2 %3)").arg(n->op == "&&" ? "and" : "or",
                                              as(n->k[0], T::Bool), as(n->k[1], T::Bool)), T::Bool};
        }
        return arith(n->op, ex(n->k[0]), ex(n->k[1]));
    case Node::Assign:
        return update(n->k[0], n->op.chopped(1), n->k[1]);
    case Node::PostInc: {
        if (n->k[0]->kind != Node::Id) {
            throw Err{n->line, "Only ++ and -- on variables are supported inside expressions"};
        }
        // The value before the update, converted as the update may have wrapped around
        E e = update(n->k[0], n->op.left(1), mOne);
        return {conv(arith(n->op == "++" ? "-" : "+", e, {"1", T::I}), e.t), e.t};
    }
    case Node::Cond: {
        QString c = as(n->k[0], T::Bool);
        E a = ex(n->k[1]), b = ex(n->k[2]);
        T t = a.t == T::Bool && b.t == T::Bool ? T::Bool : std::max({a.t, b.t, T::I});
        return {QString("(if %1 %2 %3)").arg(c, conv(a, t), conv(b, t)), t};
    }
    case Node::Call:
        return call(n);
    case Node::Index:
        return index(n);
    case Node::Cast:
        return {as(n->k[0], n->type.t), n->type.t};
    case Node::SizeofType:
    case Node::SizeofExpr:
        return {QString::number(constant(n)), T::I};
    default:
        throw Err{n->line, "Expected an expression"};
    }
}

E Translator::arith(const QString &op, E a, E b)
{
    static const QHash<QString, QString> names = {
        {"%", "mod"}, {"&", "bitwise-and"}, {"|", "bitwise-or"}, {"^", "bitwise-xor"},
        {"<<", "shl"}, {">>", "shr"}, {"==", "="}
    };
    bool cmp = QStringList({"==", "!=", "<", ">", "<=", ">="}).contains(op);
    if (cmp && a.t == T::Bool && b.t == T::Bool) {
        return {QString("(%1 %2 %3)").arg(op == "==" ? "eq" : "not-eq", a.s, b.s), T::Bool};
    }
    // C does arithmetic on small types as int, while LispBM keeps bytes as bytes
    if (a.t < T::I && (b.t < T::I || a.t == T::Bool)) {
        a = {conv(a, T::I), T::I};
    }
    if (b.t < T::I && (a.t < T::I || b.t == T::Bool)) {
        b = {conv(b, T::I), T::I};
    }
    // C promotes the small types to int
    T t = std::max(op == "<<" || op == ">>" ? a.t : std::max(a.t, b.t), T::I);
    return {QString("(%1 %2 %3)").arg(names.value(op, op), a.s, b.s), cmp ? T::Bool : t};
}

E Translator::unaryEx(Node *n)
{
    if (n->op == "!") {
        static const QHash<QString, QString> inverse = {
            {"<", ">="}, {">", "<="}, {"<=", ">"}, {">=", "<"}, {"==", "!="}, {"!=", "=="}
        };
        Node *x = n->k[0];
        if (x->kind == Node::Binary && inverse.contains(x->op)) {
            return arith(inverse[x->op], ex(x->k[0]), ex(x->k[1]));
        }
        if (x->kind == Node::Unary && x->op == "!") {
            return {as(x->k[0], T::Bool), T::Bool};
        }
        E e = ex(x);
        return {e.t == T::Bool ? "(not " + e.s + ")" : "(= " + e.s + " 0)", T::Bool};
    }
    if (n->op == "++" || n->op == "--") {
        return update(n->k[0], n->op.left(1), mOne);
    }
    E a = ex(n->k[0]);
    if (a.t < T::I) {
        a = {conv(a, T::I), T::I};
    }
    return {QString("(%1 %2)").arg(n->op == "-" ? "-" : "bitwise-not", a.s), a.t};
}

bool Translator::splitUpdate(Node *e, Node **target, QString *op, Node **rhs)
{
    if (e->kind == Node::Assign) {
        *target = e->k[0];
        *op = e->op.chopped(1);
        *rhs = e->k[1];
        return true;
    }
    if (e->kind == Node::PostInc || (e->kind == Node::Unary && (e->op == "++" || e->op == "--"))) {
        *target = e->k[0];
        *op = e->op.left(1);
        *rhs = mOne;
        return true;
    }
    return false;
}

QString Translator::newValue(const E &cur, const QString &op, Node *rhs)
{
    return op.isEmpty() ? as(rhs, cur.t) : conv(arith(op, cur, ex(rhs)), cur.t);
}

E Translator::update(Node *target, const QString &op, Node *rhs, bool stmt)
{
    if (target->kind != Node::Id && target->kind != Node::Index) {
        throw Err{target->line, "Only variables and array elements can be assigned"};
    }
    const CType *c = target->kind == Node::Id ? find(target->op) : nullptr;
    if (c && c->array) {
        if (!c->moved || (op != "+" && op != "-")) {
            throw Err{target->line, "Pointers can only be moved with ++, --, += and -="};
        }
        E o = {ofs(target->op), T::I};
        return {"(setq " + o.s + " " + newValue(o, op, rhs) + ")", T::I};
    }
    if (target->kind == Node::Id) {
        E cur = ex(target);
        return {"(setq " + cur.s + " " + newValue(cur, op, rhs) + ")", cur.t};
    }
    if (!stmt) {
        throw Err{target->line, "Assigning array elements is only supported as a statement"};
    }
    QString buf, off;
    E cur = index(target, &buf, &off);
    E v = {newValue(cur, op, rhs), cur.t};
    return {QString("(bufset-%1 %2 %3 %4)").arg(info(cur.t).buf, buf, off, conv(v, bufType(cur.t))), T::Void};
}

QString Translator::exStmt(Node *e)
{
    Node *target, *rhs;
    QString op;
    if (splitUpdate(e, &target, &op, &rhs)) {
        return update(target, op, rhs, true).s;
    }
    return ex(e).s;
}

E Translator::index(Node *n, QString *buf, QString *off)
{
    Node *a = n->k[0], *i = n->k[1];
    // The element index is the sum of the terms, from *p++, *(p + n), the offset of a moved pointer and p[i]
    QStringList terms;
    bool inc = a->kind == Node::PostInc || (a->kind == Node::Unary && (a->op == "++" || a->op == "--"));
    if (inc) {
        terms << ex(a).s;
        a = a->k[0];
    } else if (a->kind == Node::Binary && (a->op == "+" || a->op == "-")) {
        E e = ex(a->k[1]);
        terms << (a->op == "+" ? e.s : "(- " + e.s + ")");
        a = a->k[0];
    }
    const CType *c = a->kind == Node::Id ? find(a->op) : nullptr;
    if (!c || !c->array) {
        throw Err{n->line, "Only arrays and pointers can be indexed"};
    }
    if (c->moved && !inc) {
        terms.prepend(ofs(a->op));
    }

    T t = c->t;
    int size = info(t).size;
    qint64 k = 0;
    if (i->kind == Node::Num) {
        k = constant(i);
    } else {
        E e = ex(i);
        if (e.t == T::Bool || e.t == T::Float) {
            throw Err{n->line, "Array indexes must be integers"};
        }
        terms << e.s;
    }
    QString o;
    if (terms.isEmpty()) {
        o = QString::number(k * size);
    } else {
        if (k) {
            terms << QString::number(k);
        }
        QString e = terms.size() == 1 ? terms[0] : "(+ " + terms.join(" ") + ")";
        o = size == 1 ? e : QString("(* %1 %2)").arg(e).arg(size);
    }
    if (buf) {
        *buf = name(a->op);
        *off = o;
    }
    QString get = QString("(bufget-%1 %2 %3)").arg(info(t).buf, name(a->op), o);
    return {conv({get, t == T::I ? T::I32 : bufType(t)}, t), t};
}

E Translator::call(Node *n)
{
    static const QHash<QString, QString> math = {
        {"sin", "sin"}, {"cos", "cos"}, {"tan", "tan"}, {"asin", "asin"}, {"acos", "acos"}, {"atan", "atan"},
        {"atan2", "atan2"}, {"pow", "pow"}, {"exp", "exp"}, {"sqrt", "sqrt"}, {"log", "log"},
        {"log10", "log10"}, {"floor", "floor"}, {"ceil", "ceil"}, {"round", "round"}, {"fabs", "abs"}
    };

    if (n->op == "printf") {
        return printf(n);
    }

    if (Node *f = mFuncs.value(n->op)) {
        QStringList counts;
        for (Node *o : mFuncs.values(n->op)) {
            if (params(o).size() == n->k.size()) {
                f = o;
            }
            counts << QString::number(params(o).size());
        }
        counts.sort();
        QList<Node *> ps = params(f);
        if (ps.size() != n->k.size()) {
            throw Err{n->line, QString("'%1' takes %2 arguments").arg(n->op, counts.join(" or "))};
        }
        bool external = f->k.isEmpty() || f->k.last()->kind != Node::Block;
        QStringList s = {external ? lispForm(n->op) : name(n->op)};
        for (int i = 0; i < ps.size(); i++) {
            Node *a = n->k[i];
            if (!ps[i]->type.array) {
                s << as(a, ps[i]->type.t);
                continue;
            }
            const CType *c = a->kind == Node::Id ? find(a->op) : nullptr;
            if (!c || !c->array || c->t != ps[i]->type.t) {
                throw Err{a->line, QString("Argument %1 of '%2' must be an array of its type").arg(i + 1).arg(n->op)};
            }
            if (c->moved) {
                throw Err{a->line, "Pointers that are moved cannot be passed to functions"};
            }
            s << name(a->op);
        }
        return {"(" + s.join(" ") + ")", f->type.t};
    }

    // sinf and friends
    QString m = n->op.endsWith('f') && math.contains(n->op.chopped(1)) ? n->op.chopped(1) : n->op;
    if (math.contains(m)) {
        QStringList s = {math[m]};
        for (Node *a: n->k) {
            s << as(a, T::Float);
        }
        return {"(" + s.join(" ") + ")", T::Float};
    }
    if (n->op == "abs" && n->k.size() == 1) {
        E a = ex(n->k[0]);
        return {"(abs " + a.s + ")", a.t};
    }
    throw Err{n->line, QString("Unknown function '%1'. A declaration such as float %1(float x); calls the LispBM "
                               "function %2.").arg(n->op, lispForm(n->op))};
}

E Translator::printf(Node *n)
{
    if (n->k.isEmpty() || n->k[0]->kind != Node::Str) {
        throw Err{n->line, "printf needs a string literal as format"};
    }
    // print always ends the line
    QString f = n->k[0]->op;
    if (f.endsWith("\\n")) {
        f.chop(2);
    }

    QStringList parts;
    QString text;
    int arg = 1;
    for (int i = 0; i < f.size(); i++) {
        if (f[i] != '%') {
            text += f[i];
            continue;
        }
        if (f.mid(i, 2) == "%%") {
            text += '%';
            i++;
            continue;
        }
        int s = i;
        while (i < f.size() && !QString("diuxXfFeEgGcs").contains(f[i])) i++;
        if (i >= f.size() || arg >= n->k.size()) {
            throw Err{n->line, "printf format and arguments do not match"};
        }
        if (!text.isEmpty()) {
            parts << "\"" + text + "\"";
            text.clear();
        }
        QString spec = f.mid(s, i - s + 1).remove(QRegularExpression("[hljzt]"));
        Node *a = n->k[arg++];
        if (f[i] == 's') {
            if (a->kind != Node::Str) {
                throw Err{n->line, "%s is only supported with string literals"};
            }
            parts << "\"" + a->op + "\"";
        } else if (QString("fFeEgG").contains(f[i])) {
            parts << QString("(str-from-n %1 \"%2\")").arg(as(a, T::Float), spec);
        } else {
            E e = ex(a);
            parts << QString("(str-from-n %1 \"%2\")").arg(conv(e, std::max(e.t, T::I)), spec);
        }
    }
    if (!text.isEmpty() || parts.isEmpty()) {
        parts << "\"" + text + "\"";
    }
    return {"(print " + parts.join(" ") + ")", T::Void};
}

Lines Translator::decl(Node *d, bool global)
{
    CType c = d->type;
    QString n = name(d->op);
    QString head = (global ? "(define " : "(var ") + n + " ";
    Node *init = d->k[0];
    if (c.t == T::Void) {
        throw Err{d->line, "void variables are not supported"};
    }

    if (!c.array) {
        if (init && init->kind == Node::List) {
            throw Err{d->line, "Braces can only initialize arrays"};
        }
        Lines l = {head + (init ? as(init, c.t) : lit("0", c.t)) + ")"};
        declare(d->op, c);
        return l;
    }

    if (!info(c.t).buf[0]) {
        throw Err{d->line, "Arrays of 64-bit types are not supported"};
    }
    if (init && init->kind != Node::List) {
        throw Err{d->line, "Arrays can only be initialized with braces"};
    }
    c.len = d->k[1] ? int(constant(d->k[1])) : init ? int(init->k.size()) : 0;
    if (c.len <= 0) {
        throw Err{d->line, "Arrays need a size"};
    }
    declare(d->op, c);
    int size = info(c.t).size;
    Lines l = {head + QString("(bufcreate %1))").arg(c.len * size)};
    QStringList bytes = init ? initBytes(init, c.t, c.len) : QStringList();
    if (!bytes.isEmpty() && bytes.count("0") == bytes.size()) {
        return l;
    }
    if (!bytes.isEmpty()) {
        // A literal in a function is the same buffer on every call, so local arrays get a copy of it
        return global ? byteLiteral(head, bytes, ")") :
                        l + byteLiteral(QString("(bufcpy %1 0 ").arg(n), bytes, QString(" 0 %1)").arg(bytes.size()));
    }
    for (int i = 0; init && i < init->k.size(); i++) {
        l << QString("(bufset-%1 %2 %3 %4)").arg(info(c.t).buf, n).arg(i * size).arg(as(init->k[i], bufType(c.t)));
    }
    return l;
}

QStringList Translator::initBytes(Node *init, T t, int len)
{
    QStringList bytes;
    for (int i = 0; i < len; i++) {
        Node *e = init->k.value(i);
        quint64 u = 0;
        try {
            if (t == T::Float) {
                float f = !e ? 0.0f : e->kind == Node::Num ? float(numValue(e->op)) : float(constant(e));
                quint32 bits;
                memcpy(&bits, &f, 4);
                u = bits;
            } else if (e) {
                qint64 v = constant(e);
                u = t == T::Bool ? v != 0 : quint64(wrap(v, t));
            }
        } catch (const Err &) {
            return {};
        }
        // bufget reads big-endian
        for (int b = info(t).size - 1; b >= 0; b--) {
            bytes << QString::number((u >> (8 * b)) & 0xFF);
        }
    }
    return bytes;
}

QList<Lines> Translator::stmts(const QList<Node *> &list, bool tail)
{
    QList<Lines> out;
    for (int i = 0; i < list.size(); i++) {
        if (list[i]->kind == Node::Decls) {
            for (Node *d: list[i]->k) {
                for (const QString &l: decl(d, false)) {
                    out << Lines{l};
                }
            }
            continue;
        }
        Lines l = stmt(list[i], tail && i == list.size() - 1);
        if (!l.isEmpty()) {
            out << l;
        }
    }
    return out;
}

QList<Lines> Translator::scoped(Node *n, bool tail)
{
    mScopes << QHash<QString, CType>();
    QList<Lines> s = stmts(n->kind == Node::Block ? n->k : QList<Node *>{n}, tail);
    mScopes.removeLast();
    return s;
}

Lines Translator::stmt(Node *n, bool tail)
{
    switch (n->kind) {
    case Node::Block:
        return braces(scoped(n, tail));
    case Node::Expr:
        return {exStmt(n->k[0])};
    case Node::If: {
        Lines l = {"(if " + as(n->k[0], T::Bool)};
        attach(l, braces(scoped(n->k[1], tail)));
        if (n->k[2]) {
            attach(l, braces(scoped(n->k[2], tail)));
        }
        l.last() += ")";
        return l;
    }
    case Node::While:
        return loop("(loopwhile " + as(n->k[0], T::Bool), n->k[1], {});
    case Node::Do:
        return loop("(loopwhile t", n->k[1], {Lines{"(if " + as(mk(Node::Unary, n->line, "!", {n->k[0]}), T::Bool) + " (break))"}});
    case Node::For:
        return forLoop(n);
    case Node::Switch:
        return switchStmt(n, tail);
    case Node::Break:
        if (mCtx.isEmpty()) {
            throw Err{n->line, "break outside a loop"};
        }
        if (mCtx.last() == Ctx::Switch) {
            throw Err{n->line, "break is only supported at the end of a case"};
        }
        return {mCtx.last() == Ctx::Wrapped ? "(break 'brk)" : "(break)"};
    case Node::Continue:
        for (int i = mCtx.size() - 1; i >= 0; i--) {
            if (mCtx[i] == Ctx::Wrapped) {
                return {"(break)"};
            }
        }
        throw Err{n->line, "continue outside a loop"};
    case Node::Return: {
        Node *e = n->k[0];
        QString v = !e ? "" : mRet == T::Void ? ex(e).s : as(e, mRet);
        if (tail) {
            return v.isEmpty() ? Lines{} : Lines{v};
        }
        mNeedRet = true;
        return {v.isEmpty() ? "(return)" : "(return " + v + ")"};
    }
    case Node::Empty:
        return {};
    case Node::Case:
        throw Err{n->line, "case outside a switch"};
    default:
        throw Err{n->line, "Unsupported statement"};
    }
}

// if (c) continue; and the rest of the body is if (!c) { rest }, which needs no loop around the body
void Translator::dropContinue(QList<Node *> &b)
{
    for (int i = 0; i < b.size(); i++) {
        Node *s = b[i];
        if (s->kind != Node::If || s->k[2]) {
            continue;
        }
        Node *then = s->k[1];
        if (then->kind == Node::Block && then->k.size() == 1) {
            then = then->k[0];
        }
        if (then->kind != Node::Continue) {
            continue;
        }
        Node *rest = mk(Node::Block, s->line, "", b.mid(i + 1));
        dropContinue(rest->k);
        b = b.mid(0, i) << mk(Node::If, s->line, "", {mk(Node::Unary, s->line, "!", {s->k[0]}), rest, nullptr});
        return;
    }
}

Lines Translator::loop(const QString &head, Node *body, const QList<Lines> &after)
{
    if (body->kind == Node::Block) {
        dropContinue(body->k);
    }
    bool wrap = hasContinue(body);
    mCtx << (wrap ? Ctx::Wrapped : Ctx::Loop);
    QList<Lines> s = scoped(body, false);
    mCtx.removeLast();
    if (wrap) {
        // continue leaves an inner loop around the body and break leaves both
        Lines w = {"(if (eq (loopwhile t"};
        attach(w, braces(s << Lines{"(break)"}));
        w.last() += ") 'brk) (break))";
        s = {w};
    }
    Lines l = {head};
    attach(l, braces(s + after));
    l.last() += ")";
    return l;
}

Lines Translator::forLoop(Node *n)
{
    mScopes << QHash<QString, CType>();
    Node *init = n->k[0], *step = n->k[2], *body = n->k[3];
    auto cond = [&]() { return n->k[1] ? as(n->k[1], T::Bool) : QString("t"); };

    Node *d = init && init->kind == Node::Decls && init->k.size() == 1 ? init->k[0] : nullptr;
    Node *target = nullptr, *rhs = nullptr;
    QString op;
    Lines l;
    if (d && !d->type.array && d->k[0] && step && splitUpdate(step, &target, &op, &rhs) &&
            target->kind == Node::Id && target->op == d->op) {
        QString start = as(d->k[0], d->type.t);
        declare(d->op, d->type);
        QString c = cond();
        l = loop(QString("(loopfor %1 %2 %3 %4").arg(name(d->op), start, c, newValue(ex(target), op, rhs)), body, {});
    } else {
        QList<Lines> pre;
        if (init) {
            pre = init->kind == Node::Decls ? stmts(QList<Node *>{init}, false) : QList<Lines>{Lines{exStmt(init->k[0])}};
        }
        QString c = cond();
        QList<Lines> after;
        if (step) {
            after << Lines{exStmt(step)};
        }
        l = braces(pre << loop("(loopwhile " + c, body, after));
    }
    mScopes.removeLast();
    return l;
}

Lines Translator::switchStmt(Node *n, bool tail)
{
    struct Group {
        int line;
        QStringList tests;
        QList<Node *> body;
    };

    E v = ex(n->k[0]);
    QList<Lines> out;
    if (n->k[0]->kind != Node::Id) {
        QString tmp = QString("sw_%1").arg(mTmp++);
        out << Lines{"(var " + tmp + " " + v.s + ")"};
        v.s = tmp;
    }

    QList<Group> groups;
    for (Node *s: n->k[1]->k) {
        if (s->kind == Node::Case) {
            if (groups.isEmpty() || !groups.last().body.isEmpty()) {
                groups << Group{s->line, {}, {}};
            }
            groups.last().tests << (s->k.isEmpty() ? "t" : arith("==", v, ex(s->k[0])).s);
        } else if (groups.isEmpty()) {
            throw Err{s->line, "Code before the first case"};
        } else {
            groups.last().body << s;
        }
    }

    Lines c = {"(cond"};
    Lines def;
    mCtx << Ctx::Switch;
    for (int i = 0; i < groups.size(); i++) {
        Group &g = groups[i];
        bool returns = !g.body.isEmpty() && g.body.last()->kind == Node::Return;
        if (!dropBreak(g.body) && !returns && i < groups.size() - 1) {
            throw Err{g.line, "Fall-through between cases is not supported"};
        }
        QString test = g.tests.contains("t") ? "t" : g.tests.size() == 1 ? g.tests[0] : "(or " + g.tests.join(" ") + ")";
        Lines clause = {"(" + test};
        mScopes << QHash<QString, CType>();
        attach(clause, braces(stmts(g.body, tail)));
        mScopes.removeLast();
        clause.last() += ")";
        // Without fall-through the order does not matter, but cond needs the default last
        for (const QString &line: clause) {
            (test == "t" ? def : c) << "    " + line;
        }
    }
    mCtx.removeLast();
    c += def;
    c.last() += ")";
    out << c;
    return braces(out);
}

Lines Translator::functionDef(Node *f)
{
    mScopes << QHash<QString, CType>();
    mRet = f->type.t;
    mNeedRet = false;
    QStringList ps;
    QList<Lines> s;
    for (Node *p: params(f)) {
        CType c = p->type;
        c.moved = c.array && movesPointer(f->k.last(), p->op);
        declare(p->op, c);
        ps << name(p->op);
        if (c.moved) {
            s << Lines{"(var " + ofs(p->op) + " 0)"};
        }
    }
    Lines body = braces(s + stmts(f->k.last()->k, true));
    mScopes.removeLast();
    Lines l = {QString("(%1 %2 (%3)").arg(mNeedRet ? "defunret" : "defun", name(f->op), ps.join(" "))};
    attach(l, body);
    l.last() += ")";
    return l;
}

QList<Item> Translator::run(const QString &src)
{
    for (unsigned int i = 0; i < lbmc_num_builtins; i++) {
        mReserved << lbmc_builtins[i].name;
    }
    // Library functions and the names the loop macros bind
    mReserved += {"print", "loopfor", "loopwhile", "looprange", "loopforeach", "break", "return", "defun",
                  "defunret", "def", "res", "rst", "sleep", "abs", "sin", "cos", "tan", "asin", "acos", "atan",
                  "atan2", "pow", "exp", "sqrt", "log", "log10", "floor", "ceil", "round", "true", "false"};
    mOne = mk(Node::Num, 0, "1");
    mToks = lex(vescPrototypes, 0);
    program();
    // Their parameter names are not in the code, so they must not cause renames
    mIds.clear();
    mToks = preprocess(lex(src, 1));
    mPos = 0;
    QList<Node *> nodes = program();

    mScopes = {QHash<QString, CType>()};
    QList<Item> items;
    for (Node *n: nodes) {
        Item it{n->line, n->kind == Node::Func, {}};
        if (it.func) {
            it.lines = functionDef(n);
        } else if (n->kind == Node::Define) {
            E e = ex(n->k[0]);
            mScopes[0][n->op] = CType{e.t};
            it.lines << "(define " + name(n->op) + " " + e.s + ")";
        } else {
            for (Node *d: n->k) {
                it.lines += decl(d, true);
            }
        }
        items << it;
    }
    return items;
}

// Places the items on the lines from first to last that they came from, so that the code around keeps its line
// numbers. Items that do not fit there continue on the last line.
Lines fit(const QList<Item> &items, int first, int last)
{
    Lines out;
    for (int i = first; i <= last; i++) {
        out << "";
    }
    int pos = 0;
    for (const Item &it: items) {
        pos = qMax(pos, it.line - first);
        for (const QString &l: it.lines) {
            if (pos < out.size()) {
                out[pos++] = l;
            } else {
                out.last() += " " + l.trimmed();
            }
        }
    }
    return out;
}

QString format(const QList<Item> &items)
{
    Lines out;
    bool lastFunc = false;
    for (const Item &it: items) {
        if (!out.isEmpty() && (it.func || lastFunc)) {
            out << "";
        }
        lastFunc = it.func;
        out += it.lines;
    }
    return out.join("\n") + "\n";
}

}

CToLisp CToLisp::translate(const QString &c)
{
    CToLisp res;
    try {
        res.lisp = format(Translator().run(c));
    } catch (const Err &e) {
        res.error = e.msg;
        res.errorLine = e.line;
    }
    return res;
}

CToLisp CToLisp::expandBlocks(const QString &code)
{
    CToLisp res;
    Lines lines = code.split('\n');
    // All blocks are one translation unit, with the C code on the lines it has in the file
    Lines c;
    QList<QPair<int, int>> blocks;
    int begin = -1;
    for (int i = 0; i < lines.size(); i++) {
        QString t = lines[i].trimmed();
        if (t == "@VESC_C_BEGIN" || t == "@VESC_C_END") {
            if ((t == "@VESC_C_BEGIN") != (begin < 0)) {
                res.error = t == "@VESC_C_END" ? "@VESC_C_END without @VESC_C_BEGIN" : "@VESC_C_BEGIN inside a C block";
                res.errorLine = i + 1;
                return res;
            }
            if (begin < 0) {
                begin = i;
            } else {
                blocks << qMakePair(begin, i);
                begin = -1;
            }
            c << "";
        } else {
            c << (begin >= 0 ? lines[i] : "");
        }
    }
    if (begin >= 0) {
        res.error = "@VESC_C_BEGIN without @VESC_C_END";
        res.errorLine = begin + 1;
        return res;
    }
    if (blocks.isEmpty()) {
        res.lisp = code;
        return res;
    }

    try {
        QList<Item> items = Translator().run(c.join('\n'));
        for (const auto &b: blocks) {
            QList<Item> inBlock;
            for (const Item &it: items) {
                if (it.line > b.first && it.line <= b.second) {
                    inBlock << it;
                }
            }
            res.blocks << Block{b.first + 1, format(inBlock)};
            Lines out = fit(inBlock, b.first + 1, b.second + 1);
            for (int i = 0; i < out.size(); i++) {
                lines[b.first + i] = out[i];
            }
        }
        res.lisp = lines.join('\n');
    } catch (const Err &e) {
        res.error = e.msg;
        res.errorLine = e.line;
    }
    return res;
}
