#pragma once
#include "gen2.h"

inline std::string Gen::map_helper_defs() {
    std::vector<std::string> out;
    std::vector<Ty*> maps;
    for (auto& kv : map_types) maps.push_back(kv.second);
    std::sort(maps.begin(), maps.end(), [](Ty* a, Ty* b){ return type_depth(a) < type_depth(b); });
    for (auto* mt : maps) {
        std::string pre = map_prefix(mt), mtname = map_type_name(mt);
        Ty* kt = mt->elem; Ty* vt = mt->val;
        std::string ktname = c_type(kt), vtname = c_type(vt);
        std::string eqk = _elem_eq("m->keys[idx]", "k", kt);
        std::string eqk_v = _elem_eq("m.keys[idx]", "k", kt);
        out.push_back("static inline void " + pre + "set(" + mtname + "* m, " + ktname + " k, " + vtname + " v) {\n"
            "    if (m->cap == 0 || (m->n + 1) * 10 > m->cap * 7) {\n"
            "        int64_t ncap = m->cap ? m->cap * 2 : 16;\n"
            "        " + ktname + "* nk = (" + ktname + "*)malloc((size_t)ncap * sizeof(" + ktname + "));\n"
            "        " + vtname + "* nv = (" + vtname + "*)malloc((size_t)ncap * sizeof(" + vtname + "));\n"
            "        unsigned char* nu = (unsigned char*)calloc((size_t)ncap, 1);\n"
            "        for (int64_t i = 0; i < m->cap; i++) {\n"
            "            if (m->used[i] != 1) continue;\n"
            "            uint64_t h = " + _map_hash_expr(kt, "m->keys[i]") + ";\n"
            "            int64_t idx = (int64_t)(h & (uint64_t)(ncap - 1));\n"
            "            while (nu[idx]) idx = (idx + 1) & (ncap - 1);\n"
            "            nk[idx] = m->keys[i]; nv[idx] = m->vals[i]; nu[idx] = 1;\n"
            "        }\n"
            "        free(m->keys); free(m->vals); free(m->used);\n"
            "        m->keys = nk; m->vals = nv; m->used = nu; m->cap = ncap;\n"
            "    }\n"
            "    uint64_t h = " + _map_hash_expr(kt, "k") + ";\n"
            "    int64_t mask = m->cap - 1;\n"
            "    int64_t idx = (int64_t)(h & (uint64_t)mask);\n"
            "    int64_t tomb = -1;\n"
            "    for (;;) {\n"
            "        if (m->used[idx] == 0) { if (tomb >= 0) idx = tomb; m->keys[idx] = k; m->vals[idx] = v; m->used[idx] = 1; m->n++; return; }\n"
            "        if (m->used[idx] == 2 && tomb < 0) tomb = idx;\n"
            "        if (m->used[idx] == 1 && (" + eqk + ")) { m->vals[idx] = v; return; }\n"
            "        idx = (idx + 1) & mask;\n"
            "    }\n}");
        out.push_back("static inline " + mtname + " " + pre + "clone(" + mtname + " m) {\n"
            "    " + mtname + " r = {0, 0, 0, 0, 0};\n"
            "    for (int64_t i = 0; i < m.cap; i++) if (m.used[i] == 1) " + pre + "set(&r, " + _clone_elem_expr("m.keys[i]", kt) + ", " + _clone_elem_expr("m.vals[i]", vt) + ");\n"
            "    return r;\n}");
        out.push_back("static inline void " + pre + "free(" + mtname + " m) {\n"
            "    for (int64_t i = 0; i < m.cap; i++) if (m.used[i] == 1) { " + _elem_free_stmt("m.keys[i]", kt) + " " + _elem_free_stmt("m.vals[i]", vt) + " }\n"
            "    free(m.keys); free(m.vals); free(m.used);\n}");
        out.push_back("static inline " + vtname + " " + pre + "get_or_abort(" + mtname + " m, " + ktname + " k) {\n"
            "    if (m.cap == 0) pv_bounds_fail(\"dict key not found\");\n"
            "    uint64_t h = " + _map_hash_expr(kt, "k") + ";\n"
            "    int64_t mask = m.cap - 1;\n"
            "    int64_t idx = (int64_t)(h & (uint64_t)mask);\n"
            "    for (;;) {\n"
            "        if (m.used[idx] == 0) pv_bounds_fail(\"dict key not found\");\n"
            "        if (m.used[idx] == 1 && (" + eqk_v + ")) return m.vals[idx];\n"
            "        idx = (idx + 1) & mask;\n"
            "    }\n}");
        out.push_back("static inline int " + pre + "contains(" + mtname + " m, " + ktname + " k) {\n"
            "    if (m.cap == 0) return 0;\n"
            "    uint64_t h = " + _map_hash_expr(kt, "k") + ";\n"
            "    int64_t mask = m.cap - 1;\n"
            "    int64_t idx = (int64_t)(h & (uint64_t)mask);\n"
            "    for (;;) {\n"
            "        if (m.used[idx] == 0) return 0;\n"
            "        if (m.used[idx] == 1 && (" + eqk_v + ")) return 1;\n"
            "        idx = (idx + 1) & mask;\n"
            "    }\n}");
        out.push_back("static inline int " + pre + "remove(" + mtname + "* m, " + ktname + " k) {\n"
            "    if (m->cap == 0) return 0;\n"
            "    uint64_t h = " + _map_hash_expr(kt, "k") + ";\n"
            "    int64_t mask = m->cap - 1;\n"
            "    int64_t idx = (int64_t)(h & (uint64_t)mask);\n"
            "    for (;;) {\n"
            "        if (m->used[idx] == 0) return 0;\n"
            "        if (m->used[idx] == 1 && (" + eqk + ")) { m->used[idx] = 2; m->n--; return 1; }\n"
            "        idx = (idx + 1) & mask;\n"
            "    }\n}");
        out.push_back("static inline " + c_type(Tnew("list", kt)) + " " + pre + "keys(" + mtname + " m) {\n"
            "    " + c_type(Tnew("list", kt)) + " r; r.d = NULL; r.n = 0; r.cap = 0;\n"
            "    for (int64_t i = 0; i < m.cap; i++) if (m.used[i] == 1) " + vec_prefix(kt) + "push(&r, m.keys[i]);\n"
            "    return r;\n}");
        out.push_back("static inline " + c_type(Tnew("list", vt)) + " " + pre + "values(" + mtname + " m) {\n"
            "    " + c_type(Tnew("list", vt)) + " r; r.d = NULL; r.n = 0; r.cap = 0;\n"
            "    for (int64_t i = 0; i < m.cap; i++) if (m.used[i] == 1) " + vec_prefix(vt) + "push(&r, m.vals[i]);\n"
            "    return r;\n}");
        out.push_back("static inline int " + pre + "eq(" + mtname + " a, " + mtname + " b) {\n"
            "    if (a.n != b.n) return 0;\n"
            "    for (int64_t i = 0; i < a.cap; i++) { if (a.used[i] == 1 && !" + pre + "contains(b, a.keys[i])) return 0; }\n"
            "    return 1;\n}");
        out.push_back("static void pv_print_" + suffix(mt) + "(" + mtname + " m) {\n"
            "    putchar('{');\n"
            "    int first = 1;\n"
            "    for (int64_t i = 0; i < m.cap; i++) {\n"
            "        if (m.used[i] != 1) continue;\n"
            "        if (!first) fputs(\", \", stdout);\n"
            "        first = 0;\n"
            "        " + print_fn(kt) + "(m.keys[i]);\n"
            "        fputs(\": \", stdout);\n"
            "        " + print_fn(vt) + "(m.vals[i]);\n"
            "    }\n"
            "    putchar('}');\n}");
        out.push_back("static PvStr pv_tostr_" + suffix(mt) + "(" + mtname + " m) {\n"
            "    PvStr r = (PvStr){\"{}\", 1};\n"
            "    int first = 1;\n"
            "    for (int64_t i = 0; i < m.cap; i++) {\n"
            "        if (m.used[i] != 1) continue;\n"
            "        if (!first) r = pv_scat(r, (PvStr){\", \", 2});\n"
            "        first = 0;\n"
            "        r = pv_scat(r, " + tostr_fn(kt) + "(m.keys[i]));\n"
            "        r = pv_scat(r, (PvStr){\": \", 2});\n"
            "        r = pv_scat(r, " + tostr_fn(vt) + "(m.vals[i]));\n"
            "    }\n"
            "    return pv_scat(r, (PvStr){\"}}\", 1});\n}");
    }
    std::string s;
    for (auto& x : out) { s += x; s += "\n"; }
    return s;
}

