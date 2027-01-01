#pragma once
#include "checker_stmt.h"

inline void Checker::check_stmt(Node* s) {
    std::string k = s->k;
    if (k == "import") {
        s->ty = Tnew("void");
    } else if (k == "annassign") {
        Ty* aty = _ann_ty(s->ann, s->line);
        if (s->has_expr) {
            Ty* ety = check_expr(s->f["expr"]);
            unify(aty, ety, s->line, "type mismatch in declaration of '" + s->name + "'");
        }
        define(s->name, aty, s->line, s->has_expr);
        s->ty = aty;
    } else if (k == "assign") {
        Ty* ety = check_expr(s->f["expr"]);
        define(s->name, ety, s->line);
        s->ty = ety;
    } else if (k == "augassign") {
        Ty* cur = nullptr;
        Node* tgt = s->f.count("target") ? s->f["target"] : nullptr;
        if (tgt && tgt->k == "attr") {
            Ty* ot = deref(check_expr(tgt->f["obj"]));
            if (ot->kind != "class") throw PvError("field augmented assignment requires an object, got " + show_ty(ot), s->line);
            auto& fields = classes[ot->cls]->fields;
            bool found = false;
            for (auto& fl : fields) if (std::get<0>(fl) == tgt->name) { cur = std::get<1>(fl); found = true; }
            if (!found) throw PvError("class '" + show_ty(ot) + "' has no field '" + tgt->name + "'", s->line);
        } else if (tgt && tgt->k == "index") {
            Ty* oty = deref(check_expr(tgt->f["obj"]));
            Ty* ity = check_expr(tgt->f["idx"]);
            if (oty->kind == "list") { unify(ity, Tnew("int"), s->line, "list index must be int"); cur = oty->elem; }
            else if (oty->kind == "dict") { unify(oty->elem, ity, s->line, "dict key type mismatch"); cur = oty->val; }
            else throw PvError("index augmented assignment requires a list or dict, got " + show_ty(oty), s->line);
        } else {
            cur = lookup(s->name, s->line);
        }
        Ty* ety = check_expr(s->f["expr"]);
        Ty* rty = _binop_type(s->op, cur, ety, s->line);
        unify(cur, rty, s->line, "type mismatch in '" + s->op + "=' assignment");
        s->ty = rty;
    } else if (k == "attrassign") {
        Ty* ot = deref(check_expr(s->f["obj"]));
        if (ot->kind != "class") throw PvError("field assignment requires an object, got " + show_ty(ot), s->line);
        bool found = false;
        Ty* fty = nullptr;
        for (auto& fl : classes[ot->cls]->fields) if (std::get<0>(fl) == s->name) { fty = std::get<1>(fl); found = true; }
        if (!found) throw PvError("class '" + show_ty(ot) + "' has no field '" + s->name + "'", s->line);
        unify(fty, check_expr(s->f["expr"]), s->line, "field '" + s->name + "' type mismatch");
        s->ty = Tnew("void");
    } else if (k == "indexassign") {
        Ty* oty = deref(check_expr(s->f["obj"]));
        Ty* ity = check_expr(s->f["idx"]);
        Ty* vty = check_expr(s->f["expr"]);
        if (oty->kind == "list") {
            // unify(T(int), ity) note: Python unify(ity,int) order messages differ; keep expected-first
            unify(Tnew("int"), ity, s->line, "list index must be int");
            unify(oty->elem, vty, s->line, "list element type mismatch");
        } else if (oty->kind == "dict") {
            unify(oty->elem, ity, s->line, "dict key type mismatch");
            unify(oty->val, vty, s->line, "dict value type mismatch");
        } else {
            throw PvError("index assignment requires a list or dict, got " + show_ty(oty), s->line);
        }
        s->ty = Tnew("void");
    } else if (k == "exprstmt") {
        s->ty = check_expr(s->f["expr"]);
    } else if (k == "if") {
        auto before = definite;
        std::vector<std::set<std::string>> results;
        for (auto& pr : s->pairs) {
            definite = before;
            unify(Tnew("bool"), check_expr(pr.first), pr.first->line, "condition must be bool");
            check_block(pr.second->child);
            results.push_back(definite);
        }
        if (!s->child2.empty()) {
            definite = before;
            check_block(s->child2[0]->child);
            results.push_back(definite);
        } else {
            results.push_back(before);
        }
        auto joined = results.empty() ? before : results[0];
        for (size_t i = 1; i < results.size(); i++) {
            std::set<std::string> inter;
            for (auto& x : joined) if (results[i].count(x)) inter.insert(x);
            joined = inter;
        }
        definite = joined;
        s->ty = Tnew("void");
    } else if (k == "try") {
        auto before = definite;
        check_block(s->child);
        auto body_def = definite;
        static const std::set<std::string> KINDS = {"Overflow","DivZero","Bounds","Assert","Io","Runtime"};
        auto joined = body_def;
        std::set<std::string> all_vars;
        for (size_t hi = 0; hi < s->child2.size(); hi++) {
            Node* h = s->child2[hi];
            if (!h->name.empty() && !KINDS.count(h->name))
                throw PvError("unknown error kind '" + h->name + "' (expected one of Overflow, DivZero, Bounds, Assert, Io, Runtime)", h->line);
            if (h->name.empty() && hi != s->child2.size() - 1)
                throw PvError("catch-all except clause must be the last handler", h->line);
            definite = before;
            if (!h->name2.empty()) {
                define(h->name2, Tnew("str"), s->line);
                all_vars.insert(h->name2);
            }
            check_block(h->child);
            std::set<std::string> inter;
            for (auto& x : joined) if (definite.count(x)) inter.insert(x);
            joined = inter;
        }
        definite = joined;
        for (auto& v : all_vars) if (!before.count(v)) definite.erase(v);
        for (auto& v : before) definite.insert(v);
        s->ty = Tnew("void");
    } else if (k == "match") {
        Ty* mt = deref(check_expr(s->f["expr"]));
        if (mt->kind != "enum") throw PvError("match requires an enum value, got " + show_ty(mt), s->line);
        auto& einfo = enums[mt->cls];
        std::map<std::string, std::pair<int, std::vector<std::pair<std::string,Ty*>>>> vmap;
        for (size_t i = 0; i < einfo.variants.size(); i++) vmap[einfo.variants[i].first] = {(int)i, einfo.variants[i].second};
        auto before = definite;
        std::set<std::string> covered;
        bool has_wild = false;
        std::vector<std::set<std::string>> case_defs;
        std::vector<Node*> resolved;
        std::set<std::string> all_bindings;
        for (auto& pr : s->pairs) {
            Node* pat = pr.first;
            Node* blk = pr.second;
            definite = before;
            Node* res = nullptr;
            if (pat->k == "wild") {
                has_wild = true;
            } else {
                auto eqv = _resolve_enum_parts(pat->strs);
                std::string eq = eqv.first, vname = eqv.second;
                if (eq.empty() && pat->strs.size() == 1) eq = mt->cls;
                if (eq != mt->cls) throw PvError("pattern enum mismatch: matching " + show_ty(mt) + " but pattern is for a different enum", s->line);
                auto vit = vmap.find(vname);
                if (vit == vmap.end()) throw PvError("enum '" + show_ty(mt) + "' has no variant '" + vname + "'", s->line);
                covered.insert(vname);
                auto& fields = vit->second.second;
                if (pat->strs2.size() != fields.size())
                    throw PvError("pattern for variant '" + vname + "' binds " + std::to_string(pat->strs2.size()) + " name(s), variant takes " + std::to_string(fields.size()), s->line);
                res = new_node("resolved", s->line);
                res->aux = vit->second.first;
                for (size_t bi = 0; bi < pat->strs2.size(); bi++) {
                    define(pat->strs2[bi], copy_ty(fields[bi].second), s->line);
                    all_bindings.insert(pat->strs2[bi]);
                    res->strs.push_back(pat->strs2[bi]);
                    res->rfields.push_back({fields[bi].first, fields[bi].second, s->line});
                }
            }
            resolved.push_back(res);
            check_block(blk->child);
            case_defs.push_back(definite);
        }
        if (!has_wild && covered.size() != vmap.size()) {
            std::vector<std::string> missing;
            for (auto& kv : vmap) if (!covered.count(kv.first)) missing.push_back(kv.first);
            throw PvError("non-exhaustive match: missing variant(s) " + join_strs(missing, ", ") + " (add cases or a '_' wildcard)", s->line);
        }
        auto joined = case_defs.empty() ? before : case_defs[0];
        for (size_t i = 1; i < case_defs.size(); i++) {
            std::set<std::string> inter;
            for (auto& x : joined) if (case_defs[i].count(x)) inter.insert(x);
            joined = inter;
        }
        definite = joined;
        for (auto& v : all_bindings) if (!before.count(v)) definite.erase(v);
        for (auto& v : before) definite.insert(v);
        s->child2 = resolved;
        s->ty = Tnew("void");
    } else if (k == "scope") {
        check_block(s->child);
        s->ty = Tnew("void");
    } else if (k == "while") {
        unify(Tnew("bool"), check_expr(s->f["cond"]), s->f["cond"]->line, "while condition must be bool");
        auto before = definite;
        check_block(s->child);
        definite = before;
        s->ty = Tnew("void");
    } else if (k == "for") {
        Ty* ety = _iter_elem(s->f["it"], s->line);
        auto before = definite;
        define(s->name, ety, s->aux);
        check_block(s->child);
        definite = before;
        s->ty = Tnew("void");
    } else if (k == "return") {
        if (s->has_expr) {
            Ty* ety = check_expr(s->f["expr"]);
            s->ty = ety;
            if (!cur_func.empty() && cur_node) {
                cur_node->aux |= 2;
                unify(cur_ret_ty, ety, s->line, "return type mismatch in '" + cur_func + "'");
            }
        } else {
            s->ty = Tnew("void");
        }
    } else if (k == "break" || k == "continue" || k == "pass") {
        s->ty = Tnew("void");
    } else {
        throw PvError("internal: unknown statement " + k, s->line);
    }
}

