#pragma once
#include "checker_expr.h"

inline Ty* Checker::_check_method(Node* e) {
    Node* obj = e->f["obj"];
    std::string name = e->name;
    int line = e->line;
    // enum construction via method node: Enum.Variant(...)
    {
        std::string eq;
        std::string vname;
        if (obj->k == "name") { eq = _resolve_enum_name(obj->name); vname = name; }
        else if (obj->k == "attr" && obj->f["obj"] && obj->f["obj"]->k == "name") {
            auto pr = _resolve_enum_parts({obj->f["obj"]->name, obj->name, name});
            eq = pr.first; vname = pr.second;
        }
        if (!eq.empty()) {
            auto& variants = enums[eq].variants;
            int idx = -1;
            std::vector<std::pair<std::string,Ty*>> fields;
            for (size_t i = 0; i < variants.size(); i++)
                if (variants[i].first == vname) { idx = (int)i; fields = variants[i].second; }
            if (idx < 0) throw PvError("enum '" + eq.substr(eq.rfind('.') == std::string::npos ? 0 : eq.rfind('.') + 1) + "' has no variant '" + vname + "'", line);
            if (e->child.size() != fields.size())
                throw PvError("variant '" + vname + "' takes " + std::to_string(fields.size()) + " argument(s), got " + std::to_string(e->child.size()), line);
            for (size_t i = 0; i < e->child.size(); i++)
                unify(fields[i].second, check_expr(e->child[i]), e->child[i]->line, "payload type mismatch in variant '" + vname + "'");
            e->enum_variant_qual = eq;
            e->enum_variant_idx = idx;
            return Tnew("enum", nullptr, nullptr, eq);
        }
    }
    if (obj->k == "name" && cur_aliases.count(obj->name)) {
        auto target = cur_aliases[obj->name];
        if (target.first == "builtin") return _check_module_method(target.second, name, e->child, line, e);
        return _check_user_member(target.second, name, e->child, line, e);
    }
    Ty* ot = deref(check_expr(obj));
    auto arity = [&](size_t n) {
        if (e->child.size() != n) throw PvError("method '" + name + "' takes " + std::to_string(n) + " argument(s), got " + std::to_string(e->child.size()), line);
    };
    if (ot->kind == "trait") {
        auto& tmethods = traits[ot->cls].methods;
        auto it = tmethods.find(name);
        if (it == tmethods.end()) throw PvError("trait '" + show_ty(ot) + "' has no method '" + name + "'", line);
        if (e->child.size() != it->second.param_tys.size())
            throw PvError("method '" + name + "' takes " + std::to_string(it->second.param_tys.size()) + " argument(s), got " + std::to_string(e->child.size()), line);
        if (!it->second.tparams.empty()) {
            std::map<std::string,Ty*> subst;
            for (size_t i = 0; i < e->child.size(); i++) {
                Ty* aty = check_expr(e->child[i]);
                _solve_tparam(it->second.param_tys[i], aty, subst, e->child[i]->line);
            }
            for (auto& tp : it->second.tparams) if (!subst.count(tp)) subst[tp] = Tnew("int");
            e->trait_insts.clear();
            auto iit = trait_impls.find(ot->cls);
            if (iit != trait_impls.end())
                for (auto& cq : iit->second) e->trait_insts[cq] = _instantiate_trait_method(cq, name, it->second.tparams, subst, line);
            return _subst_ty(it->second.ret_ty, subst);
        }
        for (size_t i = 0; i < e->child.size(); i++)
            unify(copy_ty(it->second.param_tys[i]), check_expr(e->child[i]), e->child[i]->line, "argument type mismatch in method '" + name + "'");
        return copy_ty(it->second.ret_ty);
    }
    if (ot->kind == "result") {
        if (name == "is_ok" || name == "is_err") { arity(0); return Tnew("bool"); }
        if (name == "ok") { arity(0); return ot->elem; }
        if (name == "err") { arity(0); return ot->val; }
        if (name == "unwrap_or") { arity(1); unify(ot->elem, check_expr(e->child[0]), line, "unwrap_or default type mismatch"); return ot->elem; }
        throw PvError("unknown Result method '" + name + "' (supported: is_ok, is_err, ok, err, unwrap_or)", line);
    }
    if (ot->kind == "class") {
        auto found = _lookup_method(ot->cls, name);
        if (!found.second) throw PvError("class '" + show_ty(ot) + "' has no method '" + name + "'", line);
        auto* minfo = found.second;
        if (e->child.size() != minfo->param_tys.size())
            throw PvError("method '" + name + "' takes " + std::to_string(minfo->param_tys.size()) + " argument(s), got " + std::to_string(e->child.size()), line);
        if (!minfo->node->strs.empty()) {
            std::map<std::string,Ty*> subst;
            for (size_t i = 0; i < e->child.size(); i++) {
                Ty* aty = check_expr(e->child[i]);
                _solve_tparam(minfo->param_tys[i], aty, subst, e->child[i]->line);
            }
            for (auto& tp : minfo->node->strs) if (!subst.count(tp)) subst[tp] = Tnew("int");
            e->trait_insts.clear();
            e->trait_insts[found.first] = _instantiate_trait_method(found.first, name, minfo->node->strs, subst, line);
            return _subst_ty(minfo->ret_ty, subst);
        }
        for (size_t i = 0; i < e->child.size(); i++)
            unify(minfo->param_tys[i], check_expr(e->child[i]), e->child[i]->line, "argument type mismatch in method '" + name + "'");
        return minfo->ret_ty;
    }
    if (ot->kind == "dict") {
        if (name == "get") { arity(1); unify(ot->elem, check_expr(e->child[0]), line, "dict.get key type mismatch"); return ot->val; }
        if (name == "contains") { arity(1); unify(ot->elem, check_expr(e->child[0]), line, "dict.contains key type mismatch"); return Tnew("bool"); }
        if (name == "remove") { arity(1); unify(ot->elem, check_expr(e->child[0]), line, "dict.remove key type mismatch"); return Tnew("bool"); }
        if (name == "keys") { arity(0); return Tnew("list", ot->elem); }
        if (name == "values") { arity(0); return Tnew("list", ot->val); }
        if (name == "set") {
            arity(2);
            unify(ot->elem, check_expr(e->child[0]), line, "dict.set key type mismatch");
            unify(ot->val, check_expr(e->child[1]), line, "dict.set value type mismatch");
            return Tnew("void");
        }
        throw PvError("unknown dict method '" + name + "' (supported: get, contains, remove, keys, values, set)", line);
    }
    if (ot->kind == "list" && (name == "pop" || name == "insert" || name == "remove" || name == "index" || name == "count" || name == "reserve")) {
        if (name == "pop") { arity(0); return ot->elem; }
        if (name == "reserve") { arity(1); unify(Tnew("int"), check_expr(e->child[0]), line, "reserve capacity must be int"); return Tnew("void"); }
        if (name == "insert") {
            arity(2);
            unify(Tnew("int"), check_expr(e->child[0]), line, "insert index must be int");
            unify(ot->elem, check_expr(e->child[1]), line, "insert value type mismatch");
            return Tnew("void");
        }
        if (name == "remove") { arity(1); unify(ot->elem, check_expr(e->child[0]), line, "remove value type mismatch"); return Tnew("bool"); }
        if (name == "index") { arity(1); unify(ot->elem, check_expr(e->child[0]), line, "index value type mismatch"); return Tnew("int"); }
        if (name == "count") { arity(1); unify(ot->elem, check_expr(e->child[0]), line, "count value type mismatch"); return Tnew("int"); }
    }
    if (name == "append") {
        arity(1);
        Ty* aty = check_expr(e->child[0]);
        if (ot->kind == "var") {
            Ty* elem = Tnew("var");
            ot->link = Tnew("list", elem);
            ot = deref(ot);
        }
        if (ot->kind != "list") throw PvError("'append' is only for lists, got " + show_ty(ot), line);
        unify(ot->elem, aty, line, "appended value type mismatch");
        return Tnew("void");
    }
    if (name == "upper" || name == "lower" || name == "strip") {
        arity(0);
        unify(Tnew("str"), ot, line, "'" + name + "' is only for str");
        return Tnew("str");
    }
    if (name == "replace") {
        arity(2);
        unify(Tnew("str"), ot, line, "'replace' is only for str");
        for (auto* a : e->child) unify(Tnew("str"), check_expr(a), a->line, "'replace' arguments must be str");
        return Tnew("str");
    }
    if (name == "split") {
        arity(1);
        unify(Tnew("str"), ot, line, "'split' is only for str");
        unify(Tnew("str"), check_expr(e->child[0]), e->child[0]->line, "'split' separator must be str");
        return Tnew("list", Tnew("str"));
    }
    if (name == "join") {
        arity(1);
        unify(Tnew("str"), ot, line, "'join' argument must be str");
        Ty* aty = deref(check_expr(e->child[0]));
        if (aty->kind == "var") { aty->link = Tnew("list", Tnew("str")); }
        else unify(Tnew("list", Tnew("str")), aty, e->child[0]->line, "'join' argument must be list[str]");
        return Tnew("str");
    }
    throw PvError("unknown method '" + name + "' (supported: append, upper, lower, strip, replace, split, join)", line);
}

