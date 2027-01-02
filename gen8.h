#pragma once
#include "gen7.h"

inline std::vector<std::string> Gen::gen_expr_stmt_lines(Node* e, const std::string& ind) {
    if (e->k == "call" && e->f["fn"] && e->f["fn"]->k == "name" && e->f["fn"]->name == "print") {
        std::vector<std::string> lines;
        std::vector<std::string> temps;
        for (size_t idx = 0; idx < e->child.size(); idx++) {
            auto pr = gen_expr(e->child[idx]);
            if (idx > 0) lines.push_back(ind + "putchar(' ');");
            if (deref(pr.second)->kind == "str" && _is_temp_str(e->child[idx])) {
                std::string tmp = fresh("p");
                lines.push_back(ind + "PvStr " + tmp + " = " + pr.first + ";");
                lines.push_back(ind + print_fn(pr.second) + "(" + tmp + ");");
                temps.push_back("pv_str_decref(" + tmp + ");");
            } else if ((deref(pr.second)->kind == "list" || deref(pr.second)->kind == "dict") && _is_temp_container(e->child[idx])) {
                std::string tmp = fresh("c");
                lines.push_back(ind + c_type(deref(pr.second)) + " " + tmp + " = " + pr.first + ";");
                lines.push_back(ind + print_fn(pr.second) + "(" + tmp + ");");
                temps.push_back(deref(pr.second)->kind == "list" ? vec_prefix(deref(pr.second)->elem) + "free(" + tmp + ");" : map_prefix(deref(pr.second)) + "free(" + tmp + ");");
            } else {
                lines.push_back(ind + print_fn(pr.second) + "(" + pr.first + ");");
            }
        }
        lines.push_back(ind + "putchar('\\n');");
        for (auto& t : temps) lines.push_back(ind + t);
        return lines;
    }
    if (e->k == "method" && e->name == "exit" && e->f["obj"] && e->f["obj"]->k == "name" && e->f["obj"]->name == "os") {
        auto pr = gen_expr(e->child[0]);
        return {ind + "exit((int)(" + pr.first + "));"};
    }
    if (e->k == "call" && e->f["fn"] && e->f["fn"]->k == "name" &&
        (e->f["fn"]->name == "assert" || e->f["fn"]->name == "assert_eq" || e->f["fn"]->name == "assert_ne")) {
        std::string nm = e->f["fn"]->name;
        int line = e->line;
        std::string cond, msg;
        if (nm == "assert") {
            auto cc = gen_expr(e->child[0]);
            cond = "((" + cc.first + ") == 0)";
            if (e->child.size() == 2) {
                auto mc = gen_expr(e->child[1]);
                msg = "pv_cstr(" + mc.first + ")";
            } else {
                msg = "\"assertion failed at line " + std::to_string(line) + "\"";
            }
        } else {
            auto lc = gen_expr(e->child[0]);
            auto rc = gen_expr(e->child[1]);
            auto eq = gen_binop("==", lc.first, lc.second, rc.first, rc.second, line);
            cond = nm == "assert_ne" ? "(" + eq.first + ")" : "(!(" + eq.first + "))";
            msg = "\"" + nm + " failed at line " + std::to_string(line) + "\"";
        }
        return {ind + "if (" + cond + ") pv_assert_fail(" + msg + ");"};
    }
    if (e->k == "method" && e->name == "set" && e->f["obj"] && e->f["obj"]->k == "name") {
        Ty* ot = deref(node_ty(e->f["obj"]));
        if (ot->kind == "dict") {
            auto kc = gen_expr(e->child[0]);
            auto vc = gen_expr(e->child[1]);
            std::string kcc = _copy_for_assign(kc.first, kc.second, e->child[0]);
            std::string vcc = _copy_for_assign(vc.first, vc.second, e->child[1]);
            kcc = _retain_if_borrowed_str(kcc, kc.second, e->child[0]);
            vcc = _retain_if_borrowed_str(vcc, vc.second, e->child[1]);
            std::string addr = _addr_of(e->f["obj"]->name);
            std::vector<std::string> lines;
            std::string olds = _elem_free_stmt(map_prefix(ot) + "get_or_abort(*" + addr + ", " + kcc + ")", ot->val);
            if (!olds.empty())
                lines.push_back(ind + "if (" + map_prefix(ot) + "contains(*" + addr + ", " + kcc + ")) " + olds);
            lines.push_back(ind + map_prefix(ot) + "set(" + addr + ", " + kcc + ", " + vcc + ");");
            return lines;
        }
    }
    if (e->k == "method" && e->name == "insert") {
        Node* obj = e->f["obj"];
        if (obj->k != "name") throw PvError("insert() target must be a list variable in Pyvor", e->line);
        Ty* ot = node_ty(obj);
        auto ic = gen_expr(e->child[0]);
        auto vc_pr = gen_expr(e->child[1]);
        std::string vc = _copy_for_assign(vc_pr.first, vc_pr.second, e->child[1]);
        vc = _retain_if_borrowed_str(vc, vc_pr.second, e->child[1]);
        return {ind + vec_prefix(deref(ot)->elem) + "insert(" + _addr_of(obj->name) + ", " + ic.first + ", " + vc + ");"};
    }
    if (e->k == "method" && e->name == "append") {
        Node* obj = e->f["obj"];
        if (obj->k != "name") throw PvError("append() target must be a list variable in Pyvor v0.1", e->line);
        Ty* ot = node_ty(obj);
        auto vc_pr = gen_expr(e->child[0]);
        std::string vc = _copy_for_assign(vc_pr.first, vc_pr.second, e->child[0]);
        vc = _retain_if_borrowed_str(vc, vc_pr.second, e->child[0]);
        return {ind + vec_prefix(deref(ot)->elem) + "push(" + _addr_of(obj->name) + ", " + vc + ");"};
    }
    auto pr = gen_expr(e);
    if (deref(pr.second)->kind == "str" && _is_temp_str(e)) {
        std::string tmp = fresh("s");
        return {ind + "PvStr " + tmp + " = " + pr.first + ";", ind + "pv_str_decref(" + tmp + ");"};
    }
    if ((deref(pr.second)->kind == "list" || deref(pr.second)->kind == "dict") && _is_temp_container(e)) {
        std::string tmp = fresh("t");
        std::string freefn = deref(pr.second)->kind == "list"
            ? vec_prefix(deref(pr.second)->elem) + "free(" + tmp + ");"
            : map_prefix(deref(pr.second)) + "free(" + tmp + ");";
        return {ind + "{ " + c_type(deref(pr.second)) + " " + tmp + " = " + pr.first + "; " + freefn + " }"};
    }
    if (deref(pr.second)->kind == "task" && e->k == "call") {
        std::string tmp = fresh("task");
        return {ind + "{ PvTask_" + san_name(deref(pr.second)->cls) + " " + tmp + " = " + pr.first + "; pv_thread_join(" + tmp + ".tid); if (" + tmp + ".box->refs > 0) " + tmp + ".box->refs--; if (" + tmp + ".box->refs == 0 && !" + tmp + ".box->scoped) free(" + tmp + ".box); }"};
    }
    if (deref(pr.second)->kind == "void")
        return {ind + pr.first + ";"};
    return {ind + "(void)(" + pr.first + ");"};
}