inline std::string Gen::task_helper_defs() {
    std::vector<std::string> out;
    for (auto& kv : checker->funcs) {
        auto* fd = kv.second->node;
        if (!fd->is_async) continue;
        std::string qual = kv.first;
        std::string san = san_name(qual);
        auto& sigp = kv.second->sig_p;
        Ty* ret = kv.second->sig_r;
        std::string callargs;
        for (size_t i = 0; i < sigp.size(); i++) { if (i) callargs += ", "; callargs += "b->p" + std::to_string(i); }
        std::string real = fd->cname;
        if (deref(ret)->kind == "void") {
            out.push_back("static void* pv_task_thread_" + san + "(void* data) {\n"
                "    PvTaskBox_" + san + "* b = (PvTaskBox_" + san + "*)((PvThrBox*)data)->data;\n"
                "    (void)" + real + "(" + callargs + ");\n"
                "    b->done = 1;\n"
                "    free(data);\n"
                "    return NULL;\n}");
        } else {
            out.push_back("static void* pv_task_thread_" + san + "(void* data) {\n"
                "    PvTaskBox_" + san + "* b = (PvTaskBox_" + san + "*)((PvThrBox*)data)->data;\n"
                "    b->result = " + real + "(" + callargs + ");\n"
                "    b->done = 1;\n"
                "    free(data);\n"
                "    return NULL;\n}");
        }
        std::string ps;
        for (size_t i = 0; i < sigp.size(); i++) { if (i) ps += ", "; ps += _param_ctype(sigp[i]) + " v_p" + std::to_string(i); }
        std::string assigns;
        for (size_t i = 0; i < sigp.size(); i++) assigns += "    b->p" + std::to_string(i) + " = v_p" + std::to_string(i) + ";\n";
        std::string wasi_call = deref(ret)->kind == "void" ? "(void)" + real + "(" + callargs + ");" : "b->result = " + real + "(" + callargs + ");";
        out.push_back("static PvTask_" + san + " pv_task_spawn_" + san + "(" + (ps.empty() ? std::string("void") : ps) + ") {\n"
            "    PvTaskBox_" + san + "* b = (PvTaskBox_" + san + "*)malloc(sizeof(PvTaskBox_" + san + "));\n"
            + assigns +
            "    b->done = 0; b->refs = 1; b->scoped = 0;\n"
            "#ifndef __wasi__\n"
            "    PvTask_" + san + " t; t.box = b; t.tid = pv_thread_start(pv_task_thread_" + san + ", b); if (t.tid < 0) { " + (deref(ret)->kind == "void" ? "(void)" + real + "(" + callargs + ");" : "b->result = " + real + "(" + callargs + ");") + " b->done = 1; } pv_scope_register(t.tid, &b->done, b); return t;\n"
            "#else\n"
            "    " + wasi_call + "\n"
            "    b->done = 1;\n"
            "    pv_scope_register(-1, &b->done, b);\n"
            "    PvTask_" + san + " t; t.box = b; t.tid = -1; return t;\n"
            "#endif\n}");
    }
    std::string s;
    for (auto& x : out) { s += x; s += "\n"; }
    return s;
}

