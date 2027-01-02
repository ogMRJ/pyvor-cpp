#pragma once
#include "parser.h"
#include <functional>

struct FuncInfo {
    Node* node = nullptr;
    std::vector<Ty*> param_tys;
    Ty* ret_ty = nullptr;
    std::string prefix;
    std::vector<std::pair<std::string, Ty*>> sig_params; // not used
    std::vector<Ty*> sig_p;
    Ty* sig_r = nullptr;
    std::map<std::string, Ty*> locals_conc;
};
struct ClassInfo {
    Node* node = nullptr;
    std::string prefix;
    std::string base; // qualified base class name, empty if none
    bool fields_ready = false;
    std::vector<std::tuple<std::string, Ty*, Node*>> own_fields;
    std::vector<std::tuple<std::string, Ty*, Node*>> fields; // name, ty, default node or nullptr
    std::map<std::string, FuncInfo*> methods; // name -> info (node in methods)
    // concrete sigs after finalize
    std::vector<std::tuple<std::string, Ty*, Node*>> fields_conc;
};
struct FileInfo {
    std::vector<Node*> stmts;
    std::string prefix;
    std::map<std::string, std::pair<std::string,std::string>> aliases; // alias -> (kind, qual)
    std::string path;
};

struct Checker {
    std::map<std::string, FuncInfo*> funcs;
    std::map<std::string, ClassInfo*> classes;
    std::map<std::string, Node*> class_templates_nodes;
    struct ClassTpl { Node* node; std::string prefix; std::vector<std::string> tparams; std::vector<std::tuple<std::string,Ty*,Node*>> fields; };
    std::map<std::string, ClassTpl> class_templates;
    std::map<std::pair<std::string,std::vector<std::string>>, std::string> class_instantiations;
    struct EnumInfo { Node* node; std::string prefix; std::vector<std::pair<std::string, std::vector<std::pair<std::string,Ty*>>>> variants; };
    std::map<std::string, EnumInfo> enums;
    struct TraitMethodInfo { std::vector<std::string> tparams; std::vector<Ty*> param_tys; Ty* ret_ty = nullptr; };
    struct TraitInfo { Node* node; std::string prefix; std::map<std::string, TraitMethodInfo> methods; };
    std::map<std::string, TraitInfo> traits;
    std::map<std::string, std::vector<std::string>> trait_impls;
    struct FuncTpl { Node* node; std::string prefix; std::vector<std::string> tparams; std::vector<Ty*> param_tys; Ty* ret_ty; };
    std::map<std::string, FuncTpl> templates;
    std::map<std::pair<std::string,std::vector<std::string>>, std::string> instantiations;
    std::vector<std::string> instantiated_quals;

    std::map<std::string, Ty*> env;
    std::map<std::string, Ty*> global_env;
    std::map<std::string, Ty*> global_conc;
    std::string cur_func;
    Node* cur_node = nullptr;
    Ty* cur_ret_ty = nullptr;
    std::set<std::string> cur_needs;
    bool has_needs = false;
    std::set<std::string> definite;
    std::vector<std::pair<int,std::string>> errors;
    std::set<std::string> modules;
    std::vector<FileInfo*> files;
    std::string cur_prefix;
    std::map<std::string, std::pair<std::string,std::string>> cur_aliases;
    std::map<std::string, Ty*> cur_subst;
    std::set<std::string> cur_tparams;