inline std::vector<std::string> Gen::_debug_hook_lines(Node* s, const std::string& ind, Node* funcdef) {
    std::map<std::string, Ty*> var_tys;
    if (funcdef) {
        auto* fi = _func_info(funcdef);
        if (fi) {
            for (size_t i = 0; i < funcdef->params.size() && i < fi->sig_p.size(); i++)
                var_tys[funcdef->params[i].name] = fi->sig_p[i];
            for (auto& kv : fi->locals_conc) var_tys[kv.first] = kv.second;
        }
    } else {
        var_tys = checker->global_conc;
    }
    int line = s->line;
    std::vector<std::string> out;
    out.push_back(ind + "{ if (pv_dbg_should_stop(" + std::to_string(line) + ")) {");
    out.push_back(ind + "    printf(\"stop at line " + std::to_string(line) + "\\n\");");
    out.push_back(ind + "    for (;;) {");
    out.push_back(ind + "        pv_dbg_prompt();");
    out.push_back(ind + "        if (!strcmp(pv_dbg_cmd, \"c\")) { pv_dbg_step = 0; break; }");
    out.push_back(ind + "        else if (!strcmp(pv_dbg_cmd, \"s\")) { pv_dbg_step = 1; break; }");
    out.push_back(ind + "        else if (!strncmp(pv_dbg_cmd, \"b \", 2)) { int _l = atoi(pv_dbg_cmd + 2); if (_l >= 0 && _l < 100000) pv_dbg_breaks[_l] = 1; printf(\"breakpoint at %d\\n\", _l); }");
    out.push_back(ind + "        else if (!strncmp(pv_dbg_cmd, \"p \", 2)) {");
    bool first = true;
    for (auto& kv : var_tys) {
        out.push_back(ind + "            " + std::string(first ? "if" : "else if") + " (!strcmp(pv_dbg_cmd + 2, \"" + kv.first + "\")) { " + print_fn(kv.second) + "(v_" + kv.first + "); putchar('\\n'); }");
        first = false;
    }
    if (!var_tys.empty()) out.push_back(ind + "            else printf(\"no such variable\\n\");");
    else out.push_back(ind + "            printf(\"no such variable\\n\");");
    out.push_back(ind + "        }");
    out.push_back(ind + "        else if (!strcmp(pv_dbg_cmd, \"bt\")) { pv_dbg_backtrace(); }");
    out.push_back(ind + "        else if (!strncmp(pv_dbg_cmd, \"w \", 2)) {");
    bool wfirst = true;
    for (auto& kv : var_tys) {
        out.push_back(ind + "            " + std::string(wfirst ? "if" : "else if") +
                      " (!strcmp(pv_dbg_cmd + 2, \"" + kv.first + "\")) { char _pv_wb[512]; pv_dbg_set_watch(\"" + kv.first +
                      "\", pv_dbg_str(" + tostr_fn(kv.second) + "(v_" + kv.first + "), _pv_wb, sizeof _pv_wb)); }");
        wfirst = false;
    }
    out.push_back(ind + "            else printf(\"no such variable\\n\");");
    out.push_back(ind + "        }");
    out.push_back(ind + "        else if (pv_dbg_cmd[0] == 'q') exit(0);");
    out.push_back(ind + "        else printf(\"commands: c continue, s step, b <line>, p <var>, w <var>, bt, q quit\\n\");");
    out.push_back(ind + "    }");
    out.push_back(ind + "} }");
    if (!var_tys.empty()) {
        out.push_back(ind + "if (!pv_dbg_step && pv_dbg_nwatch > 0) {");
        out.push_back(ind + "    char _pv_dbuf[512];");
        for (auto& kv : var_tys) {
            out.push_back(ind + "    { char _pv_wb[512]; snprintf(_pv_dbuf, sizeof _pv_dbuf, \"%s\", pv_dbg_str(" +
                          tostr_fn(kv.second) + "(v_" + kv.first + "), _pv_wb, sizeof _pv_wb));");
            out.push_back(ind + "        for (int _pv_wi = 0; _pv_wi < pv_dbg_nwatch; _pv_wi++) {");
            out.push_back(ind + "            if (!strcmp(pv_dbg_watch[_pv_wi], \"" + kv.first + "\") && strcmp(pv_dbg_wval[_pv_wi], _pv_dbuf)) {");
            out.push_back(ind + "                strcpy(pv_dbg_wval[_pv_wi], _pv_dbuf);");
            out.push_back(ind + "                printf(\"watch " + kv.first + " changed to %s\\n\", _pv_dbuf);");
            out.push_back(ind + "                pv_dbg_step = 1;");
            out.push_back(ind + "            }");
            out.push_back(ind + "        }");
            out.push_back(ind + "    }");
        }
        out.push_back(ind + "}");
    }
    return out;
}

