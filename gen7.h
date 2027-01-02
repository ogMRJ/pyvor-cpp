#pragma once
#include "gen6.h"

inline std::string Gen::_thr_name(const std::string& qual) { return "pv_thr_" + san_name(qual); }
inline FuncInfo* Gen::_func_info(Node* fd) {
    for (auto& kv : checker->funcs) if (kv.second->node == fd) return kv.second;
    for (auto& kv : checker->classes)
        for (auto& mkv : kv.second->methods) if (mkv.second->node == fd) return mkv.second;
    return nullptr;
}
inline std::vector<Ty*> Gen::_sig_params(Node* fd) {
    auto* fi = _func_info(fd);
    return fi ? fi->sig_p : std::vector<Ty*>{};
}
inline std::vector<std::string> Gen::_str_local_names(Node* fd) {
    std::vector<std::string> out;
    auto* fi = _func_info(fd);
    if (!fi) return out;
    for (auto& kv : fi->locals_conc) if (deref(kv.second)->kind == "str") out.push_back(kv.first);
    return out;
}
inline std::vector<std::string> Gen::_free_local_lines(const std::string& ind, Node* fd) {
    std::vector<std::string> lines;
    auto* fi = _func_info(fd);
    if (!fi) return lines;
    std::set<std::string> pnames;
    for (auto& p : fd->params) pnames.insert(p.name);
    for (auto& kv : fi->locals_conc) {
        if (pnames.count(kv.first)) continue;
        Ty* t = deref(kv.second);
        if (t->kind == "list") lines.push_back(ind + vec_prefix(t->elem) + "free(v_" + kv.first + ");");
        else if (t->kind == "dict") lines.push_back(ind + map_prefix(t) + "free(v_" + kv.first + ");");
        else if (t->kind == "builder") lines.push_back(ind + "free(v_" + kv.first + ".p);");
    }
    return lines;
}
inline Ty* Gen::_var_ty(const std::string& name, Node* funcdef) {
    if (funcdef) {
        auto* fi = _func_info(funcdef);
        if (fi) {
            for (size_t i = 0; i < funcdef->params.size() && i < fi->sig_p.size(); i++)
                if (funcdef->params[i].name == name) return fi->sig_p[i];
            auto it = fi->locals_conc.find(name);
            if (it != fi->locals_conc.end()) return it->second;
        }
    } else {
        auto it = checker->global_conc.find(name);
        if (it != checker->global_conc.end()) return it->second;
    }
    return Tnew("int");
}