    // ---------- unify ----------
    Ty* unify(Ty* a, Ty* b, int line, const std::string& ctx = "type mismatch") {
        a = deref(a); b = deref(b);
        if (a == b) return a;
        if (a->kind == "var") { a->link = b; return b; }
        if (b->kind == "var") { b->link = a; return a; }
        if (a->kind == "trait" || b->kind == "trait") {
            Ty* tq = a->kind == "trait" ? a : b;
            Ty* other = a->kind == "trait" ? b : a;
            if (other->kind == "trait") {
                if (a->cls != b->cls) throw PvError(ctx + ": expected " + show_ty(a) + ", got " + show_ty(b), line);
            } else if (other->kind == "class") {
                auto it = trait_impls.find(tq->cls);
                bool ok = false;
                if (it != trait_impls.end()) {
                    std::string q = other->cls;
                    std::set<std::string> seen_t;
                    while (!q.empty() && !seen_t.count(q)) {
                        seen_t.insert(q);
                        if (std::find(it->second.begin(), it->second.end(), q) != it->second.end()) { ok = true; break; }
                        auto cit = classes.find(q);
                        q = cit == classes.end() ? "" : cit->second->base;
                    }
                }
                if (!ok) throw PvError(ctx + ": class '" + show_ty(other) + "' does not implement trait '" + show_ty(tq) + "'", line);
            } else {
                throw PvError(ctx + ": expected " + show_ty(a) + ", got " + show_ty(b), line);
            }
            return a;
        }
        if (a->kind == "class" && b->kind == "class" && a->cls != b->cls) {
            std::string q = b->cls;
            std::set<std::string> seen;
            while (!q.empty() && !seen.count(q)) {
                seen.insert(q);
                if (q == a->cls) return a;
                auto cit = classes.find(q);
                q = cit == classes.end() ? "" : cit->second->base;
            }
            throw PvError(ctx + ": expected " + show_ty(a) + ", got " + show_ty(b), line);
        }
        if (a->kind != b->kind)
            throw PvError(ctx + ": expected " + show_ty(a) + ", got " + show_ty(b), line);
        if (a->kind == "list") unify(a->elem, b->elem, line, ctx);
        else if (a->kind == "dict") { unify(a->elem, b->elem, line, ctx); unify(a->val, b->val, line, ctx); }
        else if (a->kind == "result") { unify(a->elem, b->elem, line, ctx); unify(a->val, b->val, line, ctx); }
        else if (a->kind == "task") {
            unify(a->elem, b->elem, line, ctx);
            if (a->cls.empty()) a->cls = b->cls;
            else if (b->cls.empty()) b->cls = a->cls;
            else if (a->cls != b->cls) throw PvError(ctx + ": expected " + show_ty(a) + ", got " + show_ty(b), line);
        }
        else if ((a->kind == "class" || a->kind == "enum") && a->cls != b->cls)
            throw PvError(ctx + ": expected " + show_ty(a) + ", got " + show_ty(b), line);
        return a;
    }
    void unify_numeric(Ty* a, Ty* b, int line) {
        Ty *da = deref(a), *db = deref(b);
        if (da->kind == "var" && db->kind != "var") { da->link = db; return; }
        if (db->kind == "var" && da->kind != "var") { db->link = da; return; }
        if (da->kind == "var" && db->kind == "var") { da->link = db; return; }
        if (da->kind == "bool" || db->kind == "bool") {
            if (da->kind == "bool" && db->kind == "bool") return;
            throw PvError("bool values cannot be used as numbers in Pyvor", line);
        }
        if ((da->kind=="int"||da->kind=="float") && (db->kind=="int"||db->kind=="float")) return;
        if (da->kind == "list" && db->kind == "list") { unify(da->elem, db->elem, line); return; }
        if (da->kind == db->kind) return;
        throw PvError("incompatible operand types " + show_ty(a) + " and " + show_ty(b), line);
    }
    Ty* numeric_result(Ty* a, Ty* b) {
        std::string ka = deref(a)->kind, kb = deref(b)->kind;
        if (ka == "float" || kb == "float") return Tnew("float");
        if (ka == "int" || kb == "int") return Tnew("int");
        return Tnew("var");
    }
    void define(const std::string& name, Ty* ty, int line, bool definite_flag = true) {
        auto it = env.find(name);
        if (it != env.end()) unify(it->second, ty, line, "type mismatch for '" + name + "'");
        else env[name] = ty;
        if (definite_flag) definite.insert(name);
    }
    Ty* lookup(const std::string& name, int line) {
        auto it = env.find(name);
        if (it != env.end()) {
            if (!definite.count(name))
                throw PvError("variable '" + name + "' may be used before assignment (not assigned on every path)", line);
            return it->second;
        }
        throw PvError("undefined name '" + name + "'", line);
    }
    std::string _qual(const std::string& prefix, const std::string& name) {
        return prefix.empty() ? name : prefix + "." + name;
    }
    Ty* _ann_ty(Ann* ann, int line) {
        if (!ann) return Tnew("var");
        if (ann->kind == "list") return Tnew("list", _ann_ty(ann->a, line));
        if (ann->kind == "dict") return Tnew("dict", _ann_ty(ann->a, line), _ann_ty(ann->b, line));
        if (ann->kind == "result") return Tnew("result", _ann_ty(ann->a, line), _ann_ty(ann->b, line));
        if (ann->kind == "task") return Tnew("task", _ann_ty(ann->a, line), nullptr, "");
        if (ann->kind == "class") {
            std::string name = ann->parts.empty() ? "" : ann->parts[0];
            auto sit = cur_subst.find(name);
            if (sit != cur_subst.end()) return copy_ty(sit->second);
            if (cur_tparams.count(name)) return Tnew("tparam", nullptr, nullptr, name);
            for (auto cand : { _qual(cur_prefix, name), name }) {
                if (classes.count(cand)) return Tnew("class", nullptr, nullptr, cand);
                if (enums.count(cand)) return Tnew("enum", nullptr, nullptr, cand);
                if (traits.count(cand)) return Tnew("trait", nullptr, nullptr, cand);
            }
            throw PvError("unknown type '" + name + "'", line);
        }
        if (ann->kind == "generic") {
            std::string tq;
            auto& parts = ann->parts;
            if (parts.size() == 1) {
                for (auto cand : { _qual(cur_prefix, parts[0]), parts[0] })
                    if (class_templates.count(cand)) { tq = cand; break; }
            } else {
                auto it = cur_aliases.find(parts[0]);
                if (it != cur_aliases.end() && it->second.first == "user") {
                    std::string cand = it->second.second;
                    for (size_t i = 1; i < parts.size(); i++) cand += "." + parts[i];
                    if (class_templates.count(cand)) tq = cand;
                }
                std::string joined = join_strs(parts, ".");
                if (tq.empty() && class_templates.count(joined)) tq = joined;
            }
            if (tq.empty()) {
                std::string disp = join_strs(parts, ".");
                throw PvError("unknown generic type '" + disp + "'", line);
            }
            auto& tpl = class_templates[tq];
            if (ann->args.size() != tpl.tparams.size())
                throw PvError("generic type '" + parts.back() + "' takes " + std::to_string(tpl.tparams.size()) + " type argument(s), got " + std::to_string(ann->args.size()), line);
            std::vector<Ty*> arg_tys;
            for (auto* a : ann->args) arg_tys.push_back(_ann_ty(a, line));
            std::string conc = _instantiate_class(tq, arg_tys, line);
            return Tnew("class", nullptr, nullptr, conc);
        }
        if (ann->kind == "qclass") {
            auto it = cur_aliases.find(ann->parts[0]);
            if (it != cur_aliases.end() && it->second.first == "user") {
                std::string qual = it->second.second;
                for (size_t i = 1; i < ann->parts.size(); i++) qual += "." + ann->parts[i];
                if (classes.count(qual)) return Tnew("class", nullptr, nullptr, qual);
                if (enums.count(qual)) return Tnew("enum", nullptr, nullptr, qual);
                if (traits.count(qual)) return Tnew("trait", nullptr, nullptr, qual);
            }
            throw PvError("unknown type '" + join_strs(ann->parts, ".") + "'", line);
        }
        return Tnew(ann->kind);
    }
    void _validate_needs(Node* node) {
        static const std::set<std::string> OK = {"io","fs","os","random","time"};
        for (auto& c : node->needs)
            if (!OK.count(c)) throw PvError("unknown capability '" + c + "' in needs (allowed: io, fs, os, random, time)", node->line);
        node->aux = (node->aux & 2) | (node->needs.empty() ? 0 : 1);
    }
    std::map<Node*, std::map<std::string,Ty*>> node_envs;
    std::map<std::string,Ty*>* env_of(Node* n) {
        auto it = node_envs.find(n);
        return it == node_envs.end() ? nullptr : &it->second;
    }
    bool _needs_set(Node* n) { return n && n->aux != 0; }
    void _require_cap(const std::string& cap, int line, const std::string& what) {
        if (has_needs && !cur_needs.count(cap)) {
            std::string allowed;
            for (auto& c : cur_needs) { if (!allowed.empty()) allowed += ", "; allowed += c; }
            if (allowed.empty()) allowed = "nothing";
            throw PvError("function '" + cur_func + "' uses " + what + " but does not declare capability '" + cap + "' in needs { " + allowed + " }", line);
        }
    }