inline std::vector<std::string> Gen::gen_stmts(const std::vector<Node*>& stmts, int level, Node* funcdef) {
    std::vector<std::string> lines;
    std::string ind = std::string(level * 4, ' ');
    for (auto* s : stmts) {
        if (debug_mode && s->k != "funcdef" && s->k != "classdef" && s->k != "enumdef" && s->k != "traitdef" && s->k != "impldef" && s->k != "externdef" && s->k != "import") {
            auto hl = _debug_hook_lines(s, ind, funcdef);
            lines.insert(lines.end(), hl.begin(), hl.end());
        }
        auto ls = gen_stmt(s, level, funcdef);
        lines.insert(lines.end(), ls.begin(), ls.end());
    }
    return lines;
}

inline std::string _pv_root_name(Node* e) {
    while (e && (e->k == "index" || e->k == "attr" || e->k == "slice")) {
        auto it = e->f.find("obj");
        e = it != e->f.end() ? it->second : nullptr;
    }
    if (e && e->k == "name") return e->name;
    return "";
}

inline bool _pv_walk_may_mutate(Node* o, const std::string& target) {
    if (!o) return false;
    if (o->k == "augassign" && o->name == target) return true;
    if (o->k == "indexassign" || o->k == "attrassign") {
        Node* ob = o->f.count("obj") ? o->f["obj"] : nullptr;
        Node* ex = o->f.count("expr") ? o->f["expr"] : nullptr;
        if (_pv_root_name(ob) == target || _pv_root_name(ex) == target) return true;
    }
    if (o->k == "method") {
        Node* ob = o->f.count("obj") ? o->f["obj"] : nullptr;
        if (_pv_root_name(ob) == target) return true;
        for (auto* a : o->child) if (_pv_root_name(a) == target) return true;
    }
    if (o->k == "call") {
        for (auto* a : o->child) if (_pv_root_name(a) == target) return true;
    }
    for (auto& kv : o->f) if (_pv_walk_may_mutate(kv.second, target)) return true;
    for (auto* c : o->child) if (_pv_walk_may_mutate(c, target)) return true;
    for (auto* c : o->child2) if (_pv_walk_may_mutate(c, target)) return true;
    for (auto& pr : o->pairs) {
        if (_pv_walk_may_mutate(pr.first, target) || _pv_walk_may_mutate(pr.second, target)) return true;
    }
    return false;
}

inline bool Gen::_body_may_mutate(std::vector<Node*>& body, const std::string& target) {
    for (auto* s : body) if (_pv_walk_may_mutate(s, target)) return true;
    return false;
}

inline std::vector<std::string> Gen::gen_for(Node* s, int level, Node* funcdef) {
    std::string ind = std::string(level * 4, ' ');
    int uid = counter++;
    Node* it = s->f["it"];
    std::string var = "v_" + s->name;
    std::vector<std::string> lines;
    if (it->k == "call" && it->f["fn"] && it->f["fn"]->k == "name" && it->f["fn"]->name == "range") {
        std::vector<std::string> codes;
        for (auto* a : it->child) codes.push_back(gen_expr(a).first);
        std::string lo = codes.size() == 1 ? "0" : codes[0];
        std::string hi = codes.size() == 1 ? codes[0] : codes[1];
        std::string step = codes.size() == 3 ? codes[2] : "1";
        lines.push_back(ind + "{");
        lines.push_back(ind + "    int64_t _pv_lo" + std::to_string(uid) + " = " + lo + ";");
        lines.push_back(ind + "    int64_t _pv_hi" + std::to_string(uid) + " = " + hi + ";");
        lines.push_back(ind + "    int64_t _pv_step" + std::to_string(uid) + " = " + step + ";");
        lines.push_back(ind + "    if (_pv_step" + std::to_string(uid) + " == 0) pv_bounds_fail(\"range step cannot be zero\");");
        lines.push_back(ind + "    for (int64_t _pv_i" + std::to_string(uid) + " = _pv_lo" + std::to_string(uid) + "; _pv_step" + std::to_string(uid) + " > 0 ? _pv_i" + std::to_string(uid) + " < _pv_hi" + std::to_string(uid) + " : _pv_i" + std::to_string(uid) + " > _pv_hi" + std::to_string(uid) + "; _pv_i" + std::to_string(uid) + " += _pv_step" + std::to_string(uid) + ") {");
        lines.push_back(ind + "        " + var + " = _pv_i" + std::to_string(uid) + ";");
        auto body = gen_stmts(s->child, level + 2, funcdef);
        lines.insert(lines.end(), body.begin(), body.end());
        lines.push_back(ind + "    }");
        lines.push_back(ind + "}");
        return lines;
    }
    auto oc_pr = gen_expr(it);
    Ty* ot = deref(oc_pr.second);
    std::string oc = oc_pr.first;
    if (ot->kind == "list") {
        std::string target = it->k == "name" ? it->name : "";
        bool may_mutate = target.empty() || _body_may_mutate(s->child, target);
        std::string snap = may_mutate ? _clone_if(oc, ot) : oc;
        lines.push_back(ind + "{");
        lines.push_back(ind + "    " + c_type(ot) + " _pv_v" + std::to_string(uid) + " = " + snap + ";");
        lines.push_back(ind + "    for (int64_t _pv_i" + std::to_string(uid) + " = 0; _pv_i" + std::to_string(uid) + " < _pv_v" + std::to_string(uid) + ".n; _pv_i" + std::to_string(uid) + "++) {");
        lines.push_back(ind + "        " + var + " = " + _clone_if("_pv_v" + std::to_string(uid) + ".d[_pv_i" + std::to_string(uid) + "]", ot->elem) + ";");
        auto body = gen_stmts(s->child, level + 2, funcdef);
        lines.insert(lines.end(), body.begin(), body.end());
        lines.push_back(ind + "    }");
        if (may_mutate) lines.push_back(ind + "    " + vec_prefix(ot->elem) + "free(_pv_v" + std::to_string(uid) + ");");
        lines.push_back(ind + "}");
        return lines;
    }
    if (ot->kind == "dict") {
        lines.push_back(ind + "{");
        lines.push_back(ind + "    " + c_type(Tnew("list", ot->elem)) + " _pv_v" + std::to_string(uid) + " = " + map_prefix(ot) + "keys(" + oc + ");");
        lines.push_back(ind + "    for (int64_t _pv_i" + std::to_string(uid) + " = 0; _pv_i" + std::to_string(uid) + " < _pv_v" + std::to_string(uid) + ".n; _pv_i" + std::to_string(uid) + "++) {");
        lines.push_back(ind + "        " + var + " = _pv_v" + std::to_string(uid) + ".d[_pv_i" + std::to_string(uid) + "];");
        auto body = gen_stmts(s->child, level + 2, funcdef);
        lines.insert(lines.end(), body.begin(), body.end());
        lines.push_back(ind + "    }");
        lines.push_back(ind + "}");
        return lines;
    }
    if (ot->kind == "str") {
        lines.push_back(ind + "{");
        lines.push_back(ind + "    PvStr _pv_s" + std::to_string(uid) + " = " + oc + ";");
        lines.push_back(ind + "    for (int64_t _pv_i" + std::to_string(uid) + " = 0; _pv_i" + std::to_string(uid) + " < _pv_s" + std::to_string(uid) + ".n; _pv_i" + std::to_string(uid) + "++) {");
        lines.push_back(ind + "        pv_str_decref(" + var + ");");
        lines.push_back(ind + "        " + var + " = pv_sidx_str(_pv_s" + std::to_string(uid) + ", _pv_i" + std::to_string(uid) + ");");
        auto body = gen_stmts(s->child, level + 2, funcdef);
        lines.insert(lines.end(), body.begin(), body.end());
        lines.push_back(ind + "    }");
        lines.push_back(ind + "}");
        return lines;
    }
    throw PvError("codegen: unsupported for-loop iterable", s->line);
}

