#pragma once
#include "ast.h"

struct Parser {
    std::vector<Tok> toks;
    size_t pos = 0;
    explicit Parser(std::vector<Tok> t) : toks(std::move(t)) {}
    Tok& peek(size_t off = 0) {
        size_t i = std::min(pos + off, toks.size() - 1);
        return toks[i];
    }
    bool at(const std::string& v) { return peek().val == v; }
    bool at_name(const std::string& v) { return peek().type == "NAME" && peek().val == v; }
    Tok advance() {
        Tok t = peek();
        if (pos < toks.size() - 1) pos++;
        return t;
    }
    bool accept(const std::string& v) { if (at(v)) { advance(); return true; } return false; }
    bool accept_name(const std::string& v) { if (at_name(v)) { advance(); return true; } return false; }
    Tok expect(const std::string& v) {
        if (!at(v)) { Tok t = peek(); throw PvError("expected '" + v + "' but found '" + t.val + "'", t.line); }
        return advance();
    }
    Tok expect_name(const std::string& what = "a name") {
        Tok t = peek();
        if (t.type != "NAME") throw PvError("expected " + what + " but found '" + t.val + "'", t.line);
        return advance();
    }
    void expect_newline() {
        if (accept("\n")) return;
        Tok t = peek();
        if (t.type == "EOF" || t.type == "DEDENT") return;
        throw PvError("expected end of line but found '" + t.val + "'", t.line);
    }

    std::vector<Node*> parse_program() {
        std::vector<Node*> stmts;
        while (peek().type != "EOF") {
            if (accept("\n")) continue;
            stmts.push_back(parse_stmt(true));
        }
        return stmts;
    }

    Ann* parse_type() {
        Tok t = expect_name("a type name");
        std::string name = t.val;
        if (name == "list") {
            expect("[");
            Ann* inner = parse_type();
            expect("]");
            Ann* a = new_ann("list"); a->a = inner; return a;
        }
        if (name == "dict") {
            expect("[");
            Ann* kt = parse_type();
            expect(",");
            Ann* vt = parse_type();
            expect("]");
            Ann* a = new_ann("dict"); a->a = kt; a->b = vt; return a;
        }
        if (name == "Result") {
            expect("[");
            Ann* okt = parse_type();
            expect(",");
            Ann* errt = parse_type();
            expect("]");
            Ann* a = new_ann("result"); a->a = okt; a->b = errt; return a;
        }
        if (name == "Task") {
            expect("[");
            Ann* inner = parse_type();
            expect("]");
            Ann* a = new_ann("task"); a->a = inner; return a;
        }
        if ((name == "int" || name == "float" || name == "bool" || name == "str" || name == "void") && !at(".")) {
            Ann* a = new_ann(name); a->parts = {name}; return a;
        }
        std::vector<std::string> parts = {name};
        while (accept(".")) parts.push_back(expect_name("a type name after '.'").val);
        if (at("[")) {
            advance();
            Ann* a = new_ann("generic");
            a->parts = parts;
            while (true) {
                a->args.push_back(parse_type());
                if (!accept(",")) break;
            }
            expect("]");
            return a;
        }
        if (parts.size() == 1) { Ann* a = new_ann("class"); a->parts = parts; return a; }
        Ann* a = new_ann("qclass"); a->parts = parts; return a;
    }

    std::vector<Node*> parse_suite() {
        std::vector<Node*> body;
        if (accept("\n")) {
            if (peek().type != "INDENT") throw PvError("expected an indented block", peek().line);
            advance();
            while (peek().type != "DEDENT" && peek().type != "EOF") {
                if (accept("\n")) continue;
                body.push_back(parse_stmt(false));
            }
            if (peek().type == "DEDENT") advance();
            return body;
        }
        body.push_back(parse_simple_stmt());
        return body;
    }