    // ---------- enum/class instantiation forward ----------
    std::string _instantiate_class(const std::string& tq, std::vector<Ty*> arg_tys, int line);
    void _solve_tparam(Ty* ann, Ty* actual, std::map<std::string,Ty*>& subst, int line) {
        if (ann->kind == "tparam") {
            auto it = subst.find(ann->cls);
            if (it != subst.end()) unify(it->second, actual, line, "generic argument type mismatch");
            else subst[ann->cls] = actual;
            return;
        }
        if (ann->kind == "list") {
            Ty* act = deref(actual);
            if (act->kind == "list") { _solve_tparam(ann->elem, act->elem, subst, line); return; }
            unify(ann, actual, line, "generic argument type mismatch"); return;
        }
        if (ann->kind == "dict") {
            Ty* act = deref(actual);
            if (act->kind == "dict") {
                _solve_tparam(ann->elem, act->elem, subst, line);
                _solve_tparam(ann->val, act->val, subst, line);
                return;
            }
            unify(ann, actual, line, "generic argument type mismatch"); return;
        }
        if (ann->kind == "result") {
            Ty* act = deref(actual);
            if (act->kind == "result") {
                _solve_tparam(ann->elem, act->elem, subst, line);
                _solve_tparam(ann->val, act->val, subst, line);
                return;
            }
            unify(ann, actual, line, "generic argument type mismatch"); return;
        }
        if (ann->kind == "task") {
            Ty* act = deref(actual);
            if (act->kind == "task") {
                _solve_tparam(ann->elem, act->elem, subst, line);
                return;
            }
            unify(ann, actual, line, "generic argument type mismatch"); return;
        }
        unify(ann, actual, line, "generic argument type mismatch");
    }
    Ty* _subst_ty(Ty* ty, std::map<std::string,Ty*>& subst) {
        if (ty->kind == "tparam") return copy_ty(subst[ty->cls]);
        if (ty->kind == "list") return Tnew("list", _subst_ty(ty->elem, subst));
        if (ty->kind == "dict") return Tnew("dict", _subst_ty(ty->elem, subst), _subst_ty(ty->val, subst));
        if (ty->kind == "result") return Tnew("result", _subst_ty(ty->elem, subst), _subst_ty(ty->val, subst));
        if (ty->kind == "task") return Tnew("task", _subst_ty(ty->elem, subst), nullptr, ty->cls);
        return copy_ty(ty);
    }
    Ty* _call_generic(const std::string& qual, std::vector<Node*>& args, int line, Node* call_node = nullptr);
    std::string _instantiate_trait_method(const std::string& cq, const std::string& mname, const std::vector<std::string>& tps, std::map<std::string,Ty*>& subst, int line);
    std::vector<std::tuple<std::string, Ty*, Node*>> _template_fields(const std::string& qual, std::set<std::string> seen);
    std::string _resolve_enum_name(const std::string& name) {
        for (auto cand : { _qual(cur_prefix, name), name })
            if (enums.count(cand)) return cand;
        auto it = cur_aliases.find(name);
        if (it != cur_aliases.end() && it->second.first == "user" && enums.count(it->second.second)) return it->second.second;
        return "";
    }
    std::pair<std::string,std::string> _resolve_enum_parts(const std::vector<std::string>& parts) {
        if (parts.size() == 1) return {"", parts[0]};
        if (parts.size() == 2) return {_resolve_enum_name(parts[0]), parts[1]};
        if (parts.size() == 3) {
            auto it = cur_aliases.find(parts[0]);
            if (it != cur_aliases.end() && it->second.first == "user") {
                std::string cand = it->second.second + "." + parts[1];
                if (enums.count(cand)) return {cand, parts[2]};
            }
            return {"", parts[2]};
        }
        return {"", parts.back()};
    }
    std::string _resolve_named(const std::string& dotted, const std::set<std::string>& registry) {
        std::vector<std::string> parts;
        size_t start = 0;
        while (true) { auto p = dotted.find('.', start); parts.push_back(dotted.substr(start, p == std::string::npos ? p : p - start)); if (p == std::string::npos) break; start = p + 1; }
        if (parts.size() == 1) {
            for (auto cand : { _qual(cur_prefix, dotted), dotted }) if (registry.count(cand)) return cand;
            return "";
        }
        auto it = cur_aliases.find(parts[0]);
        if (it != cur_aliases.end() && it->second.first == "user") {
            std::string cand = it->second.second;
            for (size_t i = 1; i < parts.size(); i++) cand += "." + parts[i];
            if (registry.count(cand)) return cand;
        }
        if (registry.count(dotted)) return dotted;
        return "";
    }

    // ---------- program ----------
    void check_program(std::vector<Node*> entry_stmts, std::vector<FileInfo*> in_files);
    void _register_class_fields(Node* node);
    std::vector<std::tuple<std::string, Ty*, Node*>> _effective_fields(const std::string& qual, std::set<std::string> seen);
    std::pair<std::string, FuncInfo*> _lookup_method(const std::string& qual, const std::string& name);
    void _check_function(Node* node);
    void _check_class_body(Node* node);
    Ty* _check_construct(const std::string& qual, std::vector<Node*>& args, int line, Node* call_node = nullptr);
    Ty* _check_user_member(const std::string& modqual, const std::string& member, std::vector<Node*>& args, int line, Node* call_node = nullptr);
    void check_block(const std::vector<Node*>& body);
    void check_stmt(Node* s);
    Ty* check_expr(Node* e);
    Ty* _check_method(Node* e);
    Ty* _check_call(Node* e);
    Ty* _check_module_method(const std::string& mod, const std::string& name, std::vector<Node*>& args, int line, Node* call_node);
    Ty* _binop_type(const std::string& op, Ty* lt, Ty* rt, int line);
    Ty* _iter_elem(Node* it, int line);
};