inline std::vector<std::string> Gen::gen_stmt(Node* s, int level, Node* funcdef) {
    std::string ind = std::string(level * 4, ' ');
    std::string k = s->k;
    if (k == "import") return {ind + "/* import " + s->name + " */"};
    if (k == "externdef") return {ind + "/* extern " + s->name + " -> " + s->name2 + " */"};
    if (k == "enumdef") return {ind + "/* enum " + s->name + " */"};
    if (k == "traitdef" || k == "impldef") return {ind + "/* " + k + " */"};
    if (k == "annassign") {
        Ty* at = resolve_ty(s->ty ? s->ty : Tnew("var"), "int");
        // declared type comes from checker s->ty if set; fall back to ann-based via ty
        if (s->has_expr) {
            auto pr = gen_expr(s->f["expr"]);
            std::string ec = _promote(pr.first, pr.second, at);
            ec = _copy_for_assign(ec, at, s->f["expr"]);
            if (at->kind == "str") {
                std::string tmp = fresh("s");
                std::string init = _is_temp_str(s->f["expr"]) ? ec : "pv_str_retain(" + ec + ")";
                return {ind + "PvStr " + tmp + " = " + init + ";",
                        ind + "pv_str_decref(v_" + s->name + ");",
                        ind + "v_" + s->name + " = " + tmp + ";"};
            }
            if (at->kind == "list" || at->kind == "dict" || at->kind == "builder") {
                std::string tmp = fresh("c");
                std::vector<std::string> lines = {ind + c_type(at) + " " + tmp + " = " + ec + ";"};
                if (!cur_ptr_params.count(s->name)) {
                    auto fl = _free_value_lines(ind, "v_" + s->name, at);
                    lines.insert(lines.end(), fl.begin(), fl.end());
                }
                lines.push_back(ind + _deref_name(s->name) + " = " + tmp + ";");
                return lines;
            }
            ec = _cast_class(ec, pr.second, at);
            ec = _trait_wrap(ec, pr.second, at);
            return {ind + "v_" + s->name + " = " + ec + ";"};
        }
        return {ind + "v_" + s->name + " = " + zero_expr(at) + ";"};
    }
    if (k == "assign") {
        auto pr = gen_expr(s->f["expr"]);
        std::string ec = _copy_for_assign(pr.first, pr.second, s->f["expr"]);
        if (deref(pr.second)->kind == "str") {
            std::string tmp = fresh("s");
            std::string init = _is_temp_str(s->f["expr"]) ? ec : "pv_str_retain(" + ec + ")";
            return {ind + "PvStr " + tmp + " = " + init + ";",
                    ind + "pv_str_decref(v_" + s->name + ");",
                    ind + "v_" + s->name + " = " + tmp + ";"};
        }
        if (deref(pr.second)->kind == "list" || deref(pr.second)->kind == "dict" || deref(pr.second)->kind == "builder") {
            std::string tmp = fresh("c");
            std::vector<std::string> lines = {ind + c_type(deref(pr.second)) + " " + tmp + " = " + ec + ";"};
            if (!cur_ptr_params.count(s->name)) {
                auto fl = _free_value_lines(ind, "v_" + s->name, pr.second);
                lines.insert(lines.end(), fl.begin(), fl.end());
            }
            lines.push_back(ind + _deref_name(s->name) + " = " + tmp + ";");
            return lines;
        }
        ec = _cast_class(ec, pr.second, _var_ty(s->name, funcdef));
        ec = _trait_wrap(ec, pr.second, _var_ty(s->name, funcdef));
        return {ind + "v_" + s->name + " = " + ec + ";"};
    }
    if (k == "augassign" && s->f.count("target")) {
        Node* tgt = s->f["target"];
        auto vc_pr = gen_expr(s->f["expr"]);
        if (tgt->k == "attr") {
            auto oc_pr = gen_expr(tgt->f["obj"]);
            Ty* ot = deref(oc_pr.second);
            Ty* fty = nullptr;
            for (auto& fl : checker->classes[ot->cls]->fields_conc) if (std::get<0>(fl) == tgt->name) fty = std::get<1>(fl);
            std::string otmp = fresh("o");
            std::vector<std::string> lines = {ind + c_type(ot) + " " + otmp + " = " + oc_pr.first + ";"};
            std::string cur = "(" + otmp + "->" + tgt->name + ")";
            auto code_pr = gen_binop(s->op, cur, fty, vc_pr.first, vc_pr.second, s->line);
            if (deref(fty)->kind == "str") {
                std::string tmp = fresh("s");
                lines.push_back(ind + "PvStr " + tmp + " = " + code_pr.first + ";");
                lines.push_back(ind + "pv_str_decref(" + cur + ");");
                lines.push_back(ind + "(" + otmp + ")->" + tgt->name + " = " + tmp + ";");
            } else {
                lines.push_back(ind + "(" + otmp + ")->" + tgt->name + " = " + code_pr.first + ";");
            }
            return lines;
        }
        // index target
        auto oc_pr = gen_expr(tgt->f["obj"]);
        auto ic_pr = gen_expr(tgt->f["idx"]);
        Ty* ot = deref(oc_pr.second);
        if (ot->kind == "list") {
            Ty* curty = ot->elem;
            std::string otmp = fresh("o");
            std::string itmp = fresh("i");
            std::vector<std::string> lines = {ind + c_type(ot) + " " + otmp + " = " + oc_pr.first + ";",
                                              ind + "int64_t " + itmp + " = " + ic_pr.first + ";"};
            std::string cur = vec_prefix(curty) + "get(" + otmp + ", " + itmp + ")";
            auto code_pr = gen_binop(s->op, cur, curty, vc_pr.first, vc_pr.second, s->line);
            if (deref(curty)->kind == "str") {
                std::string tmp = fresh("s");
                lines.push_back(ind + "PvStr " + tmp + " = " + code_pr.first + ";");
                lines.push_back(ind + "pv_str_decref(" + cur + ");");
                lines.push_back(ind + vec_prefix(curty) + "set(" + otmp + ", " + itmp + ", " + tmp + ");");
            } else {
                lines.push_back(ind + vec_prefix(curty) + "set(" + otmp + ", " + itmp + ", " + code_pr.first + ");");
            }
            return lines;
        }
        if (ot->kind == "dict") {
            Ty* curty = ot->val;
            std::string addr, occ;
            std::vector<std::string> lines;
            if (tgt->f["obj"]->k == "name") {
                addr = _addr_of(tgt->f["obj"]->name);
                occ = oc_pr.first;
            } else if (tgt->f["obj"]->k == "attr") {
                auto o2 = gen_expr(tgt->f["obj"]->f["obj"]);
                addr = "&(" + o2.first + "->" + tgt->f["obj"]->name + ")";
                occ = "((" + o2.first + ")->" + tgt->f["obj"]->name + ")";
            } else {
                std::string otmp = fresh("o");
                lines.push_back(ind + c_type(ot) + " " + otmp + " = " + oc_pr.first + ";");
                addr = "&" + otmp;
                occ = otmp;
            }
            std::string cur = map_prefix(ot) + "get_or_abort(" + occ + ", " + ic_pr.first + ")";
            auto code_pr = gen_binop(s->op, cur, curty, vc_pr.first, vc_pr.second, s->line);
            if (deref(curty)->kind == "str") {
                std::string tmp = fresh("s");
                lines.push_back(ind + "PvStr " + tmp + " = " + code_pr.first + ";");
                lines.push_back(ind + "if (" + map_prefix(ot) + "contains(" + occ + ", " + ic_pr.first + ")) pv_str_decref(" + cur + ");");
                lines.push_back(ind + map_prefix(ot) + "set(" + addr + ", " + ic_pr.first + ", " + tmp + ");");
            } else {
                lines.push_back(ind + map_prefix(ot) + "set(" + addr + ", " + ic_pr.first + ", " + code_pr.first + ");");
            }
            return lines;
        }
        throw PvError("codegen: unsupported augmented assignment target", s->line);
    }
    if (k == "augassign") {
        Ty* lt = _var_ty(s->name, funcdef);
        auto pr = gen_expr(s->f["expr"]);
        std::string tgt_code = _deref_name(s->name);
        auto code_pr = gen_binop(s->op, tgt_code, lt, pr.first, pr.second, s->line);
        if (deref(lt)->kind == "str") {
            std::string tmp = fresh("s");
            return {ind + "PvStr " + tmp + " = " + code_pr.first + ";",
                    ind + "pv_str_decref(" + tgt_code + ");",
                    ind + tgt_code + " = " + tmp + ";"};
        }
        return {ind + tgt_code + " = " + code_pr.first + ";"};
    }
    if (k == "attrassign") {
        auto oc_pr = gen_expr(s->f["obj"]);
        auto vc_pr = gen_expr(s->f["expr"]);
        std::string vc = _copy_for_assign(vc_pr.first, vc_pr.second, s->f["expr"]);
        vc = _retain_if_borrowed_str(vc, vc_pr.second, s->f["expr"]);
        auto lines = _free_value_lines(ind, "((" + oc_pr.first + ")->" + s->name + ")", vc_pr.second);
        lines.push_back(ind + "(" + oc_pr.first + ")->" + s->name + " = " + vc + ";");
        return lines;
    }
    if (k == "indexassign") {
        auto oc_pr = gen_expr(s->f["obj"]);
        auto ic_pr = gen_expr(s->f["idx"]);
        auto vc_pr = gen_expr(s->f["expr"]);
        std::string vc = _copy_for_assign(vc_pr.first, vc_pr.second, s->f["expr"]);
        vc = _retain_if_borrowed_str(vc, vc_pr.second, s->f["expr"]);
        Ty* ot = deref(oc_pr.second);
        std::vector<std::string> lines;
        if (ot->kind == "dict") {
            if (s->f["obj"]->k != "name" && s->f["obj"]->k != "attr")
                throw PvError("dict assignment target must be a variable or object field in Pyvor", s->line);
            std::string olds = _elem_free_stmt(map_prefix(ot) + "get_or_abort(" + oc_pr.first + ", " + ic_pr.first + ")", ot->val);
            if (!olds.empty())
                lines.push_back(ind + "if (" + map_prefix(ot) + "contains(" + oc_pr.first + ", " + ic_pr.first + ")) " + olds);
            lines.push_back(ind + map_prefix(ot) + "set(&(" + oc_pr.first + "), " + ic_pr.first + ", " + vc + ");");
            return lines;
        }
        auto fl = _free_value_lines(ind, vec_prefix(ot->elem) + "get(" + oc_pr.first + ", " + ic_pr.first + ")", ot->elem);
        lines.insert(lines.end(), fl.begin(), fl.end());
        lines.push_back(ind + vec_prefix(ot->elem) + "set(" + oc_pr.first + ", " + ic_pr.first + ", " + vc + ");");
        return lines;
    }
    if (k == "exprstmt") return gen_expr_stmt_lines(s->f["expr"], ind);
    if (k == "try") {
        int uid = counter++;
        std::vector<Node*> handlers = s->child2;
        std::vector<std::string> lines;
        lines.push_back(ind + "{");
        lines.push_back(ind + "    jmp_buf _pv_try" + std::to_string(uid) + ";");
        lines.push_back(ind + "    int _pv_sv" + std::to_string(uid) + " = pv_jmp_depth;");
        lines.push_back(ind + "    if (setjmp(pv_jmp_stack[pv_jmp_depth++]) == 0) {");
        auto body = gen_stmts(s->child, level + 2, funcdef);
        lines.insert(lines.end(), body.begin(), body.end());
        lines.push_back(ind + "    } else {");
        bool first = true;
        for (auto* h : handlers) {
            if (h->name.empty()) {
                lines.push_back(first ? ind + "        if (1) {" : ind + "        else {");
            } else if (first) {
                lines.push_back(ind + "        if (strcmp(pv_error_kind_name(), \"" + h->name + "\") == 0) {");
            } else {
                lines.push_back(ind + "        else if (strcmp(pv_error_kind_name(), \"" + h->name + "\") == 0) {");
            }
            if (!h->name2.empty())
                lines.push_back(ind + "            v_" + h->name2 + " = pv_scopy(pv_error_msg, (int64_t)strlen(pv_error_msg));");
            auto hb = gen_stmts(h->child, level + 3, funcdef);
            lines.insert(lines.end(), hb.begin(), hb.end());
            lines.push_back(ind + "        }");
            first = false;
        }
        if (!handlers.empty() && !handlers.back()->name.empty())
            lines.push_back(ind + "        else { pv_jmp_depth = _pv_sv" + std::to_string(uid) + "; pv_bounds_fail(pv_error_msg); }");
        lines.push_back(ind + "    }");
        lines.push_back(ind + "    pv_jmp_depth = _pv_sv" + std::to_string(uid) + ";");
        lines.push_back(ind + "}");
        auto wasi_lines = gen_stmts(s->child, level, funcdef);
        std::vector<std::string> out = {ind + "#ifndef __wasi__"};
        out.insert(out.end(), lines.begin(), lines.end());
        out.push_back(ind + "#else");
        out.insert(out.end(), wasi_lines.begin(), wasi_lines.end());
        out.push_back(ind + "#endif");
        return out;
    }
    if (k == "match") {
        auto ec_pr = gen_expr(s->f["expr"]);
        Ty* et = ec_pr.second;
        std::string tmp = fresh("m");
        std::vector<std::string> lines = {ind + "{", ind + "    " + c_type(et) + " " + tmp + " = " + ec_pr.first + ";"};
        bool first = true;
        for (size_t ci = 0; ci < s->pairs.size(); ci++) {
            Node* blk = s->pairs[ci].second;
            Node* resolved = ci < s->child2.size() ? s->child2[ci] : nullptr;
            std::string kw = first ? "if" : "else if";
            if (!resolved) {
                lines.push_back(ind + "    else {");
            } else {
                lines.push_back(ind + "    " + kw + " ((" + tmp + ".tag == " + std::to_string(resolved->aux) + ")) {");
                for (size_t bi = 0; bi < resolved->strs.size(); bi++) {
                    auto& fl = resolved->rfields[bi];
                    std::string bc = tmp + ".u.v" + std::to_string(resolved->aux) + "." + std::get<0>(fl);
                    bc = _copy_for_assign(bc, std::get<1>(fl), resolved);
                    bc = _retain_if_borrowed_str(bc, std::get<1>(fl), resolved);
                    lines.push_back(ind + "        v_" + resolved->strs[bi] + " = " + bc + ";");
                }
            }
            auto body = gen_stmts(blk->child, level + 2, funcdef);
            lines.insert(lines.end(), body.begin(), body.end());
            lines.push_back(ind + "    }");
            first = false;
        }
        lines.push_back(ind + "}");
        return lines;
    }
    if (k == "if") {
        std::vector<std::string> lines;
        bool first = true;
        for (auto& pr : s->pairs) {
            auto cc = gen_expr(pr.first);
            std::string kw = first ? "if" : "else if";
            lines.push_back(ind + kw + " ((" + cc.first + ") != 0) {");
            auto body = gen_stmts(pr.second->child, level + 1, funcdef);
            lines.insert(lines.end(), body.begin(), body.end());
            lines.push_back(ind + "}");
            first = false;
        }
        if (!s->child2.empty()) {
            lines.push_back(ind + "else {");
            auto body = gen_stmts(s->child2[0]->child, level + 1, funcdef);
            lines.insert(lines.end(), body.begin(), body.end());
            lines.push_back(ind + "}");
        }
        return lines;
    }
    if (k == "while") {
        auto cc = gen_expr(s->f["cond"]);
        std::vector<std::string> lines = {ind + "while ((" + cc.first + ") != 0) {"};
        auto body = gen_stmts(s->child, level + 1, funcdef);
        lines.insert(lines.end(), body.begin(), body.end());
        lines.push_back(ind + "}");
        return lines;
    }
    if (k == "scope") {
        int uid = counter++;
        std::vector<std::string> lines;
        lines.push_back(ind + "{");
        lines.push_back(ind + "    PvScopeHolder* _pv_h" + std::to_string(uid) + " __attribute__((cleanup(pv_scope_cleanup))) = pv_scope_enter();");
        auto body = gen_stmts(s->child, level + 1, funcdef);
        lines.insert(lines.end(), body.begin(), body.end());
        lines.push_back(ind + "}");
        return lines;
    }
    if (k == "for") return gen_for(s, level, funcdef);
    if (k == "return") {
        if (!funcdef) {
            std::vector<std::string> lines;
            if (s->has_expr) {
                auto ec = gen_expr(s->f["expr"]);
                lines.push_back(ind + "(void)(" + ec.first + ");");
            }
            lines.push_back(ind + "return 0;");
            return lines;
        }
        auto* fi = _func_info(funcdef);
        Ty* ret = fi ? fi->sig_r : Tnew("void");
        auto decs = _free_local_lines(ind, funcdef);
        for (auto& n : _str_local_names(funcdef)) decs.push_back(ind + "pv_str_decref(v_" + n + ");");
        if (!s->has_expr) {
            if (deref(ret)->kind == "void") { decs.push_back(ind + "return;"); return decs; }
            decs.push_back(ind + "return " + zero_expr(ret) + ";");
            return decs;
        }
        auto ec_pr = gen_expr(s->f["expr"]);
        std::string ec = ec_pr.first;
        Ty* et = ec_pr.second;
        if (deref(ret)->kind == "void") {
            if (deref(et)->kind == "str" && _is_temp_str(s->f["expr"])) {
                std::string tmp = fresh("s");
                std::vector<std::string> lines = {ind + "PvStr " + tmp + " = " + ec + ";"};
                lines.insert(lines.end(), decs.begin(), decs.end());
                lines.push_back(ind + "pv_str_decref(" + tmp + ");");
                lines.push_back(ind + "return;");
                return lines;
            }
            if (!decs.empty()) {
                std::string tmp = fresh("r");
                std::vector<std::string> lines = {ind + c_type(deref(et)) + " " + tmp + " = " + ec + ";"};
                lines.insert(lines.end(), decs.begin(), decs.end());
                lines.push_back(ind + "return;");
                return lines;
            }
            return {ind + "(void)(" + ec + ");", ind + "return;"};
        }
        ec = _promote(ec, et, ret);
        ec = _copy_for_assign(ec, ret, s->f["expr"]);
        ec = _cast_class(ec, et, ret);
        ec = _trait_wrap(ec, et, ret);
        if (deref(ret)->kind == "str" && !_is_temp_str(s->f["expr"]))
            ec = "pv_str_retain(" + ec + ")";
        if (!decs.empty()) {
            std::string tmp = fresh("r");
            std::vector<std::string> lines = {ind + c_type(deref(ret)) + " " + tmp + " = " + ec + ";"};
            lines.insert(lines.end(), decs.begin(), decs.end());
            lines.push_back(ind + "return " + tmp + ";");
            return lines;
        }
        return {ind + "return " + ec + ";"};
    }
    if (k == "break") return {ind + "break;"};
    if (k == "continue") return {ind + "continue;"};
    if (k == "pass") return {ind + "(void)0;"};
    throw PvError("codegen: unsupported statement " + k, s->line);
}

