#pragma once
#include "gen4.h"

inline std::pair<std::string,Ty*> Gen::gen_binop(const std::string& op, const std::string& lc0, Ty* lt, const std::string& rc0, Ty* rt, int line) {
    std::string lc = lc0, rc = rc0;
    if (op == "and" || op == "or") {
        std::string sym = op == "and" ? "&&" : "||";
        return {"(((" + lc + ") != 0) " + sym + " ((" + rc + ") != 0))", Tnew("bool")};
    }
    if (op == "==" || op == "!=" || op == "<" || op == "<=" || op == ">" || op == ">=") {
        if (deref(lt)->kind == "str" && deref(rt)->kind == "str") {
            std::string sym = op == "==" ? "== 0" : op == "!=" ? "!= 0" : op == "<" ? "< 0" : op == "<=" ? "<= 0" : op == ">" ? "> 0" : ">= 0";
            return {"(pv_scmp(" + lc + ", " + rc + ") " + sym + ")", Tnew("bool")};
        }
        if (deref(lt)->kind == "dict" && deref(rt)->kind == "dict") {
            std::string eq = map_prefix(deref(lt)) + "eq(" + lc + ", " + rc + ")";
            if (op == "==") return {"(" + eq + ")", Tnew("bool")};
            if (op == "!=") return {"(!(" + eq + "))", Tnew("bool")};
            throw PvError("dicts only support == and != comparisons", line);
        }
        if (deref(lt)->kind == "enum" && deref(rt)->kind == "enum") {
            std::string eqfn = "pv_enum_" + san_name(deref(lt)->cls) + "_eq";
            if (op == "==") return {"(" + eqfn + "(" + lc + ", " + rc + "))", Tnew("bool")};
            if (op == "!=") return {"(!" + eqfn + "(" + lc + ", " + rc + "))", Tnew("bool")};
            throw PvError("enums only support == and != comparisons", line);
        }
        if (deref(lt)->kind == "result" && deref(rt)->kind == "result") {
            std::string eq = result_prefix(deref(lt)) + "eq(" + lc + ", " + rc + ")";
            if (op == "==") return {"(" + eq + ")", Tnew("bool")};
            if (op == "!=") return {"(!(" + eq + "))", Tnew("bool")};
            throw PvError("Results only support == and != comparisons", line);
        }
        if (deref(lt)->kind == "list" && deref(rt)->kind == "list") {
            std::string eq = vec_prefix(deref(lt)->elem) + "eq(" + lc + ", " + rc + ")";
            if (op == "==") return {"(" + eq + ")", Tnew("bool")};
            if (op == "!=") return {"(!(" + eq + "))", Tnew("bool")};
            throw PvError("lists only support == and != comparisons", line);
        }
        if (deref(lt)->kind == "float" || deref(rt)->kind == "float") {
            lc = _promote(lc, lt, Tnew("float"));
            rc = _promote(rc, rt, Tnew("float"));
        }
        return {"((" + lc + ") " + op + " (" + rc + "))", Tnew("bool")};
    }
    if (op == "+" && deref(lt)->kind == "str")
        return {"pv_scat(" + lc + ", " + rc + ")", Tnew("str")};
    if (op == "+" && deref(lt)->kind == "list")
        return {vec_prefix(deref(lt)->elem) + "cat(" + lc + ", " + rc + ")", lt};
    if (op == "/")
        return {"(((double)(" + lc + ")) / ((double)(" + rc + ")))", Tnew("float")};
    if (op == "//") {
        if (deref(lt)->kind == "float" || deref(rt)->kind == "float")
            return {"pv_fdiv_floor(" + _promote(lc, lt, Tnew("float")) + ", " + _promote(rc, rt, Tnew("float")) + ")", Tnew("float")};
        return {"pv_idiv_floor(" + lc + ", " + rc + ")", Tnew("int")};
    }
    if (op == "%") {
        if (deref(lt)->kind == "float" || deref(rt)->kind == "float")
            return {"pv_fmod_floor(" + _promote(lc, lt, Tnew("float")) + ", " + _promote(rc, rt, Tnew("float")) + ")", Tnew("float")};
        return {"pv_imod_floor(" + lc + ", " + rc + ")", Tnew("int")};
    }
    if (deref(lt)->kind == "float" || deref(rt)->kind == "float") {
        lc = _promote(lc, lt, Tnew("float"));
        rc = _promote(rc, rt, Tnew("float"));
        return {"((" + lc + ") " + op + " (" + rc + "))", Tnew("float")};
    }
    if (overflow_check && (op == "+" || op == "-" || op == "*")) {
        std::string fn = op == "+" ? "pv_add_i64" : op == "-" ? "pv_sub_i64" : "pv_mul_i64";
        return {fn + "(" + lc + ", " + rc + ")", Tnew("int")};
    }
    return {"((" + lc + ") " + op + " (" + rc + "))", Tnew("int")};
}
inline std::pair<std::string,Ty*> Gen::_gen_binop_with_temps(const std::string& op, Node* lnode, const std::string& lc, Ty* lt, Node* rnode, const std::string& rc, Ty* rt, int line) {
    std::vector<std::string> decls, frees;
    std::string lc2 = lc, rc2 = rc;
    auto mat = [&](Node* node, const std::string& code, Ty* ty) -> std::string {
        if (!_is_temp_owned(node, ty)) return code;
        std::string tmp = fresh("op");
        decls.push_back(c_type(deref(ty)) + " " + tmp + " = " + code + ";");
        if (op == "+" && deref(ty)->kind == "list")
            frees.push_back("free(" + tmp + ".d);");
        else
            frees.push_back(_elem_free_stmt(tmp, ty));
        return tmp;
    };
    lc2 = mat(lnode, lc, lt);
    rc2 = mat(rnode, rc, rt);
    auto res = gen_binop(op, lc2, lt, rc2, rt, line);
    return _wrap_temp_result(decls, frees, res.first, res.second);
}
inline std::pair<std::string,Ty*> Gen::gen_binop_expr(Node* e) {
    auto l = gen_expr(e->f["l"]);
    auto r = gen_expr(e->f["r"]);
    if (e->op == "and" || e->op == "or")
        return gen_binop(e->op, l.first, l.second, r.first, r.second, e->line);
    return _gen_binop_with_temps(e->op, e->f["l"], l.first, l.second, e->f["r"], r.first, r.second, e->line);
}
inline std::pair<std::string,Ty*> Gen::gen_construct(const std::string& qual, std::vector<Node*>& args, Node* e) {
    (void)e;
    auto* ci = checker->classes[qual];
    std::vector<std::string> codes;
    for (size_t i = 0; i < args.size(); i++) {
        auto pr = gen_expr(args[i]);
        Ty* fty = i < ci->fields_conc.size() ? std::get<1>(ci->fields_conc[i]) : pr.second;
        codes.push_back(_copy_for_assign(pr.first, fty, args[i]));
    }
    for (size_t i = codes.size(); i < ci->fields_conc.size(); i++) {
        Node* dexpr = std::get<2>(ci->fields_conc[i]);
        codes.push_back(dexpr ? gen_expr(dexpr).first : zero_expr(std::get<1>(ci->fields_conc[i])));
    }
    return {"pv_new_" + san_name(qual) + "(" + join_strs(codes, ", ") + ")", Tnew("class", nullptr, nullptr, qual)};
}
inline std::pair<std::string,Ty*> Gen::_gen_enum_construct(Node* e) {
    std::string eq = e->enum_variant_qual;
    int idx = e->enum_variant_idx;
    auto& fields = checker->enums[eq].variants[idx].second;
    std::string etname = "PvEnum_" + san_name(eq);
    if (fields.empty())
        return {"((" + etname + "){" + std::to_string(idx) + "})", Tnew("enum", nullptr, nullptr, eq)};
    std::vector<std::string> codes;
    for (size_t i = 0; i < e->child.size(); i++) {
        auto pr = gen_expr(e->child[i]);
        std::string ac = _copy_for_assign(pr.first, pr.second, e->child[i]);
        ac = _retain_if_borrowed_str(ac, pr.second, e->child[i]);
        codes.push_back(ac);
    }
    // C compound literal: ((PvEnum_X){idx, {.vN = {c1, c2}}})
    std::string code = "((" + etname + "){" + std::to_string(idx) + ", {.v" + std::to_string(idx) + " = {" + join_strs(codes, ", ") + "}}})";
    return {code, Tnew("enum", nullptr, nullptr, eq)};
}
inline std::pair<std::string,Ty*> Gen::gen_user_member_call(Node* e) {
    std::string modname, member;
    if (e->k == "method") { modname = e->f["obj"]->name; member = e->name; }
    else { modname = e->f["fn"]->f["obj"]->name; member = e->f["fn"]->name; }
    std::string target = cur_aliases[modname].second;
    std::string qual = !e->inst_qual.empty() ? e->inst_qual : target + "." + member;
    auto cit = checker->classes.find(qual);
    if (cit != checker->classes.end() || checker->class_templates.count(qual))
        return gen_construct(qual, e->child, e);
    auto fit = checker->funcs.find(qual);
    if (fit != checker->funcs.end()) {
        auto* fi = fit->second;
        return {_emit_call(fi->node->cname, {}, e->child, fi->sig_p, fi->sig_r), fi->sig_r};
    }
    throw PvError("codegen: unknown member '" + member + "' in module '" + target + "'", e->line);
}
inline std::pair<std::string,Ty*> Gen::gen_call(Node* e) {
    if (!e->enum_variant_qual.empty() || e->enum_variant_idx >= 0) {
        // enum_variant_idx==0 is a valid variant with qual set; qual empty means not enum
        if (!e->enum_variant_qual.empty()) return _gen_enum_construct(e);
    }
    Node* fn = e->f["fn"];
    if (fn->k == "attr") return gen_user_member_call(e);
    std::string name = fn->name;
    if (name == "assert" || name == "assert_eq" || name == "assert_ne")
        return {"0", Tnew("void")};
    std::vector<Ty*> arg_tys;
    std::vector<std::string> arg_codes;
    for (auto* a : e->child) { auto pr = gen_expr(a); arg_codes.push_back(pr.first); arg_tys.push_back(pr.second); }
    if (name == "Ok" || name == "Err") {
        Ty* rt = node_ty(e);
        std::string fn = result_prefix(rt) + (name == "Ok" ? "ok" : "err");
        return {fn + "(" + _copy_for_assign(arg_codes[0], arg_tys[0], e->child[0]) + ")", rt};
    }
    if (name == "race") {
        std::vector<std::string> decls, tmps;
        for (size_t i = 0; i < arg_codes.size(); i++) {
            std::string tmp = fresh("race");
            decls.push_back("PvTask_" + san_name(deref(arg_tys[i])->cls) + " " + tmp + " = " + arg_codes[i] + ";");
            tmps.push_back(tmp);
        }
        Ty* rt = deref(arg_tys[0])->elem;
        std::string cond;
        for (size_t i = 0; i < tmps.size(); i++) { if (i) cond += " || "; cond += tmps[i] + ".box->done"; }
        std::string body = join_strs(decls, " ");
        if (deref(rt)->kind == "void") {
            body += "while (!(" + cond + ")) sched_yield();";
            for (auto& t : tmps) body += "if (" + t + ".box->done) { pv_thread_join(" + t + ".tid); break; }";
            body += " 0;";
        } else {
            std::string rv = fresh("rr");
            body += c_type(rt) + " " + rv + " = " + zero_expr(rt) + ";";
            body += "while (!(" + cond + ")) sched_yield();";
            for (size_t i = 0; i < tmps.size(); i++) {
                body += std::string(i == 0 ? "if" : "else if") + " (" + tmps[i] + ".box->done) { pv_thread_join(" + tmps[i] + ".tid); " + rv + " = " + tmps[i] + ".box->result; }";
            }
            body += " " + rv + ";";
        }
        return {"({ " + body + " })", rt};
    }
    if (name == "print") return {"0", Tnew("void")};
    if (name == "len") {
        Ty* at = arg_tys[0];
        if (at->kind == "str" || at->kind == "list" || at->kind == "dict") {
            if (_is_temp_owned(e->child[0], at)) {
                std::string tmp = fresh("t");
                std::vector<std::string> d = {c_type(deref(at)) + " " + tmp + " = " + arg_codes[0] + ";"};
                std::vector<std::string> f = {_elem_free_stmt(tmp, at)};
                return _wrap_temp_result(d, f, "(" + tmp + ").n", Tnew("int"));
            }
            return {"(" + arg_codes[0] + ").n", Tnew("int")};
        }
        if (at->kind == "builder") return {"(" + arg_codes[0] + ").n", Tnew("int")};
        throw PvError("codegen: len() of non-string/non-list/non-dict", e->line);
    }
    if (name == "int") {
        if (deref(arg_tys[0])->kind == "str") {
            if (_is_temp_owned(e->child[0], arg_tys[0])) {
                std::string tmp = fresh("t");
                std::vector<std::string> d = {"PvStr " + tmp + " = " + arg_codes[0] + ";"};
                std::vector<std::string> f = {"pv_str_decref(" + tmp + ");"};
                return _wrap_temp_result(d, f, "pv_to_i64(" + tmp + ")", Tnew("int"));
            }
            return {"pv_to_i64(" + arg_codes[0] + ")", Tnew("int")};
        }
        return {"((int64_t)(" + arg_codes[0] + "))", Tnew("int")};
    }
    if (name == "float") {
        if (deref(arg_tys[0])->kind == "str") {
            if (_is_temp_owned(e->child[0], arg_tys[0])) {
                std::string tmp = fresh("t");
                std::vector<std::string> d = {"PvStr " + tmp + " = " + arg_codes[0] + ";"};
                std::vector<std::string> f = {"pv_str_decref(" + tmp + ");"};
                return _wrap_temp_result(d, f, "pv_to_f64(" + tmp + ")", Tnew("float"));
            }
            return {"pv_to_f64(" + arg_codes[0] + ")", Tnew("float")};
        }
        return {"((double)(" + arg_codes[0] + "))", Tnew("float")};
    }
    if (name == "bool") {
        Ty* at = arg_tys[0];
        if (at->kind == "str" || at->kind == "list" || at->kind == "dict" || at->kind == "builder") {
            if (_is_temp_owned(e->child[0], at)) {
                std::string tmp = fresh("t");
                std::vector<std::string> d = {c_type(deref(at)) + " " + tmp + " = " + arg_codes[0] + ";"};
                std::vector<std::string> f = {_elem_free_stmt(tmp, at)};
                return _wrap_temp_result(d, f, "(" + tmp + ").n != 0", Tnew("bool"));
            }
            return {"((" + arg_codes[0] + ").n != 0)", Tnew("bool")};
        }
        if (at->kind == "result") return {result_prefix(at) + "is_ok(" + arg_codes[0] + ")", Tnew("bool")};
        if (at->kind == "class") return {"((" + arg_codes[0] + ") != NULL)", Tnew("bool")};
        return {"((" + arg_codes[0] + ") != 0)", Tnew("bool")};
    }
    if (name == "str") {
        if (_is_temp_owned(e->child[0], arg_tys[0])) {
            std::string tmp = fresh("t");
            std::vector<std::string> d = {c_type(deref(arg_tys[0])) + " " + tmp + " = " + arg_codes[0] + ";"};
            std::vector<std::string> f = {_elem_free_stmt(tmp, arg_tys[0])};
            return _wrap_temp_result(d, f, tostr_fn(arg_tys[0]) + "(" + tmp + ")", Tnew("str"));
        }
        return {tostr_fn(arg_tys[0]) + "(" + arg_codes[0] + ")", Tnew("str")};
    }
    if (name == "flush") return {"(fflush(stdout), 0)", Tnew("void")};
    if (name == "abs") {
        if (deref(arg_tys[0])->kind == "float") return {"fabs(" + arg_codes[0] + ")", Tnew("float")};
        return {"pv_abs_i64(" + arg_codes[0] + ")", Tnew("int")};
    }
    if (name == "input") {
        if (!arg_codes.empty())
            return {"(pv_print_str(" + arg_codes[0] + "), fflush(stdout), pv_read_line())", Tnew("str")};
        return {"pv_read_line()", Tnew("str")};
    }
    std::string qual = !e->inst_qual.empty() ? e->inst_qual : (cur_prefix.empty() ? name : cur_prefix + "." + name);
    if (checker->classes.count(qual) || checker->class_templates.count(qual))
        return gen_construct(qual, e->child, e);
    auto fit = checker->funcs.find(qual);
    if (fit != checker->funcs.end() && fit->second->node->is_async) {
        auto* fi = fit->second;
        std::vector<std::string> scodes;
        for (size_t i2 = 0; i2 < e->child.size(); i2++) {
            std::string ac = arg_codes[i2];
            Ty* pty = i2 < fi->sig_p.size() ? deref(fi->sig_p[i2]) : deref(arg_tys[i2]);
            if (pty->kind == "str" && !_is_temp_str(e->child[i2])) ac = "pv_str_retain(" + ac + ")";
            else ac = _copy_for_assign(ac, arg_tys[i2], e->child[i2]);
            scodes.push_back(ac);
        }
        return {"pv_task_spawn_" + san_name(qual) + "(" + join_strs(scodes, ", ") + ")", Tnew("task", fi->sig_r, nullptr, qual)};
    }
    if (fit != checker->funcs.end()) {
        auto* fi = fit->second;
        return {_emit_call(fi->node->cname, {}, e->child, fi->sig_p, fi->sig_r), fi->sig_r};
    }
    throw PvError("codegen: unknown function '" + name + "'", e->line);
}