    Node* parse_stmt(bool top) {
        Tok t = peek();
        if (at_name("async")) {
            if (!top) throw PvError("async functions must be defined at the top level", t.line);
            advance();
            if (!at_name("def")) throw PvError("expected 'def' after 'async'", t.line);
            Node* fd = parse_funcdef();
            fd->is_async = true;
            return fd;
        }
        if (at_name("scope")) {
            advance();
            expect(":");
            Node* n = new_node("scope", t.line);
            n->child = parse_suite();
            return n;
        }
        if (at_name("def")) {
            if (!top) throw PvError("Pyvor v0.1: functions must be defined at the top level", t.line);
            return parse_funcdef();
        }
        if (at_name("trait")) {
            if (!top) throw PvError("traits must be defined at the top level", t.line);
            return parse_traitdef();
        }
        if (at_name("impl")) {
            if (!top) throw PvError("impl blocks must be at the top level", t.line);
            return parse_impldef();
        }
        if (at_name("enum")) {
            if (!top) throw PvError("enums must be defined at the top level", t.line);
            return parse_enumdef();
        }
        if (at_name("extern")) {
            if (!top) throw PvError("extern declarations must be at the top level", t.line);
            return parse_externdef();
        }
        if (at_name("class")) {
            if (!top) throw PvError("Pyvor v0.1: classes must be defined at the top level", t.line);
            return parse_classdef();
        }
        if (at_name("import")) {
            if (!top) throw PvError("Pyvor v0.1: imports must be at the top level", t.line);
            advance();
            std::vector<std::string> parts = {expect_name("a module name after 'import'").val};
            while (accept(".")) parts.push_back(expect_name("a module name after '.'").val);
            std::string alias;
            if (accept_name("as")) alias = expect_name("an import alias after 'as'").val;
            expect_newline();
            Node* n = new_node("import", t.line);
            n->name = join_strs(parts, ".");
            n->name2 = alias;
            return n;
        }
        if (at_name("try")) return parse_try();
        if (at_name("match")) return parse_match();
        if (at_name("if")) return parse_if();
        if (at_name("while")) {
            advance();
            Node* cond = parse_expr();
            expect(":");
            Node* n = new_node("while", t.line);
            n->f["cond"] = cond;
            n->child = parse_suite();
            return n;
        }
        if (at_name("for")) {
            advance();
            Tok var = expect_name("a loop variable");
            if (!accept_name("in")) throw PvError("expected 'in' in for statement", peek().line);
            Node* it = parse_expr();
            expect(":");
            Node* n = new_node("for", t.line);
            n->name = var.val; n->aux = var.line;
            n->f["it"] = it;
            n->child = parse_suite();
            return n;
        }
        return parse_simple_stmt();
    }

    Node* parse_try() {
        Tok t = advance();
        expect(":");
        std::vector<Node*> body = parse_suite();
        std::vector<Node*> handlers;
        while (at_name("except")) {
            Tok et = advance();
            std::string kind, var;
            if (accept_name("as")) {
                var = expect_name("an exception variable name after 'as'").val;
            } else if (peek().type == "NAME") {
                kind = advance().val;
                if (accept_name("as")) var = expect_name("an exception variable name after 'as'").val;
            }
            expect(":");
            Node* h = new_node("handler", et.line);
            h->name = kind; h->name2 = var;
            h->child = parse_suite();
            handlers.push_back(h);
        }
        if (handlers.empty()) throw PvError("try must have at least one except clause", t.line);
        Node* n = new_node("try", t.line);
        n->child = body;
        n->child2 = handlers;
        return n;
    }

    Node* parse_pattern() {
        if (accept_name("_")) return new_node("wild", peek().line);
        Node* n = new_node("variant", peek().line);
        n->strs.push_back(expect_name("a pattern").val);
        while (accept(".")) n->strs.push_back(expect_name("a variant name after '.'").val);
        if (accept("(")) {
            if (!at(")")) {
                while (true) {
                    n->strs2.push_back(expect_name("a binding name").val);
                    if (!accept(",")) break;
                }
            }
            expect(")");
        }
        return n;
    }

    Node* parse_match() {
        Tok t = advance();
        Node* expr = parse_expr();
        expect(":");
        if (!accept("\n")) throw PvError("match body must be an indented block", peek().line);
        if (peek().type != "INDENT") throw PvError("expected an indented match body", peek().line);
        advance();
        Node* n = new_node("match", t.line);
        n->f["expr"] = expr;
        while (peek().type != "DEDENT" && peek().type != "EOF") {
            if (accept("\n")) continue;
            if (!accept_name("case")) throw PvError("expected 'case' in match body", peek().line);
            Node* pat = parse_pattern();
            expect(":");
            Node* blk = new_node("block", pat->line);
            blk->child = parse_suite();
            n->pairs.push_back({pat, blk});
        }
        if (peek().type == "DEDENT") advance();
        return n;
    }

    Node* parse_if() {
        Tok t = advance();
        Node* n = new_node("if", t.line);
        while (true) {
            Node* cond = parse_expr();
            expect(":");
            Node* blk = new_node("block", cond->line);
            blk->child = parse_suite();
            n->pairs.push_back({cond, blk});
            if (at_name("elif")) { advance(); continue; }
            break;
        }
        if (accept_name("else")) {
            expect(":");
            Node* blk = new_node("block", t.line);
            blk->child = parse_suite();
            n->child2.push_back(blk);
        }
        return n;
    }