inline std::string Gen::result_helper_defs() {
    std::vector<std::string> out;
    std::vector<Ty*> results;
    for (auto& kv : result_types) results.push_back(kv.second);
    std::sort(results.begin(), results.end(), [](Ty* a, Ty* b){ return type_depth(a) < type_depth(b); });
    for (auto* rt : results) {
        std::string pre = result_prefix(rt), rtname = result_type_name(rt);
        Ty* et = rt->elem;
        Ty* vt = rt->val;
        out.push_back("static inline " + rtname + " " + pre + "ok(" + c_type(et) + " v) { " + rtname + " r; r.tag = 1; r.u.ok = v; return r; }");
        out.push_back("static inline " + rtname + " " + pre + "err(" + c_type(vt) + " v) { " + rtname + " r; r.tag = 0; r.u.err = v; return r; }");
        out.push_back("static inline int " + pre + "is_ok(" + rtname + " r) { return r.tag != 0; }");
        out.push_back("static inline " + c_type(et) + " " + pre + "unwrap_ok(" + rtname + " r) { if (!r.tag) pv_bounds_fail(\"ok() called on Err\"); return r.u.ok; }");
        out.push_back("static inline " + c_type(vt) + " " + pre + "unwrap_err(" + rtname + " r) { if (r.tag) pv_bounds_fail(\"err() called on Ok\"); return r.u.err; }");
        std::string okeq = _elem_eq("a.u.ok", "b.u.ok", et);
        std::string erreq = _elem_eq("a.u.err", "b.u.err", vt);
        out.push_back("static inline int " + pre + "eq(" + rtname + " a, " + rtname + " b) {\n    if (a.tag != b.tag) return 0;\n    return a.tag ? (" + okeq + ") : (" + erreq + ");\n}");
        out.push_back("static void pv_print_" + suffix(rt) + "(" + rtname + " r) {\n    if (r.tag) { fputs(\"Ok(\", stdout); " + print_fn(et) + "(r.u.ok); } else { fputs(\"Err(\", stdout); " + print_fn(vt) + "(r.u.err); }\n    putchar(')');\n}");
        out.push_back("static PvStr pv_tostr_" + suffix(rt) + "(" + rtname + " r) {\n    if (r.tag) return pv_scat(pv_slit(\"Ok(\"), pv_scat(" + tostr_fn(et) + "(r.u.ok), pv_slit(\")\")));\n    return pv_scat(pv_slit(\"Err(\"), pv_scat(" + tostr_fn(vt) + "(r.u.err), pv_slit(\")\")));\n}");
    }
    std::string s;
    for (auto& x : out) { s += x; s += "\n"; }
    return s;
}