inline Ty* Checker::check_expr(Node* e) {
    Ty* result = nullptr;
    std::string k = e->k;
    if (k == "int") result = Tnew("int");
    else if (k == "float") result = Tnew("float");
    else if (k == "bool") result = Tnew("bool");
    else if (k == "str" || k == "strlit") result = Tnew("str");
    else if (k == "fstr") {
        for (auto* part : e->child) {
            if (part->k != "strlit") {
                Ty* pt = deref(check_expr(part));
                if (pt->kind == "void" || pt->kind == "range")
                    throw PvError("f-string part has no printable value", part->line);
            }
        }
        result = Tnew("str");
    } else if (k == "name") {
        result = lookup(e->name, e->line);
    } else if (k == "dictlit") {
        Ty* kt = Tnew("var"); Ty* vt = Tnew("var");
        for (auto& pr : e->pairs) {
            unify(kt, check_expr(pr.first), pr.first->line, "dict key type mismatch");
            unify(vt, check_expr(pr.second), pr.second->line, "dict value type mismatch");
        }
        result = Tnew("dict", kt, vt);
    } else if (k == "compr") {
        Ty* elem = _iter_elem(e->f["it"], e->line);
        auto before = definite;
        define(e->name, elem, e->aux);
        Ty* et = check_expr(e->f["expr"]);
        if (e->f.count("cond")) unify(Tnew("bool"), check_expr(e->f["cond"]), e->f["cond"]->line, "comprehension condition must be bool");
        definite = before;
        result = Tnew("list", et);
    } else if (k == "list") {
        Ty* elem = Tnew("var");
        for (auto* el : e->child) unify(elem, check_expr(el), el->line, "list elements must all have the same type");
        result = Tnew("list", elem);
    } else if (k == "unary") {
        Ty* et = check_expr(e->f["e"]);
        if (e->op == "not") {
            unify(Tnew("bool"), et, e->line, "'not' requires a bool operand");
            result = Tnew("bool");
        } else {
            std::string kk = deref(et)->kind;
            if (kk == "str" || kk == "list" || kk == "bool")
                throw PvError("unary '-' requires a numeric operand", e->line);
            result = et;
        }
    } else if (k == "tryop") {
        Ty* et = deref(check_expr(e->f["e"]));
        if (et->kind != "result") throw PvError("'?' requires a Result value", e->line);
        if (!cur_ret_ty) throw PvError("'?' may only be used inside a function returning Result[...]", e->line);
        Ty* rt = deref(cur_ret_ty);
        if (rt->kind != "result") throw PvError("'?' requires the enclosing function to return Result[...]", e->line);
        unify(rt->elem, et->elem, e->line, "'?' Ok type does not match the function Result type");
        unify(rt->val, et->val, e->line, "'?' Err type does not match the function Result type");
        result = et->elem;
    } else if (k == "await") {
        Ty* et = deref(check_expr(e->f["e"]));
        if (et->kind != "task") throw PvError("'await' requires a task value (call an async function first)", e->line);
        result = et->elem;
    } else if (k == "binop") {
        Ty* lt = check_expr(e->f["l"]);
        Ty* rt = check_expr(e->f["r"]);
        result = _binop_type(e->op, lt, rt, e->line);
    } else if (k == "slice") {
        Ty* ot = deref(check_expr(e->f["obj"]));
        for (auto* pn : {"start", "stop", "step"}) {
            auto it = e->f.find(pn);
            if (it != e->f.end()) unify(Tnew("int"), check_expr(it->second), it->second->line, "slice bounds must be int");
        }
        if (ot->kind == "list") result = Tnew("list", ot->elem);
        else if (ot->kind == "str") result = Tnew("str");
        else if (ot->kind == "var") {
            Ty* elem = Tnew("var");
            ot->link = Tnew("list", elem);
            result = Tnew("list", elem);
        } else throw PvError("value of type " + show_ty(ot) + " cannot be sliced", e->line);
    } else if (k == "index") {
        Ty* ot = deref(check_expr(e->f["obj"]));
        Ty* ity = check_expr(e->f["idx"]);
        if (ot->kind == "dict") {
            unify(ot->elem, ity, e->line, "dict key type mismatch");
            result = ot->val;
        } else if (ot->kind == "list") {
            unify(Tnew("int"), ity, e->line, "index must be int");
            result = ot->elem;
        } else if (ot->kind == "str") {
            unify(Tnew("int"), ity, e->line, "index must be int");
            result = Tnew("str");
        } else if (ot->kind == "var") {
            Ty* elem = Tnew("var");
            ot->link = Tnew("list", elem);
            unify(Tnew("int"), ity, e->line, "index must be int");
            result = elem;
        } else {
            throw PvError("value of type " + show_ty(ot) + " is not indexable", e->line);
        }
    } else if (k == "attr") {
        Node* obj = e->f["obj"];
        std::string eq = obj->k == "name" ? _resolve_enum_name(obj->name) : "";
        if (!eq.empty()) {
            auto& variants = enums[eq].variants;
            int found_idx = -1;
            std::vector<std::pair<std::string,Ty*>> found_fields;
            for (size_t i = 0; i < variants.size(); i++)
                if (variants[i].first == e->name) { found_idx = (int)i; found_fields = variants[i].second; }
            if (found_idx < 0)
                throw PvError("enum '" + show_ty(Tnew("enum", nullptr, nullptr, eq)) + "' has no variant '" + e->name + "'", e->line);
            if (!found_fields.empty())
                throw PvError("variant '" + e->name + "' takes " + std::to_string(found_fields.size()) + " payload value(s); construct it as " + eq.substr(eq.rfind('.') == std::string::npos ? 0 : eq.rfind('.') + 1) + "." + e->name + "(...)", e->line);
            e->enum_variant_qual = eq;
            e->enum_variant_idx = found_idx;
            result = Tnew("enum", nullptr, nullptr, eq);
        } else if (obj->k == "name" && cur_aliases.count(obj->name)) {
            auto target = cur_aliases[obj->name];
            if (target.first == "builtin") {
                auto cit = MODULE_CONSTANTS.find(target.second);
                if (cit != MODULE_CONSTANTS.end() && cit->second.count(e->name)) result = Tnew("float");
                else throw PvError("module '" + target.second + "' has no constant '" + e->name + "'", e->line);
            } else {
                throw PvError("module '" + target.second + "' has no constant '" + e->name + "' (call it as " + obj->name + "." + e->name + "(...))", e->line);
            }
        } else {
            Ty* ot = deref(check_expr(obj));
            if (ot->kind != "class")
                throw PvError("attribute access requires an object, got " + show_ty(ot) + " (module constants like math.pi are the exception)", e->line);
            bool found = false;
            for (auto& fl : classes[ot->cls]->fields) if (std::get<0>(fl) == e->name) { result = std::get<1>(fl); found = true; }
            if (!found) throw PvError("class '" + show_ty(ot) + "' has no field '" + e->name + "'", e->line);
        }
    } else if (k == "method") {
        result = _check_method(e);
    } else if (k == "call") {
        result = _check_call(e);
    } else {
        throw PvError("internal: unknown expression " + k, e->line);
    }
    e->ty = result;
    return result;
}
