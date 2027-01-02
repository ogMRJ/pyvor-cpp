#pragma once
#include "gen1.h"

inline std::string Gen::vec_helper_defs() {
    std::vector<std::string> out;
    std::vector<Ty*> vecs;
    for (auto& kv : vec_types) vecs.push_back(kv.second);
    std::sort(vecs.begin(), vecs.end(), [](Ty* a, Ty* b){ return type_depth(a) < type_depth(b); });
    for (auto* vt : vecs) {
        Ty* et = vt->elem;
        std::string vtname = c_type(vt), etname = c_type(et), pre = vec_prefix(et);
        out.push_back("static inline " + vtname + " " + pre + "from(const " + etname + "* a, int64_t n) {\n"
            "    " + vtname + " v; v.n = n; v.cap = n; v.d = NULL;\n"
            "    if (n > 0) { v.d = (" + etname + "*)malloc((size_t)n * sizeof(" + etname + ")); memcpy(v.d, a, (size_t)n * sizeof(" + etname + ")); }\n"
            "    return v;\n}");
        out.push_back("static inline " + vtname + " " + pre + "clone(" + vtname + " v) {\n"
            "    " + vtname + " r; r.d = NULL; r.n = 0; r.cap = 0;\n"
            "    for (int64_t i = 0; i < v.n; i++) " + pre + "push(&r, " + _clone_elem_expr("v.d[i]", et) + ");\n"
            "    return r;\n}");
        out.push_back("static inline void " + pre + "free(" + vtname + " v) {\n"
            "    for (int64_t i = 0; i < v.n; i++) { " + _elem_free_stmt("v.d[i]", et) + " }\n"
            "    free(v.d);\n}");
        out.push_back("static inline void " + pre + "push(" + vtname + "* v, " + etname + " x) {\n"
            "    if (__builtin_expect(v->n >= v->cap, 0)) { int64_t nc = v->cap ? v->cap * 2 : 4; v->d = (" + etname + "*)realloc(v->d, (size_t)nc * sizeof(" + etname + ")); v->cap = nc; }\n"
            "    v->d[v->n++] = x;\n}");
        out.push_back("static inline void " + pre + "reserve(" + vtname + "* v, int64_t want) {\n"
            "    if (want > v->cap) { v->d = (" + etname + "*)realloc(v->d, (size_t)want * sizeof(" + etname + ")); v->cap = want; }\n}");
        out.push_back("static inline " + etname + " " + pre + "get(" + vtname + " v, int64_t i) {\n"
            "    if (i < 0) i += v.n;\n"
            "    if (__builtin_expect((uint64_t)i >= (uint64_t)v.n, 0)) pv_bounds_fail(\"list index out of range\");\n"
            "    return v.d[i];\n}");
        out.push_back("static inline void " + pre + "set(" + vtname + " v, int64_t i, " + etname + " x) {\n"
            "    if (i < 0) i += v.n;\n"
            "    if (__builtin_expect((uint64_t)i >= (uint64_t)v.n, 0)) pv_bounds_fail(\"list index out of range\");\n"
            "    v.d[i] = x;\n}");
        out.push_back("static inline " + vtname + " " + pre + "cat(" + vtname + " a, " + vtname + " b) {\n"
            "    " + vtname + " v; v.n = a.n + b.n; v.cap = v.n; v.d = NULL;\n"
            "    if (v.n > 0) { v.d = (" + etname + "*)malloc((size_t)v.n * sizeof(" + etname + ")); if (a.n > 0) memcpy(v.d, a.d, (size_t)a.n * sizeof(" + etname + ")); if (b.n > 0) memcpy(v.d + a.n, b.d, (size_t)b.n * sizeof(" + etname + ")); }\n"
            "    return v;\n}");
        out.push_back("static inline int " + pre + "eq(" + vtname + " a, " + vtname + " b) {\n"
            "    if (a.n != b.n) return 0;\n"
            "    for (int64_t i = 0; i < a.n; i++) { if (!(" + _elem_eq("a.d[i]", "b.d[i]", et) + ")) return 0; }\n"
            "    return 1;\n}");
        if (et->kind == "int" || et->kind == "float" || et->kind == "bool" || et->kind == "str") {
            std::string cmpfn = "pv_vec_cmp_" + suffix(et);
            std::string cmpexpr;
            if (et->kind == "str") cmpexpr = "return pv_scmp(*(const PvStr*)a, *(const PvStr*)b);";
            else cmpexpr = "return (*(const " + etname + "*)a > *(const " + etname + "*)b) - (*(const " + etname + "*)a < *(const " + etname + "*)b);";
            out.push_back("static int " + cmpfn + "(const void* a, const void* b) { " + cmpexpr + " }");
            out.push_back("static inline " + vtname + " " + pre + "sort(" + vtname + " v) {\n"
                "    " + vtname + " r = " + pre + "from(v.d, v.n);\n"
                "    if (r.n > 1) qsort(r.d, (size_t)r.n, sizeof(" + etname + "), " + cmpfn + ");\n"
                "    return r;\n}");
            out.push_back("static inline int64_t " + pre + "indexof(" + vtname + " v, " + etname + " x) {\n"
                "    for (int64_t i = 0; i < v.n; i++) { if (" + _elem_eq("v.d[i]", "x", et) + ") return i; }\n"
                "    return -1;\n}");
        }
        if (et->kind == "int" || et->kind == "float") {
            std::string zero = et->kind == "int" ? "0" : "0.0";
            out.push_back("static inline " + etname + " " + pre + "sum(" + vtname + " v) {\n"
                "    " + etname + " s = " + zero + ";\n"
                "    for (int64_t i = 0; i < v.n; i++) s += v.d[i];\n"
                "    return s;\n}");
            out.push_back("static inline " + etname + " " + pre + "min(" + vtname + " v) {\n"
                "    if (v.n == 0) return " + zero + ";\n"
                "    " + etname + " m = v.d[0];\n"
                "    for (int64_t i = 1; i < v.n; i++) if (v.d[i] < m) m = v.d[i];\n"
                "    return m;\n}");
            out.push_back("static inline " + etname + " " + pre + "max(" + vtname + " v) {\n"
                "    if (v.n == 0) return " + zero + ";\n"
                "    " + etname + " m = v.d[0];\n"
                "    for (int64_t i = 1; i < v.n; i++) if (v.d[i] > m) m = v.d[i];\n"
                "    return m;\n}");
            out.push_back("static inline int64_t " + pre + "binary(" + vtname + " v, " + etname + " x) {\n"
                "    int64_t lo = 0, hi = v.n - 1;\n"
                "    while (lo <= hi) { int64_t mid = lo + (hi - lo) / 2;\n"
                "        if (v.d[mid] == x) return mid;\n"
                "        if (v.d[mid] < x) lo = mid + 1; else hi = mid - 1; }\n"
                "    return -1;\n}");
        }
        if (et->kind == "float") {
            out.push_back("static inline double " + pre + "mean(" + vtname + " v) {\n"
                "    if (v.n == 0) return 0.0;\n"
                "    return " + pre + "sum(v) / (double)v.n;\n}");
            out.push_back("static inline " + vtname + " " + pre + "vadd(" + vtname + " a, " + vtname + " b) {\n"
                "    if (a.n != b.n) pv_bounds_fail(\"simd operands must have the same length\");\n"
                "    " + vtname + " r; r.n = a.n; r.cap = a.n; r.d = NULL;\n"
                "    if (a.n > 0) { r.d = (double*)malloc((size_t)a.n * sizeof(double)); pv_simd_vadd(a.d, b.d, r.d, a.n); }\n"
                "    return r;\n}");
            out.push_back("static inline " + vtname + " " + pre + "vmul(" + vtname + " a, " + vtname + " b) {\n"
                "    if (a.n != b.n) pv_bounds_fail(\"simd operands must have the same length\");\n"
                "    " + vtname + " r; r.n = a.n; r.cap = a.n; r.d = NULL;\n"
                "    if (a.n > 0) { r.d = (double*)malloc((size_t)a.n * sizeof(double)); pv_simd_vmul(a.d, b.d, r.d, a.n); }\n"
                "    return r;\n}");
            out.push_back("static inline " + vtname + " " + pre + "vadd_scalar(" + vtname + " a, double s) {\n"
                "    " + vtname + " r; r.n = a.n; r.cap = a.n; r.d = NULL;\n"
                "    if (a.n > 0) { r.d = (double*)malloc((size_t)a.n * sizeof(double)); pv_simd_vadd_scalar(a.d, s, r.d, a.n); }\n"
                "    return r;\n}");
            out.push_back("static inline " + vtname + " " + pre + "vmul_scalar(" + vtname + " a, double s) {\n"
                "    " + vtname + " r; r.n = a.n; r.cap = a.n; r.d = NULL;\n"
                "    if (a.n > 0) { r.d = (double*)malloc((size_t)a.n * sizeof(double)); pv_simd_vmul_scalar(a.d, s, r.d, a.n); }\n"
                "    return r;\n}");
            out.push_back("static inline double " + pre + "vdot(" + vtname + " a, " + vtname + " b) {\n"
                "    if (a.n != b.n) pv_bounds_fail(\"simd operands must have the same length\");\n"
                "    double s = 0.0;\n"
                "    s = pv_simd_vdot(a.d, b.d, a.n);\n"
                "    return s;\n}");
            out.push_back("static inline double " + pre + "vsum(" + vtname + " v) {\n"
                "    double s = 0.0;\n"
                "    for (int64_t i = 0; i < v.n; i++) s += v.d[i];\n"
                "    return s;\n}");
            out.push_back("static inline double " + pre + "vmin(" + vtname + " v) {\n"
                "    if (v.n == 0) return 0.0;\n"
                "    double m = v.d[0];\n"
                "    for (int64_t i = 1; i < v.n; i++) if (v.d[i] < m) m = v.d[i];\n"
                "    return m;\n}");
            out.push_back("static inline double " + pre + "vmax(" + vtname + " v) {\n"
                "    if (v.n == 0) return 0.0;\n"
                "    double m = v.d[0];\n"
                "    for (int64_t i = 1; i < v.n; i++) if (v.d[i] > m) m = v.d[i];\n"
                "    return m;\n}");
        }
        out.push_back("static inline " + etname + " " + pre + "pop(" + vtname + "* v) {\n"
            "    if (v->n == 0) pv_bounds_fail(\"pop from empty list\");\n"
            "    return v->d[--v->n];\n}");
        out.push_back("static inline void " + pre + "insert(" + vtname + "* v, int64_t i, " + etname + " x) {\n"
            "    if (i < 0) i += v->n;\n"
            "    if (i < 0) i = 0;\n"
            "    if (i > v->n) i = v->n;\n"
            "    if (v->n >= v->cap) { int64_t nc = v->cap ? v->cap * 2 : 4; v->d = (" + etname + "*)realloc(v->d, (size_t)nc * sizeof(" + etname + ")); v->cap = nc; }\n"
            "    memmove(v->d + i + 1, v->d + i, (size_t)(v->n - i) * sizeof(" + etname + "));\n"
            "    v->d[i] = x; v->n++;\n}");
        out.push_back("static inline int " + pre + "remove(" + vtname + "* v, " + etname + " x) {\n"
            "    for (int64_t i = 0; i < v->n; i++) { if (" + _elem_eq("v->d[i]", "x", et) + ") { memmove(v->d + i, v->d + i + 1, (size_t)(v->n - i - 1) * sizeof(" + etname + ")); v->n--; return 1; } }\n"
            "    return 0;\n}");
        if (et->kind == "int" || et->kind == "float" || et->kind == "bool" || et->kind == "str") {
            out.push_back("static inline int64_t " + pre + "count(" + vtname + " v, " + etname + " x) {\n"
                "    int64_t c = 0;\n"
                "    for (int64_t i = 0; i < v.n; i++) { if (" + _elem_eq("v.d[i]", "x", et) + ") c++; }\n"
                "    return c;\n}");
        }
        out.push_back("static inline " + vtname + " " + pre + "slice(" + vtname + " v, int64_t lo, int64_t hi, int64_t step, int has_lo, int has_hi) {\n"
            "    if (step == 0) pv_bounds_fail(\"slice step cannot be zero\");\n"
            "    int64_t n = v.n, start, stop;\n"
            "    if (step > 0) {\n"
            "        start = has_lo ? lo : 0; stop = has_hi ? hi : n;\n"
            "        if (start < 0) start += n; if (stop < 0) stop += n;\n"
            "        if (start < 0) start = 0; if (start > n) start = n;\n"
            "        if (stop < 0) stop = 0; if (stop > n) stop = n;\n"
            "    } else {\n"
            "        start = has_lo ? lo : n - 1; stop = has_hi ? hi : -1;\n"
            "        if (start < 0) start += n; if (has_hi && stop < 0) stop += n;\n"
            "        if (start >= n) start = n - 1; if (start < -1) start = -1;\n"
            "        if (stop >= n) stop = n - 1; if (stop < -1) stop = -1;\n"
            "    }\n"
            "    " + vtname + " r; r.d = NULL; r.n = 0; r.cap = 0;\n"
            "    if (step > 0) { for (int64_t i = start; i < stop; i += step) " + pre + "push(&r, v.d[i]); }\n"
            "    else { for (int64_t i = start; i > stop; i += step) { if (i < 0 || i >= n) break; " + pre + "push(&r, v.d[i]); } }\n"
            "    return r;\n}");
        out.push_back("static void pv_print_" + suffix(vt) + "(" + vtname + " v) {\n"
            "    putchar('[');\n"
            "    for (int64_t i = 0; i < v.n; i++) { if (i) fputs(\", \", stdout); " + print_fn(et) + "(v.d[i]); }\n"
            "    putchar(']');\n}");
        out.push_back("static PvStr pv_tostr_" + suffix(vt) + "(" + vtname + " v) {\n"
            "    PvStr r = (PvStr){\"[\", 1};\n"
            "    for (int64_t i = 0; i < v.n; i++) { if (i) r = pv_scat(r, (PvStr){\", \", 2}); r = pv_scat(r, " + tostr_fn(et) + "(v.d[i])); }\n"
            "    return pv_scat(r, (PvStr){\"]\", 1});\n}");
    }
    std::string s;
    for (auto& x : out) { s += x; s += "\n"; }
    return s;
}