inline Ty* Checker::_check_call(Node* e) {
    Node* fn = e->f["fn"];
    int line = e->line;
    if (fn->k != "name") {
        // enum construction via attr fn: Enum.Variant(...) (parenthesized) or module.Enum.Variant(...)
        {
            std::string eq, vname;
            if (fn->k == "attr" && fn->f["obj"] && fn->f["obj"]->k == "name") {
                eq = _resolve_enum_name(fn->f["obj"]->name);
                vname = fn->name;
            } else if (fn->k == "attr" && fn->f["obj"] && fn->f["obj"]->k == "attr" && fn->f["obj"]->f["obj"] && fn->f["obj"]->f["obj"]->k == "name") {
                auto pr = _resolve_enum_parts({fn->f["obj"]->f["obj"]->name, fn->f["obj"]->name, fn->name});
                eq = pr.first; vname = pr.second;
            }
            if (!eq.empty()) {
                auto& variants = enums[eq].variants;
                int idx = -1;
                std::vector<std::pair<std::string,Ty*>> fields;
                for (size_t i = 0; i < variants.size(); i++)
                    if (variants[i].first == vname) { idx = (int)i; fields = variants[i].second; }
                if (idx < 0) throw PvError("enum '" + eq + "' has no variant '" + vname + "'", line);
                if (e->child.size() != fields.size())
                    throw PvError("variant '" + vname + "' takes " + std::to_string(fields.size()) + " argument(s), got " + std::to_string(e->child.size()), line);
                for (size_t i = 0; i < e->child.size(); i++)
                    unify(fields[i].second, check_expr(e->child[i]), e->child[i]->line, "payload type mismatch in variant '" + vname + "'");
                e->enum_variant_qual = eq;
                e->enum_variant_idx = idx;
                return Tnew("enum", nullptr, nullptr, eq);
            }
        }
        if (fn->k == "attr" && fn->f["obj"] && fn->f["obj"]->k == "name" && cur_aliases.count(fn->f["obj"]->name)) {
            auto target = cur_aliases[fn->f["obj"]->name];
            if (target.first == "user") return _check_user_member(target.second, fn->name, e->child, line, e);
            throw PvError("a module constant cannot be called", line);
        }
        check_expr(fn);
        throw PvError("only named functions and module functions can be called in Pyvor", line);
    }
    std::string name = fn->name;
    if (name == "assert") {
        if (e->child.size() < 1 || e->child.size() > 2) throw PvError("assert() takes 1 or 2 arguments", line);
        _require_cap("io", line, "assert()");
        unify(Tnew("bool"), check_expr(e->child[0]), e->child[0]->line, "assert() condition must be bool");
        if (e->child.size() == 2) unify(Tnew("str"), check_expr(e->child[1]), e->child[1]->line, "assert() message must be str");
        return Tnew("void");
    }
    if (name == "assert_eq" || name == "assert_ne") {
        if (e->child.size() != 2) throw PvError(name + "() takes exactly 2 arguments", line);
        _require_cap("io", line, name + "()");
        Ty* lt = check_expr(e->child[0]);
        Ty* rt = check_expr(e->child[1]);
        unify_numeric(lt, rt, line);
        return Tnew("void");
    }
    if (name == "flush") {
        if (!e->child.empty()) throw PvError("flush() takes no arguments", line);
        return Tnew("void");
    }
    if (name == "abs") {
        if (e->child.size() != 1) throw PvError("abs() takes exactly 1 argument", line);
        Ty* at = deref(check_expr(e->child[0]));
        if (at->kind == "float") return Tnew("float");
        if (at->kind == "int" || at->kind == "var") return Tnew("int");
        throw PvError("abs() argument must be int or float, got " + show_ty(at), line);
    }
    if (name == "Ok" || name == "Err") {
        if (e->child.size() != 1) throw PvError(name + "() takes exactly 1 argument", line);
        Ty* at = check_expr(e->child[0]);
        if (deref(at)->kind == "void" || deref(at)->kind == "range") throw PvError(name + "() argument has no value", line);
        if (name == "Ok") return Tnew("result", at, Tnew("var"));
        return Tnew("result", Tnew("var"), at);
    }
    if (name == "race") {
        if (e->child.empty()) throw PvError("race() takes at least 1 task argument", line);
        Ty* elem = nullptr;
        for (auto* a : e->child) {
            Ty* at = deref(check_expr(a));
            if (at->kind != "task") throw PvError("race() arguments must be tasks (call an async function first)", a->line);
            if (!elem) elem = at->elem;
            else unify(elem, at->elem, a->line, "race() task result types must match");
        }
        return elem;
    }
    if (name == "print") {
        _require_cap("io", line, "print()");
        for (auto* a : e->child) {
            Ty* at = deref(check_expr(a));
            if (at->kind == "void" || at->kind == "range") throw PvError("print() argument has no value", a->line);
        }
        return Tnew("void");
    }
    if (name == "len") {
        if (e->child.size() != 1) throw PvError("len() takes exactly 1 argument", line);
        Ty* at = deref(check_expr(e->child[0]));
        if (at->kind == "str" || at->kind == "list" || at->kind == "dict") return Tnew("int");
        throw PvError("len() is only for str, list and dict, got " + show_ty(at), line);
    }
    if (name == "int" || name == "float" || name == "bool" || name == "str") {
        if (e->child.size() != 1) throw PvError(name + "() takes exactly 1 argument", line);
        Ty* at = deref(check_expr(e->child[0]));
        if (at->kind == "void" || at->kind == "range") throw PvError(name + "() argument has no value", line);
        return Tnew(name);
    }
    if (name == "input") {
        if (e->child.size() > 1) throw PvError("input() takes 0 or 1 arguments", line);
        if (!e->child.empty()) unify(Tnew("str"), check_expr(e->child[0]), e->child[0]->line, "input() prompt must be str");
        _require_cap("io", line, "input()");
        return Tnew("str");
    }
    if (name == "range") {
        throw PvError("range() can only be used as a for-loop iterable or comprehension source", line);
    }
    std::string qual = _qual(cur_prefix, name);
    if (classes.count(qual) || class_templates.count(qual))
        return _check_construct(qual, e->child, line, e);
    if (templates.count(qual))
        return _call_generic(qual, e->child, line, e);
    auto fit = funcs.find(qual);
    if (fit != funcs.end()) {
        auto* f = fit->second;
        if (e->child.size() != f->param_tys.size())
            throw PvError("function '" + name + "' takes " + std::to_string(f->param_tys.size()) + " argument(s), got " + std::to_string(e->child.size()), line);
        for (size_t i = 0; i < e->child.size(); i++)
            unify(f->param_tys[i], check_expr(e->child[i]), e->child[i]->line, "argument type mismatch in call to '" + name + "'");
        if (f->node->is_async) {
            for (auto* pt : f->param_tys) {
                std::string pk = deref(pt)->kind;
                if (pk == "list" || pk == "dict" || pk == "builder")
                    throw PvError("async function '" + name + "' cannot take list/dict/builder parameters yet", line);
            }
            return Tnew("task", f->ret_ty, nullptr, qual);
        }
        return f->ret_ty;
    }
    if (env.count(name)) throw PvError("'" + name + "' is a value, not a function", line);
    throw PvError("undefined function '" + name + "'", line);
}