inline std::string Gen::split_join_defs() {
    return R"PYVOR(
static PvVec_str pv_ssplit(PvStr s, PvStr sep) {
    PvVec_str v; v.d = NULL; v.n = 0; v.cap = 0;
    if (sep.n == 0) { pv_vec_str_push(&v, pv_scopy(s.p, s.n)); return v; }
    int64_t start = 0;
    for (int64_t i = 0; i + sep.n <= s.n; i++) {
        if (memcmp(s.p + i, sep.p, (size_t)sep.n) == 0) {
            pv_vec_str_push(&v, pv_scopy(s.p + start, i - start));
            i += sep.n - 1; start = i + 1;
        }
    }
    pv_vec_str_push(&v, pv_scopy(s.p + start, s.n - start));
    return v;
}
static PvStr pv_sjoin(PvStr sep, PvVec_str xs) {
    PvStr r = (PvStr){0,0};
    for (int64_t i = 0; i < xs.n; i++) {
        if (i) r = pv_scat(r, sep);
        r = pv_scat(r, xs.d[i]);
    }
    return r;
}
)PYVOR";
}

inline std::string Gen::class_helper_defs() {
    std::vector<std::string> out;
    std::vector<std::string> quals;
    for (auto& kv : checker->classes) quals.push_back(kv.first);
    std::sort(quals.begin(), quals.end());
    for (auto& qual : quals) {
        auto* ci = checker->classes[qual];
        std::string shortname = qual.substr(qual.rfind('.') == std::string::npos ? 0 : qual.rfind('.') + 1);
        std::string sname = cls_struct(qual);
        auto& fields = ci->fields_conc;
        std::vector<std::string> lines;
        lines.push_back("static void pv_print_" + suffix(Tnew("class", nullptr, nullptr, qual)) + "(" + sname + "* o) {");
        lines.push_back("    if (!o) { fputs(\"None\", stdout); return; }");
        lines.push_back("    fputs(\"" + c_escape(shortname) + "(\", stdout);");
        for (size_t i = 0; i < fields.size(); i++) {
            if (i) lines.push_back("    fputs(\", \", stdout);");
            lines.push_back("    fputs(\"" + c_escape(std::get<0>(fields[i])) + "=\", stdout);");
            lines.push_back("    " + print_fn(std::get<1>(fields[i])) + "(o->" + std::get<0>(fields[i]) + ");");
        }
        lines.push_back("    putchar(')');");
        lines.push_back("}");
        out.push_back(join_strs(lines, "\n"));
        lines.clear();
        lines.push_back("static PvStr pv_tostr_" + suffix(Tnew("class", nullptr, nullptr, qual)) + "(" + sname + "* o) {");
        lines.push_back("    if (!o) return (PvStr){\"None\", 4};");
        lines.push_back("    PvStr r = pv_slit(\"" + c_escape(shortname) + "(\");");
        for (size_t i = 0; i < fields.size(); i++) {
            if (i) lines.push_back("    r = pv_scat(r, (PvStr){\", \", 2});");
            lines.push_back("    r = pv_scat(r, pv_slit(\"" + c_escape(std::get<0>(fields[i])) + "=\"));");
            lines.push_back("    r = pv_scat(r, " + tostr_fn(std::get<1>(fields[i])) + "(o->" + std::get<0>(fields[i]) + "));");
        }
        lines.push_back("    return pv_scat(r, (PvStr){\")\", 1});");
        lines.push_back("}");
        out.push_back(join_strs(lines, "\n"));
        std::string ps;
        for (auto& fl : fields) {
            if (!ps.empty()) ps += ", ";
            ps += c_type(std::get<1>(fl)) + " v_" + std::get<0>(fl);
        }
        lines.clear();
        lines.push_back("static " + sname + "* pv_new_" + san_name(qual) + "(" + (ps.empty() ? std::string("void") : ps) + ") {");
        lines.push_back("    " + sname + "* o = (" + sname + "*)malloc(sizeof(" + sname + "));");
        for (auto& fl : fields) lines.push_back("    o->" + std::get<0>(fl) + " = v_" + std::get<0>(fl) + ";");
        lines.push_back("    return o;");
        lines.push_back("}");
        out.push_back(join_strs(lines, "\n"));
    }
    std::string s;
    for (auto& x : out) { s += x; s += "\n"; }
    return s;
}