    std::vector<Param> parse_params() {
        expect("(");
        std::vector<Param> params;
        if (!at(")")) {
            while (true) {
                Tok p = expect_name("a parameter name");
                Ann* ann = nullptr;
                if (accept(":")) ann = parse_type();
                params.push_back({p.val, ann, p.line});
                if (!accept(",")) break;
            }
        }
        expect(")");
        return params;
    }

    std::vector<std::string> parse_tparams_opt() {
        std::vector<std::string> out;
        if (accept("<")) {
            while (true) {
                out.push_back(expect_name("a type parameter name").val);
                if (!accept(",")) break;
            }
            expect(">");
        }
        return out;
    }

    std::vector<std::string> parse_needs_opt() {
        std::vector<std::string> needs;
        if (accept_name("needs")) {
            expect("{");
            if (!at("}")) {
                while (true) {
                    needs.push_back(expect_name("a capability name (io, fs, os, random, time)").val);
                    if (!accept(",")) break;
                }
            }
            expect("}");
        }
        return needs;
    }

    Node* parse_funcdef() {
        Tok t = advance();
        Tok name = expect_name("a function name");
        Node* n = new_node("funcdef", t.line);
        n->name = name.val;
        n->strs = parse_tparams_opt();
        n->params = parse_params();
        if (accept("->")) n->retann = parse_type();
        n->needs = parse_needs_opt();
        expect(":");
        n->child = parse_suite();
        return n;
    }

    Node* parse_externdef() {
        Tok t = advance();
        if (!accept_name("fn")) throw PvError("expected 'fn' after 'extern'", peek().line);
        Tok name = expect_name("a function name");
        Node* n = new_node("externdef", t.line);
        n->name = name.val;
        n->params = parse_params();
        if (accept("->")) n->retann = parse_type();
        n->name2 = name.val;
        if (accept("=")) {
            Tok tok = peek();
            if (tok.type != "STRING") throw PvError("expected a C symbol string after '=' in extern declaration", tok.line);
            advance();
            n->name2 = tok.val;
        }
        expect_newline();
        return n;
    }

    Node* parse_classdef() {
        Tok t = advance();
        Tok name = expect_name("a class name");
        Node* n = new_node("classdef", t.line);
        n->name = name.val;
        n->strs = parse_tparams_opt();
        if (accept("(")) {
            std::string base = expect_name("a base class name").val;
            while (accept(".")) base += "." + expect_name("a base class name after '.'").val;
            if (accept("[")) {
                while (true) {
                    n->targs.push_back(parse_type());
                    if (!accept(",")) break;
                }
                expect("]");
            }
            expect(")");
            n->name2 = base;
        }
        expect(":");
        if (!accept("\n")) throw PvError("class body must be an indented block", peek().line);
        if (peek().type != "INDENT") throw PvError("expected an indented class body", peek().line);
        advance();
        while (peek().type != "DEDENT" && peek().type != "EOF") {
            if (accept("\n")) continue;
            if (at_name("def")) {
                n->child.push_back(parse_funcdef());
            } else {
                Node* item = parse_simple_stmt();
                if (item->k != "annassign")
                    throw PvError("class body may only contain field declarations (name: type [= value]) and methods", item->line);
                n->child.push_back(item);
            }
        }
        if (peek().type == "DEDENT") advance();
        return n;
    }

    Node* parse_enumdef() {
        Tok t = advance();
        Tok name = expect_name("an enum name");
        expect(":");
        if (!accept("\n")) throw PvError("enum body must be an indented block", peek().line);
        if (peek().type != "INDENT") throw PvError("expected an indented enum body", peek().line);
        advance();
        Node* n = new_node("enumdef", t.line);
        n->name = name.val;
        while (peek().type != "DEDENT" && peek().type != "EOF") {
            if (accept("\n")) continue;
            Tok vtok = expect_name("a variant name");
            Node* v = new_node("variant", vtok.line);
            v->name = vtok.val;
            if (accept(":")) {
                if (!accept("\n")) throw PvError("enum variant payload must be an indented block", peek().line);
                if (peek().type != "INDENT") throw PvError("expected an indented payload block", peek().line);
                advance();
                while (peek().type != "DEDENT" && peek().type != "EOF") {
                    if (accept("\n")) continue;
                    Node* item = parse_simple_stmt();
                    if (item->k != "annassign" || item->has_expr)
                        throw PvError("enum payload fields are declarations (name: type)", item->line);
                    v->fields.push_back({item->name, item->ann, item->line});
                }
                if (peek().type == "DEDENT") advance();
            } else if (peek().type == "NEWLINE") {
                advance();
            }
            n->child.push_back(v);
        }
        if (peek().type == "DEDENT") advance();
        return n;
    }