inline std::string Gen::gen_function(Node* fd) {
    auto* fi = _func_info(fd);
    auto sigp = fi ? fi->sig_p : std::vector<Ty*>{};
    Ty* ret = fi ? fi->sig_r : Tnew("void");
    cur_ptr_params.clear();
    std::string ps;
    for (size_t i = 0; i < fd->params.size() && i < sigp.size(); i++) {
        if (!ps.empty()) ps += ", ";
        ps += _param_ctype(sigp[i]) + " v_" + fd->params[i].name;
        std::string kk = deref(sigp[i])->kind;
        if (kk == "list" || kk == "dict" || kk == "builder") cur_ptr_params.insert(fd->params[i].name);
    }
    std::vector<std::string> lines;
    std::string cname = fd->cname.empty() ? "pv_fn_" + fd->name : fd->cname;
    lines.push_back("static " + c_type(ret) + " " + cname + "(" + (ps.empty() ? std::string("void") : ps) + ") {");
    if (debug_mode) {
        lines.push_back("    pv_dbg_enter(\"" + c_escape(fd->qualname.empty() ? fd->name : fd->qualname) + "\");");
        lines.push_back("#if defined(__GNUC__) || defined(__clang__)");
        lines.push_back("    __attribute__((cleanup(pv_dbg_anchor_cleanup))) int _pv_dbg_anchor = 0; (void)_pv_dbg_anchor;");
        lines.push_back("#endif");
    }
    std::set<std::string> pnames;
    for (auto& p : fd->params) pnames.insert(p.name);
    if (fi) {
        for (auto& kv : fi->locals_conc) {
            if (pnames.count(kv.first)) continue;
            lines.push_back("    " + c_type(kv.second) + " v_" + kv.first + " = " + zero_expr(kv.second) + ";");
        }
    }
    auto body = gen_stmts(fd->child, 1, fd);
    lines.insert(lines.end(), body.begin(), body.end());
    for (auto& n : _str_local_names(fd)) lines.push_back("    pv_str_decref(v_" + n + ");");
    auto fl = _free_local_lines("    ", fd);
    lines.insert(lines.end(), fl.begin(), fl.end());
    if (deref(ret)->kind != "void")
        lines.push_back("    return " + zero_expr(ret) + ";");
    lines.push_back("}");
    cur_ptr_params.clear();
    return join_strs(lines, "\n") + "\n";
}