inline Ty* Checker::_check_module_method(const std::string& mod, const std::string& name, std::vector<Node*>& args, int line, Node* call_node) {
    (void)call_node;
    static const std::map<std::string,std::string> CAPS = {
        {"fs","fs"},{"os","os"},{"random","random"},{"time","time"},{"log","io"},{"http","io"},{"net","io"}};
    auto cit = CAPS.find(mod);
    if (cit != CAPS.end()) _require_cap(cit->second, line, mod + "." + name + "()");
    auto arity = [&](size_t n) {
        if (args.size() != n) throw PvError(mod + "." + name + "() takes " + std::to_string(n) + " argument(s), got " + std::to_string(args.size()), line);
    };
    auto aty = [&](size_t i) { return deref(check_expr(args[i])); };
    auto num = [&](size_t i, bool force_float = true) {
        Ty* t = aty(i);
        if (t->kind == "var") { t->link = Tnew(force_float ? "float" : "int"); return; }
        if (t->kind != "int" && t->kind != "float")
            throw PvError(mod + "." + name + "() argument must be a number, got " + show_ty(t), args[i]->line);
    };
    auto integer = [&](size_t i) {
        unify(Tnew("int"), aty(i), args[i]->line, mod + "." + name + "() argument must be int");
    };
    auto strarg = [&](size_t i) {
        unify(Tnew("str"), aty(i), args[i]->line, mod + "." + name + "() argument must be str");
    };
    auto listof = [&](size_t i, const std::string& kind) {
        Ty* t = aty(i);
        if (t->kind == "var") { t->link = Tnew("list", Tnew(kind)); return; }
        if (t->kind != "list") throw PvError(mod + "." + name + "() argument must be a list, got " + show_ty(t), args[i]->line);
        if (kind != "") unify(Tnew(kind), t->elem, args[i]->line, mod + "." + name + "() element type mismatch");
    };
    auto unknown = [&]() -> Ty* {
        throw PvError("unknown function " + mod + "." + name, line);
    };
    if (mod == "math") {
        if (name == "sqrt" || name == "sin" || name == "cos" || name == "tan" || name == "exp" || name == "log") { arity(1); num(0); return Tnew("float"); }
        if (name == "pow") { arity(2); num(0); num(1); return Tnew("float"); }
        if (name == "floor" || name == "ceil") { arity(1); num(0); return Tnew("int"); }
        if (name == "abs") {
            arity(1); Ty* t = aty(0);
            if (t->kind == "float") return Tnew("float");
            if (t->kind == "int" || t->kind == "var") return Tnew("int");
            throw PvError("math.abs() argument must be a number", args[0]->line);
        }
        if (name == "min" || name == "max") {
            arity(2); num(0, false); num(1, false);
            Ty* a = aty(0); Ty* b = aty(1);
            unify_numeric(a, b, line);
            return numeric_result(a, b);
        }
        if (name == "sum_ints") { arity(1); listof(0, "int"); return Tnew("int"); }
        if (name == "sum_floats") { arity(1); listof(0, "float"); return Tnew("float"); }
        if (name == "mean_floats") { arity(1); listof(0, "float"); return Tnew("float"); }
        if (name == "min_ints" || name == "max_ints") { arity(1); listof(0, "int"); return Tnew("int"); }
        if (name == "min_floats" || name == "max_floats") { arity(1); listof(0, "float"); return Tnew("float"); }
        return unknown();
    }
    if (mod == "random") {
        if (name == "seed") { arity(1); integer(0); return Tnew("void"); }
        if (name == "randint") { arity(2); integer(0); integer(1); return Tnew("int"); }
        if (name == "randbelow") { arity(1); integer(0); return Tnew("int"); }
        if (name == "randfloat") { arity(0); return Tnew("float"); }
        return unknown();
    }
    if (mod == "time") {
        if (name == "now" || name == "clock") { arity(0); return Tnew("float"); }
        if (name == "sleep") { arity(1); num(0); return Tnew("void"); }
        return unknown();
    }
    if (mod == "os") {
        if (name == "getenv") { arity(1); strarg(0); return Tnew("str"); }
        if (name == "setenv") { arity(2); strarg(0); strarg(1); return Tnew("void"); }
        if (name == "cwd") { arity(0); return Tnew("str"); }
        if (name == "system") { arity(1); strarg(0); return Tnew("int"); }
        if (name == "exit") { arity(1); integer(0); return Tnew("void"); }
        if (name == "args") { arity(0); return Tnew("list", Tnew("str")); }
        return unknown();
    }
    if (mod == "fs") {
        if (name == "read_text") { arity(1); strarg(0); return Tnew("str"); }
        if (name == "write_text") { arity(2); strarg(0); strarg(1); return Tnew("bool"); }
        if (name == "exists") { arity(1); strarg(0); return Tnew("bool"); }
        return unknown();
    }
    if (mod == "json") {
        if (name == "encode_str") { arity(1); strarg(0); return Tnew("str"); }
        if (name == "encode_int") { arity(1); integer(0); return Tnew("str"); }
        if (name == "encode_float") { arity(1); num(0); return Tnew("str"); }
        if (name == "encode_bool") { arity(1); unify(Tnew("bool"), aty(0), args[0]->line, "json.encode_bool() argument must be bool"); return Tnew("str"); }
        if (name == "encode_str_list") { arity(1); listof(0, "str"); return Tnew("str"); }
        return unknown();
    }
    if (mod == "base64") {
        if (name == "encode" || name == "decode") { arity(1); strarg(0); return Tnew("str"); }
        return unknown();
    }
    if (mod == "text") {
        if (name == "builder") { arity(0); return Tnew("builder"); }
        if (name == "push") {
            arity(2);
            unify(Tnew("builder"), check_expr(args[0]), args[0]->line, "text.push target must be a builder");
            strarg(1); return Tnew("void");
        }
        if (name == "build") {
            arity(1);
            unify(Tnew("builder"), check_expr(args[0]), args[0]->line, "text.build argument must be a builder");
            return Tnew("str");
        }
        if (name == "size") {
            arity(1);
            unify(Tnew("builder"), check_expr(args[0]), args[0]->line, "text.size argument must be a builder");
            return Tnew("int");
        }
        if (name == "repeat") { arity(2); strarg(0); integer(1); return Tnew("str"); }
        if (name == "reverse") { arity(1); strarg(0); return Tnew("str"); }
        if (name == "contains" || name == "starts_with" || name == "ends_with") { arity(2); strarg(0); strarg(1); return Tnew("bool"); }
        if (name == "count") { arity(2); strarg(0); strarg(1); return Tnew("int"); }
        return unknown();
    }
    if (mod == "sort") {
        if (name == "sort_ints") { arity(1); listof(0, "int"); return aty(0); }
        if (name == "sort_floats") { arity(1); listof(0, "float"); return aty(0); }
        if (name == "sort_strs") { arity(1); listof(0, "str"); return aty(0); }
        if (name == "sort_bools") { arity(1); listof(0, "bool"); return aty(0); }
        return unknown();
    }
    if (mod == "search") {
        if (name == "binary_ints") { arity(2); listof(0, "int"); integer(1); return Tnew("int"); }
        if (name == "binary_floats") { arity(2); listof(0, "float"); num(1); return Tnew("int"); }
        if (name == "contains_int") { arity(2); listof(0, "int"); integer(1); return Tnew("bool"); }
        if (name == "contains_str") { arity(2); listof(0, "str"); strarg(1); return Tnew("bool"); }
        if (name == "index_of_int") { arity(2); listof(0, "int"); integer(1); return Tnew("int"); }
        if (name == "index_of_str") { arity(2); listof(0, "str"); strarg(1); return Tnew("int"); }
        return unknown();
    }
    if (mod == "bits") {
        if (name == "band" || name == "bor" || name == "bxor" || name == "shl" || name == "shr") { arity(2); integer(0); integer(1); return Tnew("int"); }
        if (name == "bnot" || name == "popcount") { arity(1); integer(0); return Tnew("int"); }
        return unknown();
    }
    if (mod == "hash") {
        if (name == "fnv1a") { arity(1); strarg(0); return Tnew("int"); }
        return unknown();
    }
    if (mod == "log") {
        if (name == "info" || name == "warn" || name == "error") { arity(1); strarg(0); return Tnew("void"); }
        return unknown();
    }
    if (mod == "http") {
        if (name == "get") { arity(1); strarg(0); return Tnew("str"); }
        if (name == "status") { arity(1); strarg(0); return Tnew("int"); }
        return unknown();
    }
    if (mod == "simd") {
        if (name == "vadd" || name == "vmul") { arity(2); listof(0, "float"); listof(1, "float"); return Tnew("list", Tnew("float")); }
        if (name == "vdot") { arity(2); listof(0, "float"); listof(1, "float"); return Tnew("float"); }
        if (name == "vadd_scalar" || name == "vmul_scalar") { arity(2); listof(0, "float"); num(1); return Tnew("list", Tnew("float")); }
        if (name == "vsum" || name == "vmin" || name == "vmax") { arity(1); listof(0, "float"); return Tnew("float"); }
        return unknown();
    }
    if (mod == "thread") {
        if (name == "spawn") {
            if (args.size() < 1 || args.size() > 2)
                throw PvError("thread.spawn() takes a function and optionally one argument", line);
            Node* fn_node = args[0];
            std::string qual;
            if (fn_node->k == "name") {
                for (auto cand : { _qual(cur_prefix, fn_node->name), fn_node->name })
                    if (funcs.count(cand)) { qual = cand; break; }
            } else if (fn_node->k == "attr" && fn_node->f["obj"] && fn_node->f["obj"]->k == "name") {
                auto it = cur_aliases.find(fn_node->f["obj"]->name);
                if (it != cur_aliases.end() && it->second.first == "user") {
                    std::string cand = it->second.second + "." + fn_node->name;
                    if (funcs.count(cand)) qual = cand;
                }
            }
            if (qual.empty())
                throw PvError("thread.spawn() first argument must be a top-level function name", line);
            auto* fd = funcs[qual];
            if (fd->param_tys.empty() && args.size() != 1)
                throw PvError("thread worker '" + qual + "' takes no arguments; spawn it with thread.spawn(fn)", line);
            if (fd->param_tys.size() == 1 && args.size() != 2)
                throw PvError("thread worker '" + qual + "' takes one argument; spawn it with thread.spawn(fn, arg)", line);
            if (fd->param_tys.size() > 1)
                throw PvError("thread workers take at most one argument in Pyvor v0.1", line);
            if (args.size() == 2)
                unify(fd->param_tys[0], check_expr(args[1]), args[1]->line, "argument type mismatch for thread worker '" + qual + "'");
            return Tnew("thread");
        }
        if (name == "join") { arity(1); unify(Tnew("thread"), check_expr(args[0]), args[0]->line, "thread.join() argument must be a thread"); return Tnew("void"); }
        if (name == "done") { arity(1); unify(Tnew("thread"), check_expr(args[0]), args[0]->line, "thread.done() argument must be a thread"); return Tnew("bool"); }
        return unknown();
    }
    if (mod == "net") {
        if (name == "listen") { arity(1); integer(0); return Tnew("int"); }
        if (name == "accept") { arity(1); integer(0); return Tnew("int"); }
        if (name == "read") { arity(2); integer(0); integer(1); return Tnew("str"); }
        if (name == "write") { arity(2); integer(0); strarg(1); return Tnew("int"); }
        if (name == "close") { arity(1); integer(0); return Tnew("void"); }
        return unknown();
    }
    throw PvError("unknown module '" + mod + "'", line);
}