    Node* parse_traitdef() {
        Tok t = advance();
        Tok name = expect_name("a trait name");
        expect(":");
        if (!accept("\n")) throw PvError("trait body must be an indented block", peek().line);
        if (peek().type != "INDENT") throw PvError("expected an indented trait body", peek().line);
        advance();
        Node* n = new_node("traitdef", t.line);
        n->name = name.val;
        while (peek().type != "DEDENT" && peek().type != "EOF") {
            if (accept("\n")) continue;
            if (!accept_name("def")) throw PvError("trait body may only contain method signatures", peek().line);
            Tok mname = expect_name("a method name");
            Node* m = new_node("traitsig", mname.line);
            m->name = mname.val;
            if (accept("<")) {
                while (true) {
                    m->strs.push_back(expect_name("a type parameter name").val);
                    if (!accept(",")) break;
                }
                expect(">");
            }
            m->params = parse_params();
            if (accept("->")) m->retann = parse_type();
            expect_newline();
            n->child.push_back(m);
        }
        if (peek().type == "DEDENT") advance();
        return n;
    }

    Node* parse_impldef() {
        Tok t = advance();
        std::vector<std::string> tparts = {expect_name("a trait name").val};
        while (accept(".")) tparts.push_back(expect_name("a trait name after '.'").val);
        if (!accept_name("for")) throw PvError("expected 'for' in impl declaration", peek().line);
        std::vector<std::string> cparts = {expect_name("a class name").val};
        while (accept(".")) cparts.push_back(expect_name("a class name after '.'").val);
        expect(":");
        if (!accept("\n")) throw PvError("impl body must be an indented block", peek().line);
        if (peek().type != "INDENT") throw PvError("expected an indented impl body", peek().line);
        advance();
        Node* n = new_node("impldef", t.line);
        n->name = join_strs(tparts, ".");
        n->name2 = join_strs(cparts, ".");
        while (peek().type != "DEDENT" && peek().type != "EOF") {
            if (accept("\n")) continue;
            if (!at_name("def")) throw PvError("impl body may only contain methods", peek().line);
            n->child.push_back(parse_funcdef());
        }
        if (peek().type == "DEDENT") advance();
        return n;
    }

    Node* parse_simple_stmt() {
        Tok t = peek();
        if (at_name("return")) {
            advance();
            Node* n = new_node("return", t.line);
            if (at("\n") || peek().type == "EOF" || peek().type == "DEDENT") {
                accept("\n");
                n->has_expr = false;
                return n;
            }
            n->f["expr"] = parse_expr();
            n->has_expr = true;
            expect_newline();
            return n;
        }
        if (at_name("break") || at_name("continue") || at_name("pass")) {
            advance();
            Node* n = new_node(t.val, t.line);
            expect_newline();
            return n;
        }
        static const std::set<std::string> NO_ANN = {"if","while","for","def","return","elif","else","in","and","or","not"};
        if (t.type == "NAME" && peek(1).val == ":" && !NO_ANN.count(t.val)) {
            Tok name_tok = advance();
            advance();
            Ann* ann = parse_type();
            Node* n = new_node("annassign", t.line);
            n->name = name_tok.val;
            n->ann = ann;
            n->aux = name_tok.line;
            if (accept("=")) { n->f["expr"] = parse_expr(); n->has_expr = true; }
            expect_newline();
            return n;
        }
        Node* e = parse_expr();
        if (at("=") || peek().val == "+=" || peek().val == "-=" || peek().val == "*=" ||
            peek().val == "/=" || peek().val == "%=" || peek().val == "//=") {
            Tok op_tok = advance();
            Node* val = parse_expr();
            expect_newline();
            if (op_tok.val == "=") {
                if (e->k == "name") {
                    Node* n = new_node("assign", t.line); n->name = e->name; n->f["expr"] = val; return n;
                }
                if (e->k == "index") {
                    Node* n = new_node("indexassign", t.line);
                    n->f["obj"] = e->f["obj"]; n->f["idx"] = e->f["idx"]; n->f["expr"] = val; return n;
                }
                if (e->k == "attr") {
                    Node* n = new_node("attrassign", t.line);
                    n->f["obj"] = e->f["obj"]; n->name = e->name; n->f["expr"] = val; return n;
                }
                throw PvError("invalid assignment target", t.line);
            }
            std::string aop = op_tok.val.substr(0, op_tok.val.size() - 1);
            if (e->k == "name") {
                Node* n = new_node("augassign", t.line);
                n->name = e->name; n->op = aop; n->f["expr"] = val; return n;
            }
            if (e->k == "attr" || e->k == "index") {
                Node* n = new_node("augassign", t.line);
                n->f["target"] = e; n->op = aop; n->f["expr"] = val; return n;
            }
            throw PvError("augmented assignment target must be a variable, attribute or index", t.line);
        }
        expect_newline();
        Node* n = new_node("exprstmt", t.line);
        n->f["expr"] = e;
        return n;
    }