inline std::string Gen::_gen_thread_wrapper(const std::string& qual) {
    auto* fi = checker->funcs[qual];
    Node* fd = fi->node;
    std::vector<std::string> lines;
    lines.push_back("static void* " + _thr_name(qual) + "(void* _pv_boxv) {");
    lines.push_back("    PvThrBox* _pv_box = (PvThrBox*)_pv_boxv;");
    if (!fi->sig_p.empty()) {
        Ty* pty = deref(fi->sig_p[0]);
        std::string argc;
        if (pty->kind == "list" || pty->kind == "dict" || pty->kind == "builder")
            argc = "((" + c_type(pty) + "*)_pv_box->data)";
        else if (pty->kind == "class")
            argc = "((" + c_type(pty) + ")_pv_box->data)";
        else
            argc = "(*((" + c_type(pty) + "*)_pv_box->data))";
        lines.push_back("    (void)" + fd->cname + "(" + argc + ");");
        if (pty->kind != "class") lines.push_back("    free(_pv_box->data);");
    } else {
        lines.push_back("    (void)" + fd->cname + "();");
    }
    lines.push_back("    pv_thr_done[_pv_box->id] = 1;");
    lines.push_back("    free(_pv_box);");
    lines.push_back("    return NULL;");
    lines.push_back("}");
    return join_strs(lines, "\n") + "\n";
}

