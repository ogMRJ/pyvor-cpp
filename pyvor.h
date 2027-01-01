#pragma once
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

static const char* VERSION_STR = "0.1.0";

struct PvError {
    std::string msg;
    int line = 0;
    PvError(std::string m, int l = 0) : msg(std::move(m)), line(l) {}
};

// ---------------- Types ----------------
struct Ty {
    std::string kind; // int|float|bool|str|list|dict|class|enum|trait|builder|thread|void|var|range|tparam
    Ty* elem = nullptr;
    Ty* val = nullptr;
    std::string cls;
    Ty* link = nullptr;
};
static std::vector<std::unique_ptr<Ty>> g_ty_arena;
static Ty* Tnew(const std::string& kind, Ty* elem = nullptr, Ty* val = nullptr, const std::string& cls = "") {
    g_ty_arena.push_back(std::make_unique<Ty>());
    Ty* t = g_ty_arena.back().get();
    t->kind = kind; t->elem = elem; t->val = val; t->cls = cls;
    return t;
}
static Ty* deref(Ty* t) {
    while (t && t->kind == "var" && t->link) t = t->link;
    return t;
}
static std::string show_ty(Ty* t);
static std::string show_ty(Ty* t) {
    Ty* d = deref(t);
    if (!d || d->kind == "var") return "unknown";
    if (d->kind == "list") return "list[" + show_ty(d->elem) + "]";
    if (d->kind == "dict") return "dict[" + show_ty(d->elem) + ", " + show_ty(d->val) + "]";
    if (d->kind == "result") return "Result[" + show_ty(d->elem) + ", " + show_ty(d->val) + "]";
    if (d->kind == "task") return "Task[" + show_ty(d->elem) + "]";
    if (d->kind == "class" || d->kind == "enum" || d->kind == "trait") {
        std::string c = d->cls;
        auto pos = c.rfind('.');
        std::string s = pos == std::string::npos ? c : c.substr(pos + 1);
        auto dl = s.find('$');
        if (dl != std::string::npos) s = s.substr(0, dl);
        return s.empty() ? d->kind : s;
    }
    if (d->kind == "tparam") return d->cls;
    return d->kind;
}
static Ty* resolve_ty(Ty* t, const std::string& fallback = "int") {
    Ty* d = deref(t);
    if (!d || d->kind == "var") return Tnew(fallback);
    if (d->kind == "list") return Tnew("list", resolve_ty(d->elem, fallback));
    if (d->kind == "dict") return Tnew("dict", resolve_ty(d->elem, fallback), resolve_ty(d->val, fallback));
    if (d->kind == "result") return Tnew("result", resolve_ty(d->elem, fallback), resolve_ty(d->val, fallback));
    if (d->kind == "task") return Tnew("task", resolve_ty(d->elem, fallback), nullptr, d->cls);
    if (d->kind == "class") return Tnew("class", nullptr, nullptr, d->cls);
    if (d->kind == "enum") return Tnew("enum", nullptr, nullptr, d->cls);
    if (d->kind == "trait") return Tnew("trait", nullptr, nullptr, d->cls);
    if (d->kind == "tparam") return Tnew("tparam", nullptr, nullptr, d->cls);
    return Tnew(d->kind);
}
static Ty* copy_ty(Ty* t) {
    Ty* d = deref(t);
    if (!d || d->kind == "var") return Tnew("var");
    if (d->kind == "list") return Tnew("list", copy_ty(d->elem));
    if (d->kind == "dict") return Tnew("dict", copy_ty(d->elem), copy_ty(d->val));
    if (d->kind == "result") return Tnew("result", copy_ty(d->elem), copy_ty(d->val));
    if (d->kind == "task") return Tnew("task", copy_ty(d->elem), nullptr, d->cls);
    if (d->kind == "class" || d->kind == "enum" || d->kind == "trait" || d->kind == "tparam")
        return Tnew(d->kind, nullptr, nullptr, d->cls);
    return Tnew(d->kind);
}
static std::string san_name(const std::string& s) {
    std::string out;
    for (char c : s) out += (std::isalnum((unsigned char)c) || c == '_') ? c : '_';
    return out;
}
static std::string suffix(Ty* t) {
    Ty* d = deref(t);
    if (!d) return "void";
    if (d->kind == "int") return "i64";
    if (d->kind == "float") return "f64";
    if (d->kind == "bool") return "bool";
    if (d->kind == "str") return "str";
    if (d->kind == "list") return "vec_" + suffix(d->elem);
    if (d->kind == "dict") return "map_" + suffix(d->elem) + "_" + suffix(d->val);
    if (d->kind == "result") return "result_" + suffix(d->elem) + "_" + suffix(d->val);
    if (d->kind == "task") return "task_" + san_name(d->cls.empty() ? "anon" : d->cls);
    if (d->kind == "class") return "cls_" + san_name(d->cls.empty() ? "anon" : d->cls);
    if (d->kind == "enum") return "enum_" + san_name(d->cls.empty() ? "anon" : d->cls);
    if (d->kind == "trait") return "trait_" + san_name(d->cls.empty() ? "anon" : d->cls);
    if (d->kind == "builder") return "builder";
    if (d->kind == "thread") return "thread";
    return "void";
}
static std::string cls_struct(const std::string& qual) { return "PvCls_" + san_name(qual); }
static std::string map_type_name(Ty* t) { return "PvMap_" + suffix(t->elem) + "_" + suffix(t->val); }
static std::string map_prefix(Ty* t) { return "pv_map_" + suffix(t->elem) + "_" + suffix(t->val) + "_"; }
static std::string result_type_name(Ty* t) { return "PvResult_" + suffix(t->elem) + "_" + suffix(t->val); }
static std::string result_prefix(Ty* t) { return "pv_result_" + suffix(t->elem) + "_" + suffix(t->val) + "_"; }
static std::string vec_prefix(Ty* elem) { return "pv_vec_" + suffix(elem) + "_"; }
static std::string c_type(Ty* t) {
    Ty* d = deref(t);
    if (!d) return "void";
    if (d->kind == "int") return "int64_t";
    if (d->kind == "float") return "double";
    if (d->kind == "bool") return "bool";
    if (d->kind == "str") return "PvStr";
    if (d->kind == "list") return "PvVec_" + suffix(d->elem);
    if (d->kind == "dict") return map_type_name(d);
    if (d->kind == "result") return result_type_name(d);
    if (d->kind == "task") return "PvTask_" + san_name(d->cls.empty() ? "anon" : d->cls);
    if (d->kind == "class") return cls_struct(d->cls.empty() ? "anon" : d->cls) + "*";
    if (d->kind == "enum") return "PvEnum_" + san_name(d->cls.empty() ? "anon" : d->cls);
    if (d->kind == "trait") return "PvTrait_" + san_name(d->cls.empty() ? "anon" : d->cls);
    if (d->kind == "builder") return "PvBuilder";
    if (d->kind == "thread") return "int64_t";
    return "void";
}
static std::string print_fn(Ty* t) { return "pv_print_" + suffix(t); }
static std::string tostr_fn(Ty* t) { return "pv_tostr_" + suffix(t); }
static std::string c_escape(const std::string& s) {
    std::string out;
    char buf[8];
    for (unsigned char b : s) {
        if (b == '"') out += "\\\"";
        else if (b == '\\') out += "\\\\";
        else if (b == '\n') out += "\\n";
        else if (b == '\t') out += "\\t";
        else if (b == '\r') out += "\\r";
        else if (b >= 32 && b < 127) out += (char)b;
        else { std::snprintf(buf, sizeof buf, "\\x%02x", b); out += buf; }
    }
    return out;
}
static std::string zero_expr(Ty* t) {
    Ty* d = deref(t);
    if (!d) return "0";
    if (d->kind == "int") return "0";
    if (d->kind == "float") return "0.0";
    if (d->kind == "bool") return "0";
    if (d->kind == "str") return "((PvStr){0,0})";
    if (d->kind == "list") return "((" + c_type(d) + "){0,0,0})";
    if (d->kind == "dict") return "((" + c_type(d) + "){0,0,0,0,0})";
    if (d->kind == "result") return "((" + c_type(d) + "){0})";
    if (d->kind == "task") return "((" + c_type(d) + "){0,0})";
    if (d->kind == "builder") return "((PvBuilder){0,0,0})";
    if (d->kind == "enum") return "((" + c_type(d) + "){0})";
    if (d->kind == "trait") return "((" + c_type(d) + "){0,0})";
    if (d->kind == "class") return "NULL";
    return "0";
}
static std::string type_key(Ty* t) {
    Ty* d = deref(t);
    if (!d) return "void";
    if (d->kind == "list") return "list[" + type_key(d->elem) + "]";
    if (d->kind == "dict") return "dict[" + type_key(d->elem) + "," + type_key(d->val) + "]";
    if (d->kind == "result") return "result[" + type_key(d->elem) + "," + type_key(d->val) + "]";
    if (d->kind == "task") return "task:" + d->cls + "[" + type_key(d->elem) + "]";
    if (d->kind == "class" || d->kind == "enum" || d->kind == "trait") return d->kind + ":" + d->cls;
    return d->kind;
}
static int type_depth(Ty* t) {
    Ty* d = deref(t);
    if (!d) return 0;
    if (d->kind == "list") return 1 + type_depth(d->elem);
    if (d->kind == "dict") return 1 + std::max(type_depth(d->elem), type_depth(d->val));
    if (d->kind == "result") return 1 + std::max(type_depth(d->elem), type_depth(d->val));
    if (d->kind == "task") return 1 + type_depth(d->elem);
    return 0;
}
static const std::vector<std::string> MODULES = {
    "math","random","time","os","fs","json","base64","text","sort","search","bits","hash","log","http","net","thread","simd"};
static const std::map<std::string, std::map<std::string,std::string>> MODULE_CONSTANTS = {
    {"math", {{"pi","3.14159265358979323846"},{"e","2.71828182845904523536"},{"tau","6.28318530717958647693"}}}
};
static bool is_module(const std::string& n) {
    return std::find(MODULES.begin(), MODULES.end(), n) != MODULES.end();
}
static std::string join_strs(const std::vector<std::string>& v, const std::string& sep) {
    std::string out;
    for (size_t i = 0; i < v.size(); i++) { if (i) out += sep; out += v[i]; }
    return out;
}
static std::vector<std::string> split_lines(const std::string& s) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : s) {
        if (c == '\n') { out.push_back(cur); cur.clear(); }
        else if (c != '\r') cur += c;
    }
    if (!cur.empty() || (!s.empty() && s.back() != '\n')) out.push_back(cur);
    return out;
}
static std::string trim_str(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace((unsigned char)s[a])) a++;
    while (b > a && std::isspace((unsigned char)s[b-1])) b--;
    return s.substr(a, b - a);
}