    Node* parse_expr() { return parse_or(); }
    Node* parse_or() {
        Node* left = parse_and();
        while (at_name("or")) {
            Tok t = advance();
            Node* right = parse_and();
            Node* n = new_node("binop", t.line); n->op = "or"; n->f["l"] = left; n->f["r"] = right; left = n;
        }
        return left;
    }
    Node* parse_and() {
        Node* left = parse_not();
        while (at_name("and")) {
            Tok t = advance();
            Node* right = parse_not();
            Node* n = new_node("binop", t.line); n->op = "and"; n->f["l"] = left; n->f["r"] = right; left = n;
        }
        return left;
    }
    Node* parse_not() {
        if (at_name("not")) {
            Tok t = advance();
            Node* n = new_node("unary", t.line); n->op = "not"; n->f["e"] = parse_not(); return n;
        }
        return parse_comparison();
    }
    Node* parse_comparison() {
        Node* left = parse_add();
        static const std::set<std::string> CMPS = {"==","!=","<","<=",">",">="};
        Node* result = nullptr;
        Node* prev = left;
        while (CMPS.count(peek().val)) {
            Tok t = advance();
            Node* right = parse_add();
            Node* n = new_node("binop", t.line); n->op = t.val; n->f["l"] = prev; n->f["r"] = right;
            if (!result) result = n;
            else { Node* a = new_node("binop", t.line); a->op = "and"; a->f["l"] = result; a->f["r"] = n; result = a; }
            prev = right;
        }
        return result ? result : left;
    }
    Node* parse_add() {
        Node* left = parse_mul();
        while (at("+") || at("-")) {
            Tok t = advance();
            Node* right = parse_mul();
            Node* n = new_node("binop", t.line); n->op = t.val; n->f["l"] = left; n->f["r"] = right; left = n;
        }
        return left;
    }
    Node* parse_mul() {
        Node* left = parse_unary();
        while (peek().val == "*" || peek().val == "/" || peek().val == "//" || peek().val == "%") {
            Tok t = advance();
            Node* right = parse_unary();
            Node* n = new_node("binop", t.line); n->op = t.val; n->f["l"] = left; n->f["r"] = right; left = n;
        }
        return left;
    }
    Node* parse_unary() {
        if (at_name("await")) {
            Tok t = advance();
            Node* n = new_node("await", t.line); n->f["e"] = parse_unary(); return n;
        }
        if (at("-")) {
            Tok t = advance();
            Node* n = new_node("unary", t.line); n->op = "-"; n->f["e"] = parse_unary(); return n;
        }
        if (at("+")) { advance(); return parse_unary(); }
        return parse_postfix();
    }
    std::vector<Node*> parse_args() {
        expect("(");
        std::vector<Node*> args;
        if (!at(")")) {
            while (true) {
                args.push_back(parse_expr());
                if (!accept(",")) break;
            }
        }
        expect(")");
        return args;
    }
    Node* parse_postfix() {
        Node* e = parse_atom();
        while (true) {
            Tok t = peek();
            if (at("(")) {
                Node* n = new_node("call", t.line);
                n->f["fn"] = e;
                n->child = parse_args();
                e = n;
            } else if (at("[")) {
                advance();
                Node* start = nullptr;
                if (!at(":")) start = parse_expr();
                if (accept(":")) {
                    Node* stop = nullptr;
                    Node* step = nullptr;
                    if (!at(":") && !at("]")) stop = parse_expr();
                    if (accept(":") && !at("]")) step = parse_expr();
                    expect("]");
                    Node* n = new_node("slice", t.line);
                    n->f["obj"] = e;
                    if (start) n->f["start"] = start;
                    if (stop) n->f["stop"] = stop;
                    if (step) n->f["step"] = step;
                    e = n;
                } else {
                    expect("]");
                    Node* n = new_node("index", t.line);
                    n->f["obj"] = e; n->f["idx"] = start;
                    e = n;
                }
            } else if (at(".")) {
                advance();
                Tok meth = expect_name("a method name after '.'");
                if (at("(")) {
                    Node* n = new_node("method", t.line);
                    n->f["obj"] = e; n->name = meth.val;
                    n->child = parse_args();
                    e = n;
                } else {
                    Node* n = new_node("attr", t.line);
                    n->f["obj"] = e; n->name = meth.val;
                    e = n;
                }
            } else if (at("?")) {
                Tok qt = advance();
                Node* n = new_node("tryop", qt.line);
                n->f["e"] = e;
                e = n;
            } else break;
        }
        return e;
    }
    Node* parse_fragment(const std::string& text, int line) {
        auto toks = lex_pyvor(text);
        Parser sub(toks);
        Node* e = sub.parse_expr();
        return e;
    }
    Node* parse_atom() {
        Tok t = peek();
        if (t.type == "INT") { advance(); Node* n = new_node("int", t.line); n->iv = t.iv; return n; }
        if (t.type == "FLOAT") { advance(); Node* n = new_node("float", t.line); n->fv = t.fv; return n; }
        if (t.type == "STRING") {
            advance();
            if (!t.is_f) { Node* n = new_node("str", t.line); n->name = t.val; return n; }
            Node* n = new_node("fstr", t.line);
            const std::string& text = t.val;
            size_t pos = 0;
            while (pos < text.size()) {
                size_t ob = text.find('{', pos);
                size_t cb = ob == std::string::npos ? ob : text.find('}', ob);
                if (ob == std::string::npos || cb == std::string::npos) {
                    std::string lit = text.substr(pos);
                    if (!lit.empty()) { Node* ln = new_node("strlit", t.line); ln->name = lit; n->child.push_back(ln); }
                    break;
                }
                if (ob > pos) { Node* ln = new_node("strlit", t.line); ln->name = text.substr(pos, ob - pos); n->child.push_back(ln); }
                std::string frag = text.substr(ob + 1, cb - ob - 1);
                n->child.push_back(parse_fragment(frag, t.line));
                pos = cb + 1;
            }
            return n;
        }
        if (t.type == "NAME") {
            if (t.val == "True") { advance(); Node* n = new_node("bool", t.line); n->bv = true; return n; }
            if (t.val == "False") { advance(); Node* n = new_node("bool", t.line); n->bv = false; return n; }
            if (t.val == "None") throw PvError("None is not part of Pyvor v0.1; use a typed value instead", t.line);
            advance();
            Node* n = new_node("name", t.line); n->name = t.val; return n;
        }
        if (accept("(")) {
            Node* e = parse_expr();
            expect(")");
            return e;
        }
        if (at("{")) {
            Tok ht = advance();
            Node* n = new_node("dictlit", ht.line);
            if (!at("}")) {
                while (true) {
                    Node* kk = parse_expr();
                    expect(":");
                    Node* vv = parse_expr();
                    n->pairs.push_back({kk, vv});
                    if (!accept(",")) break;
                    if (at("}")) break;
                }
            }
            expect("}");
            return n;
        }
        if (accept("[")) {
            if (accept("]")) return new_node("list", t.line);
            Node* first = parse_expr();
            if (accept_name("for")) {
                Tok var = expect_name("a comprehension variable");
                if (!accept_name("in")) throw PvError("expected 'in' in comprehension", peek().line);
                Node* it = parse_expr();
                Node* cond = nullptr;
                if (accept_name("if")) cond = parse_expr();
                expect("]");
                Node* n = new_node("compr", t.line);
                n->name = var.val; n->aux = var.line;
                n->f["expr"] = first; n->f["it"] = it;
                if (cond) n->f["cond"] = cond;
                return n;
            }
            Node* n = new_node("list", t.line);
            n->child.push_back(first);
            while (accept(",")) {
                if (at("]")) break;
                n->child.push_back(parse_expr());
            }
            expect("]");
            return n;
        }
        throw PvError("expected an expression but found '" + t.val + "'", t.line);
    }
};

static std::vector<Node*> parse_source_cpp(const std::string& src) {
    Parser p(lex_pyvor(src));
    return p.parse_program();
}