inline std::pair<std::string,Ty*> Gen::gen_expr(Node* e) {
    Ty* ty = node_ty(e);
    std::string k = e->k;
    if (k == "int") {
        if (e->iv < INT64_MIN || e->iv > INT64_MAX) throw PvError("integer literal out of signed 64-bit range", e->line);
        return {std::to_string(e->iv), ty};
    }
    if (k == "float") {
        char buf[64];
        std::snprintf(buf, sizeof buf, "%.17g", e->fv);
        std::string s = buf;
        if (s.find('.') == std::string::npos && s.find('e') == std::string::npos && s.find("inf") == std::string::npos && s.find("nan") == std::string::npos) s += ".0";
        return {s, ty};
    }
    if (k == "bool") return {e->bv ? "1" : "0", ty};
    if (k == "str") {
        std::string raw = e->name;
        return {"((PvStr){\"" + c_escape(raw) + "\", " + std::to_string(raw.size()) + "})", ty};
    }
    if (k == "fstr") {
        int uid = counter++;
        std::string bname = "_pv_fb" + std::to_string(uid);
        std::string rname = "_pv_fr" + std::to_string(uid);
        std::vector<std::string> stmts;
        stmts.push_back("PvBuilder " + bname + " = {0,0,0};");
        for (auto* part : e->child) {
            if (part->k == "strlit") {
                std::string lit = "((PvStr){\"" + c_escape(part->name) + "\", " + std::to_string(part->name.size()) + "})";
                stmts.push_back("pv_sb_push(&" + bname + ", " + lit + ");");
            } else {
                auto pr = gen_expr(part);
                std::string pc = pr.first;
                std::string ptmp;
                if (_is_temp_owned(part, pr.second)) {
                    ptmp = fresh("ft");
                    stmts.push_back(c_type(deref(pr.second)) + " " + ptmp + " = " + pc + ";");
                    pc = ptmp;
                }
                std::string tmp = fresh("fp");
                stmts.push_back("PvStr " + tmp + " = " + tostr_fn(pr.second) + "(" + pc + ");");
                stmts.push_back("pv_sb_push(&" + bname + ", " + tmp + ");");
                stmts.push_back("pv_str_decref(" + tmp + ");");
                if (!ptmp.empty()) stmts.push_back(_elem_free_stmt(ptmp, pr.second));
            }
        }
        stmts.push_back("PvStr " + rname + " = pv_sb_build(" + bname + ");");
        stmts.push_back("free(" + bname + ".p);");
        stmts.push_back(rname + ";");
        return {"({ " + join_strs(stmts, " ") + " })", ty};
    }
    if (k == "name") {
        if (cur_ptr_params.count(e->name)) return {"(*v_" + e->name + ")", ty};
        return {"v_" + e->name, ty};
    }
    if (k == "dictlit") {
        std::string tmp = fresh("d");
        if (e->pairs.empty()) return {zero_expr(ty), ty};
        std::vector<std::string> stmts;
        for (auto& pr : e->pairs) {
            auto kc = gen_expr(pr.first);
            auto vc = gen_expr(pr.second);
            std::string kcc = _copy_for_assign(kc.first, kc.second, pr.first);
            std::string vcc = _copy_for_assign(vc.first, vc.second, pr.second);
            kcc = _retain_if_borrowed_str(kcc, kc.second, pr.first);
            vcc = _retain_if_borrowed_str(vcc, vc.second, pr.second);
            stmts.push_back(map_prefix(deref(ty)) + "set(&" + tmp + ", " + kcc + ", " + vcc + ");");
        }
        return {"({ " + c_type(ty) + " " + tmp + " = " + zero_expr(ty) + ";\n" + join_strs(stmts, "\n") + "\n" + tmp + "; })", ty};
    }
    if (k == "compr") {
        int uid = counter++;
        std::string tmp = "_pv_c" + std::to_string(uid);
        auto ec_pr = gen_expr(e->f["expr"]);
        std::string ec_code = _copy_for_assign(ec_pr.first, ec_pr.second, e->f["expr"]);
        ec_code = _retain_if_borrowed_str(ec_code, ec_pr.second, e->f["expr"]);
        std::string cond_code;
        bool has_cond = e->f.count("cond") > 0;
        if (has_cond) cond_code = gen_expr(e->f["cond"]).first;
        std::string push = (has_cond ? "if ((" + cond_code + ") != 0) " : "") + vec_prefix(deref(ty)->elem) + "push(&" + tmp + ", " + ec_code + ");";
        std::vector<std::string> lines;
        lines.push_back("({ " + c_type(ty) + " " + tmp + " = " + zero_expr(ty) + ";");
        Node* it = e->f["it"];
        if (it->k == "call" && it->f["fn"] && it->f["fn"]->k == "name" && it->f["fn"]->name == "range") {
            std::vector<std::string> codes;
            for (auto* a : it->child) codes.push_back(gen_expr(a).first);
            std::string lo = codes.size() == 1 ? "0" : codes[0];
            std::string hi = codes.size() == 1 ? codes[0] : codes[1];
            std::string step = codes.size() == 3 ? codes[2] : "1";
            lines.push_back("int64_t _pv_lo" + std::to_string(uid) + " = " + lo + "; int64_t _pv_hi" + std::to_string(uid) + " = " + hi + "; int64_t _pv_step" + std::to_string(uid) + " = " + step + ";");
            lines.push_back("if (_pv_step" + std::to_string(uid) + " == 0) pv_bounds_fail(\"range step cannot be zero\");");
            lines.push_back("for (int64_t _pv_i" + std::to_string(uid) + " = _pv_lo" + std::to_string(uid) + "; _pv_step" + std::to_string(uid) + " > 0 ? _pv_i" + std::to_string(uid) + " < _pv_hi" + std::to_string(uid) + " : _pv_i" + std::to_string(uid) + " > _pv_hi" + std::to_string(uid) + "; _pv_i" + std::to_string(uid) + " += _pv_step" + std::to_string(uid) + ") { v_" + e->name + " = _pv_i" + std::to_string(uid) + "; " + push + " }");
        } else {
            auto oc_pr = gen_expr(it);
            Ty* ot = oc_pr.second;
            if (deref(ot)->kind == "list") {
                std::string target = it->k == "name" ? it->name : "";
                bool may_mutate = target.empty();
                if (!may_mutate) {
                    std::vector<Node*> scan{e->f["expr"]};
                    if (has_cond) scan.push_back(e->f["cond"]);
                    may_mutate = _body_may_mutate(scan, target);
                }
                bool temp_it = _is_temp_container(it);
                if (temp_it) may_mutate = true;
                std::string snap = temp_it ? oc_pr.first : (may_mutate ? _clone_if(oc_pr.first, ot) : oc_pr.first);
                std::string vget = _clone_if("_pv_v" + std::to_string(uid) + ".d[_pv_i" + std::to_string(uid) + "]", deref(ot)->elem);
                std::string free_snap = may_mutate ? vec_prefix(deref(ot)->elem) + "free(_pv_v" + std::to_string(uid) + "); " : "";
                lines.push_back("{ " + c_type(ot) + " _pv_v" + std::to_string(uid) + " = " + snap + "; for (int64_t _pv_i" + std::to_string(uid) + " = 0; _pv_i" + std::to_string(uid) + " < _pv_v" + std::to_string(uid) + ".n; _pv_i" + std::to_string(uid) + "++) { v_" + e->name + " = " + vget + "; " + push + " } " + free_snap + "}");
            } else if (deref(ot)->kind == "dict") {
                std::string kfree = "free(_pv_v" + std::to_string(uid) + ".d); ";
                if (_is_temp_container(it)) {
                    lines.push_back("{ " + c_type(ot) + " _pv_d" + std::to_string(uid) + " = " + oc_pr.first + "; " + c_type(Tnew("list", deref(ot)->elem)) + " _pv_v" + std::to_string(uid) + " = " + map_prefix(deref(ot)) + "keys(_pv_d" + std::to_string(uid) + "); for (int64_t _pv_i" + std::to_string(uid) + " = 0; _pv_i" + std::to_string(uid) + " < _pv_v" + std::to_string(uid) + ".n; _pv_i" + std::to_string(uid) + "++) { v_" + e->name + " = " + "_pv_v" + std::to_string(uid) + ".d[_pv_i" + std::to_string(uid) + "]; " + push + " } " + kfree + _elem_free_stmt("_pv_d" + std::to_string(uid), ot) + " }");
                } else {
                    lines.push_back("{ " + c_type(Tnew("list", deref(ot)->elem)) + " _pv_v" + std::to_string(uid) + " = " + map_prefix(deref(ot)) + "keys(" + oc_pr.first + "); for (int64_t _pv_i" + std::to_string(uid) + " = 0; _pv_i" + std::to_string(uid) + " < _pv_v" + std::to_string(uid) + ".n; _pv_i" + std::to_string(uid) + "++) { v_" + e->name + " = " + "_pv_v" + std::to_string(uid) + ".d[_pv_i" + std::to_string(uid) + "]; " + push + " } " + kfree + "}");
                }
            } else if (deref(ot)->kind == "str") {
                std::string sfree = _is_temp_str(it) ? ("pv_str_decref(_pv_s" + std::to_string(uid) + "); ") : "";
                lines.push_back("{ PvStr _pv_s" + std::to_string(uid) + " = " + oc_pr.first + "; for (int64_t _pv_i" + std::to_string(uid) + " = 0; _pv_i" + std::to_string(uid) + " < _pv_s" + std::to_string(uid) + ".n; _pv_i" + std::to_string(uid) + "++) { pv_str_decref(v_" + e->name + "); v_" + e->name + " = pv_sidx_str(_pv_s" + std::to_string(uid) + ", _pv_i" + std::to_string(uid) + "); " + push + " } " + sfree + "}");
            } else {
                throw PvError("codegen: unsupported comprehension iterable", e->line);
            }
        }
        lines.push_back(tmp + "; })");
        return {join_strs(lines, "\n"), ty};
    }
    if (k == "list") {
        Ty* et = deref(ty)->elem;
        if (e->child.empty()) return {zero_expr(ty), ty};
        std::vector<std::string> parts;
        for (auto* el : e->child) {
            auto pr = gen_expr(el);
            std::string ec = _copy_for_assign(pr.first, pr.second, el);
            ec = _retain_if_borrowed_str(ec, pr.second, el);
            parts.push_back(ec);
        }
        std::string arr = "(" + c_type(et) + "[]){" + join_strs(parts, ", ") + "}";
        return {vec_prefix(et) + "from(" + arr + ", " + std::to_string(parts.size()) + ")", ty};
    }
    if (k == "unary") {
        auto pr = gen_expr(e->f["e"]);
        if (e->op == "not") return {"((" + pr.first + ") == 0)", Tnew("bool")};
        if (overflow_check && deref(pr.second)->kind == "int")
            return {"pv_neg_i64(" + pr.first + ")", pr.second};
        return {"(-(" + pr.first + "))", pr.second};
    }
    if (k == "tryop") {
        Ty* rt = node_ty(e->f["e"]);
        std::string pre = result_prefix(rt);
        std::string tmp = fresh("r");
        auto ec_pr = gen_expr(e->f["e"]);
        return {"({ " + c_type(rt) + " " + tmp + " = " + ec_pr.first + "; if (!" + pre + "is_ok(" + tmp + ")) return " + tmp + "; " + tmp + ".u.ok; })", rt->elem};
    }
    if (k == "await") {
        auto ec_pr = gen_expr(e->f["e"]);
        Ty* et = deref(ec_pr.second);
        std::string tmp = fresh("task");
        bool is_spawn = e->f["e"]->k == "call";
        std::string dec = "if (" + tmp + ".box->refs > 0) " + tmp + ".box->refs--; ";
        std::string freec = is_spawn ? ("if (" + tmp + ".box->refs == 0 && !" + tmp + ".box->scoped) free(" + tmp + ".box); ") : "";
        if (deref(et->elem)->kind == "void")
            return {"({ PvTask_" + san_name(et->cls) + " " + tmp + " = " + ec_pr.first + "; pv_thread_join(" + tmp + ".tid); " + dec + freec + "0; })", et->elem};
        std::string rv = fresh("tr");
        return {"({ PvTask_" + san_name(et->cls) + " " + tmp + " = " + ec_pr.first + "; pv_thread_join(" + tmp + ".tid); " + c_type(et->elem) + " " + rv + " = " + tmp + ".box->result; " + dec + freec + rv + "; })", et->elem};
    }
    if (k == "binop") return gen_binop_expr(e);
    if (k == "slice") {
        auto oc_pr = gen_expr(e->f["obj"]);
        auto bound = [&](const char* pn) -> std::pair<std::string,int> {
            auto it = e->f.find(pn);
            if (it == e->f.end()) return {"0", 0};
            return {gen_expr(it->second).first, 1};
        };
        auto b1 = bound("start");
        auto b2 = bound("stop");
        std::string stepc = e->f.count("step") ? gen_expr(e->f["step"]).first : "1";
        if (deref(oc_pr.second)->kind == "str") {
            if (_is_temp_owned(e->f["obj"], oc_pr.second)) {
                std::string tmp = fresh("base");
                std::vector<std::string> d = {"PvStr " + tmp + " = " + oc_pr.first + ";"};
                std::vector<std::string> f = {"pv_str_decref(" + tmp + ");"};
                return _wrap_temp_result(d, f, "pv_str_slice(" + tmp + ", " + b1.first + ", " + b2.first + ", " + stepc + ", " + std::to_string(b1.second) + ", " + std::to_string(b2.second) + ")", Tnew("str"));
            }
            return {"pv_str_slice(" + oc_pr.first + ", " + b1.first + ", " + b2.first + ", " + stepc + ", " + std::to_string(b1.second) + ", " + std::to_string(b2.second) + ")", Tnew("str")};
        }
        if (deref(oc_pr.second)->kind == "list") {
            if (_is_temp_owned(e->f["obj"], oc_pr.second)) {
                std::string tmp = fresh("base");
                std::vector<std::string> d = {c_type(oc_pr.second) + " " + tmp + " = " + oc_pr.first + ";"};
                std::vector<std::string> f = {"free(" + tmp + ".d);"};
                return _wrap_temp_result(d, f, vec_prefix(deref(oc_pr.second)->elem) + "slice(" + tmp + ", " + b1.first + ", " + b2.first + ", " + stepc + ", " + std::to_string(b1.second) + ", " + std::to_string(b2.second) + ")", oc_pr.second);
            }
            return {vec_prefix(deref(oc_pr.second)->elem) + "slice(" + oc_pr.first + ", " + b1.first + ", " + b2.first + ", " + stepc + ", " + std::to_string(b1.second) + ", " + std::to_string(b2.second) + ")", oc_pr.second};
        }
        throw PvError("codegen: slice of non-list/non-str value", e->line);
    }
    if (k == "index") {
        auto oc_pr = gen_expr(e->f["obj"]);
        auto ic_pr = gen_expr(e->f["idx"]);
        Ty* ot = deref(oc_pr.second);
        if (ot->kind == "str") {
            if (_is_temp_owned(e->f["obj"], oc_pr.second)) {
                std::string tmp = fresh("base");
                std::vector<std::string> d = {"PvStr " + tmp + " = " + oc_pr.first + ";"};
                std::vector<std::string> f = {"pv_str_decref(" + tmp + ");"};
                return _wrap_temp_result(d, f, "pv_sidx_str(" + tmp + ", " + ic_pr.first + ")", Tnew("str"));
            }
            return {"pv_sidx_str(" + oc_pr.first + ", " + ic_pr.first + ")", Tnew("str")};
        }
        if (ot->kind == "list") {
            if (_is_temp_owned(e->f["obj"], oc_pr.second)) {
                std::string tmp = fresh("base");
                std::vector<std::string> d = {c_type(oc_pr.second) + " " + tmp + " = " + oc_pr.first + ";"};
                std::vector<std::string> f = {_elem_free_stmt(tmp, oc_pr.second)};
                std::string res = _clone_elem_expr(vec_prefix(ot->elem) + "get(" + tmp + ", " + ic_pr.first + ")", ot->elem);
                return _wrap_temp_result(d, f, res, ot->elem);
            }
            return {vec_prefix(ot->elem) + "get(" + oc_pr.first + ", " + ic_pr.first + ")", ot->elem};
        }
        if (ot->kind == "dict") {
            std::vector<std::string> d, f;
            std::string oc2 = oc_pr.first, ic2 = ic_pr.first;
            bool obj_temp = _is_temp_owned(e->f["obj"], oc_pr.second);
            if (obj_temp) {
                std::string tmp = fresh("base");
                d.push_back(c_type(oc_pr.second) + " " + tmp + " = " + oc_pr.first + ";");
                f.push_back(_elem_free_stmt(tmp, oc_pr.second));
                oc2 = tmp;
            }
            if (_is_temp_owned(e->f["idx"], ic_pr.second)) {
                std::string tmp = fresh("idx");
                d.push_back(c_type(deref(ic_pr.second)) + " " + tmp + " = " + ic_pr.first + ";");
                f.push_back(_elem_free_stmt(tmp, ic_pr.second));
                ic2 = tmp;
            }
            std::string res = map_prefix(ot) + "get_or_abort(" + oc2 + ", " + ic2 + ")";
            if (obj_temp) res = _clone_elem_expr(res, ot->val);
            return _wrap_temp_result(d, f, res, ot->val);
        }
        throw PvError("codegen: index of non-list/non-str/non-dict value", e->line);
    }
    if (k == "attr") {
        if (!e->enum_variant_qual.empty()) {
            return {"((" + c_type(ty) + "){" + std::to_string(e->enum_variant_idx) + "})", ty};
        }
        Node* obj = e->f["obj"];
        if (obj->k == "name" && cur_aliases.count(obj->name) && cur_aliases[obj->name].first == "builtin") {
            auto cit = MODULE_CONSTANTS.find(cur_aliases[obj->name].second);
            if (cit != MODULE_CONSTANTS.end()) {
                auto vit = cit->second.find(e->name);
                if (vit != cit->second.end()) return {vit->second, Tnew("float")};
            }
            throw PvError("codegen: no constant '" + e->name + "' in module '" + cur_aliases[obj->name].second + "'", e->line);
        }
        auto oc_pr = gen_expr(obj);
        if (deref(oc_pr.second)->kind == "class")
            return {"((" + oc_pr.first + ")->" + e->name + ")", ty};
        throw PvError("codegen: attribute access on non-object", e->line);
    }
    if (k == "call") return gen_call(e);
    if (k == "method") return gen_method(e);
    throw PvError("codegen: unsupported expression " + k, e->line);
}