inline std::string Gen::enum_helper_defs() {
    std::vector<std::string> out;
    std::vector<std::string> quals;
    for (auto& kv : checker->enums) quals.push_back(kv.first);
    std::sort(quals.begin(), quals.end());
    for (auto& qual : quals) {
        auto& einfo = checker->enums[qual];
        std::string etname = "PvEnum_" + san_name(qual);
        std::string shortname = qual.substr(qual.rfind('.') == std::string::npos ? 0 : qual.rfind('.') + 1);
        std::vector<std::string> lines;
        lines.push_back("static int pv_enum_" + san_name(qual) + "_eq(" + etname + " a, " + etname + " b) {");
        lines.push_back("    if (a.tag != b.tag) return 0;");
        for (size_t idx = 0; idx < einfo.variants.size(); idx++) {
            for (auto& fld : einfo.variants[idx].second) {
                std::string eq = _elem_eq("a.u.v" + std::to_string(idx) + "." + fld.first, "b.u.v" + std::to_string(idx) + "." + fld.first, fld.second);
                lines.push_back("    if (a.tag == " + std::to_string(idx) + " && !(" + eq + ")) return 0;");
            }
        }
        lines.push_back("    return 1;");
        lines.push_back("}");
        out.push_back(join_strs(lines, "\n"));
        lines.clear();
        lines.push_back("static void pv_print_enum_" + san_name(qual) + "(" + etname + " v) {");
        lines.push_back("    switch (v.tag) {");
        for (size_t idx = 0; idx < einfo.variants.size(); idx++) {
            auto& vn = einfo.variants[idx].first;
            auto& fields = einfo.variants[idx].second;
            if (!fields.empty()) {
                lines.push_back("        case " + std::to_string(idx) + ": fputs(\"" + shortname + "." + vn + "(\", stdout);");
                for (size_t fi = 0; fi < fields.size(); fi++) {
                    if (fi) lines.push_back("            fputs(\", \", stdout);");
                    lines.push_back("            fputs(\"" + fields[fi].first + "=\", stdout); " + print_fn(fields[fi].second) + "(v.u.v" + std::to_string(idx) + "." + fields[fi].first + ");");
                }
                lines.push_back("            fputc(')', stdout); break;");
            } else {
                lines.push_back("        case " + std::to_string(idx) + ": fputs(\"" + shortname + "." + vn + "\", stdout); break;");
            }
        }
        lines.push_back("        default: fputs(\"<unknown variant>\", stdout); break;");
        lines.push_back("    }");
        lines.push_back("}");
        out.push_back(join_strs(lines, "\n"));
        lines.clear();
        lines.push_back("static PvStr pv_tostr_enum_" + san_name(qual) + "(" + etname + " v) {");
        lines.push_back("    PvBuilder b = {0,0,0};");
        lines.push_back("    switch (v.tag) {");
        for (size_t idx = 0; idx < einfo.variants.size(); idx++) {
            auto& vn = einfo.variants[idx].first;
            auto& fields = einfo.variants[idx].second;
            if (!fields.empty()) {
                std::string hdr = shortname + "." + vn + "(";
                lines.push_back("        case " + std::to_string(idx) + ": pv_sb_push(&b, (PvStr){\"" + hdr + "\", " + std::to_string(hdr.size()) + "});");
                for (size_t fi = 0; fi < fields.size(); fi++) {
                    if (fi) lines.push_back("            pv_sb_push(&b, (PvStr){\", \", 2});");
                    std::string fn = fields[fi].first;
                    lines.push_back("            pv_sb_push(&b, (PvStr){\"" + fn + "=\", " + std::to_string(fn.size() + 1) + "});");
                    lines.push_back("            { PvStr _pv_tf = " + tostr_fn(fields[fi].second) + "(v.u.v" + std::to_string(idx) + "." + fn + "); pv_sb_push(&b, _pv_tf); pv_str_decref(_pv_tf); }");
                }
                lines.push_back("            pv_sb_push(&b, (PvStr){\")\", 1}); break;");
            } else {
                std::string nm = shortname + "." + vn;
                lines.push_back("        case " + std::to_string(idx) + ": pv_sb_push(&b, (PvStr){\"" + nm + "\", " + std::to_string(nm.size()) + "}); break;");
            }
        }
        lines.push_back("        default: pv_sb_push(&b, (PvStr){\"<unknown>\", 9}); break;");
        lines.push_back("    }");
        lines.push_back("    PvStr r = pv_sb_build(b); free(b.p); return r;");
        lines.push_back("}");
        out.push_back(join_strs(lines, "\n"));
    }
    std::string s;
    for (auto& x : out) { s += x; s += "\n"; }
    return s;
}