inline std::string Gen::generate() {
    collect();
    thread_wrappers.clear();
    std::vector<std::string> body_parts;
    for (auto* f : files) {
        cur_prefix = f->prefix;
        cur_aliases = f->aliases;
        for (auto* s : f->stmts) {
            if (s->k == "funcdef" && s->strs.empty())
                body_parts.push_back(gen_function(s));
        }
    }
    for (auto& iqual : checker->instantiated_quals) {
        auto* info = checker->funcs[iqual];
        cur_prefix = info->prefix;
        auto* ff = _file_for_prefix(info->prefix);
        if (ff) cur_aliases = ff->aliases;
        body_parts.push_back(gen_function(info->node));
    }
    {
        std::vector<std::string> cquals;
        for (auto& kv : checker->classes) cquals.push_back(kv.first);
        std::sort(cquals.begin(), cquals.end());
        for (auto& qual : cquals) {
            auto* ci = checker->classes[qual];
            auto* ff = _file_for_prefix(ci->prefix);
            cur_prefix = ff ? ff->prefix : ci->prefix;
            if (ff) cur_aliases = ff->aliases;
            for (auto& mkv : ci->methods) {
                if (!mkv.second->node->strs.empty()) continue; // generic originals generated per instantiation
                body_parts.push_back(gen_function(mkv.second->node));
            }
        }
    }
    auto* entry = files.empty() ? nullptr : files[0];
    cur_prefix = entry ? entry->prefix : "";
    cur_aliases = entry ? entry->aliases : std::map<std::string,std::pair<std::string,std::string>>{};
    cur_ptr_params.clear();
    std::vector<std::string> lines = {"int main(int argc, char** argv) {", "    pv_argc = argc; pv_argv = argv;"};
    if (debug_mode) lines.push_back("    pv_dbg_enter(\"main\");");
    std::string main_part;
    if (test_mode) {
        std::vector<Node*> tests;
        for (auto* s : stmts) if (s->k == "funcdef" && s->name.rfind("test_", 0) == 0 && s->params.empty()) tests.push_back(s);
        lines.push_back("    volatile int fails = 0;");
        lines.push_back("    pv_test_active = 1;");
        for (auto* t : tests) {
            auto* tfi = _func_info(t);
            std::string cn = tfi ? t->cname : "";
            lines.push_back("    if (setjmp(pv_test_jmp) == 0) { " + cn + "(); printf(\"PASS %s\\n\", \"" + t->name + "\"); } else { fails++; printf(\"FAIL %s\\n\", \"" + t->name + "\"); }");
        }
        lines.push_back("    pv_test_active = 0;");
        lines.push_back("    printf(\"%d/%d tests passed\\n\", " + std::to_string(tests.size()) + " - fails, " + std::to_string(tests.size()) + ");");
        lines.push_back("    return fails ? 1 : 0;");
        lines.push_back("}");
        main_part = join_strs(lines, "\n") + "\n";
    } else {
        for (auto& kv : checker->global_conc)
            lines.push_back("    " + c_type(kv.second) + " v_" + kv.first + " = " + zero_expr(kv.second) + ";");
        std::vector<Node*> top;
        for (auto* s : stmts) if (s->k != "funcdef" && s->k != "classdef" && s->k != "import") top.push_back(s);
        if (top.empty()) {
            auto it = checker->funcs.find("main");
            if (it != checker->funcs.end() && it->second->node->params.empty())
                lines.push_back("    " + it->second->node->cname + "();");
        } else {
            auto tls = gen_stmts(top, 1, nullptr);
            lines.insert(lines.end(), tls.begin(), tls.end());
        }
        lines.push_back("    return 0;");
        lines.push_back("}");
        main_part = join_strs(lines, "\n") + "\n";
    }
    std::vector<std::string> wrapper_parts;
    for (auto& q : thread_wrappers) wrapper_parts.push_back(_gen_thread_wrapper(q));
    std::string out;
    out += header();
    out += SCALAR_HELPERS;
    out += "\n";
    out += vec_helper_defs();
    out += map_helper_defs();
    out += result_helper_defs();
    out += task_helper_defs();
    out += split_join_defs();
    out += class_helper_defs();
    out += enum_helper_defs();
    out += trait_helper_defs();
    for (auto& b : body_parts) out += b;
    for (auto& w : wrapper_parts) out += w;
    out += main_part;
    return out;
}