inline std::string Gen::trait_helper_defs() {
    std::vector<std::string> out;
    std::vector<std::string> quals;
    for (auto& kv : checker->traits) quals.push_back(kv.first);
    std::sort(quals.begin(), quals.end());
    for (auto& qual : quals) {
        std::string ttname = "PvTrait_" + san_name(qual);
        auto impls_it = checker->trait_impls.find(qual);
        std::vector<std::string> impls = impls_it == checker->trait_impls.end() ? std::vector<std::string>{} : impls_it->second;
        std::vector<std::string> lines;
        lines.push_back("static void pv_print_trait_" + san_name(qual) + "(" + ttname + " v) {");
        lines.push_back("    switch (v.tag) {");
        for (size_t idx = 0; idx < impls.size(); idx++)
            lines.push_back("        case " + std::to_string(idx) + ": " + print_fn(Tnew("class", nullptr, nullptr, impls[idx])) + "((" + cls_struct(impls[idx]) + "*)v.obj); break;");
        lines.push_back("        default: fputs(\"<trait: none>\", stdout); break;");
        lines.push_back("    }");
        lines.push_back("}");
        out.push_back(join_strs(lines, "\n"));
        lines.clear();
        lines.push_back("static PvStr pv_tostr_trait_" + san_name(qual) + "(" + ttname + " v) {");
        lines.push_back("    switch (v.tag) {");
        for (size_t idx = 0; idx < impls.size(); idx++)
            lines.push_back("        case " + std::to_string(idx) + ": return " + tostr_fn(Tnew("class", nullptr, nullptr, impls[idx])) + "((" + cls_struct(impls[idx]) + "*)v.obj);");
        lines.push_back("        default: return pv_scopy(\"<trait: none>\", 13);");
        lines.push_back("    }");
        lines.push_back("}");
        out.push_back(join_strs(lines, "\n"));
    }
    std::string s;
    for (auto& x : out) { s += x; s += "\n"; }
    return s;
}
