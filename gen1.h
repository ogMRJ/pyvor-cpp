#pragma once
#include "checker_methods.h"
#include "helpers.h"

struct Gen {
    std::vector<Node*> stmts;
    Checker* checker = nullptr;
    std::vector<FileInfo*> files;
    bool test_mode = false;
    bool overflow_check = true;
    bool debug_mode = false;
    std::set<std::string> cur_ptr_params;
    std::set<std::string> thread_wrappers;
    std::map<std::string, Ty*> vec_types;
    std::map<std::string, Ty*> map_types;
    std::map<std::string, Ty*> result_types;
    std::map<std::string, Ty*> task_types;
    int counter = 0;
    std::string cur_prefix;
    std::map<std::string, std::pair<std::string,std::string>> cur_aliases;

    Gen(std::vector<Node*> s, Checker* c, std::vector<FileInfo*> f = {}, bool tm = false, bool oc = true, bool dbg = false)
        : stmts(std::move(s)), checker(c), files(std::move(f)), test_mode(tm), overflow_check(oc), debug_mode(dbg) {
        if (files.empty()) files = c->files;
    }
    std::string fresh(const std::string& prefix) { return "_pv_" + prefix + std::to_string(++counter); }
    Ty* node_ty(Node* node) { return resolve_ty(node->ty ? node->ty : Tnew("int"), "int"); }
    FileInfo* _file_for_prefix(const std::string& prefix) {
        for (auto* f : files) if (f->prefix == prefix) return f;
        return files.empty() ? nullptr : files[0];
    }

    std::string _thr_name(const std::string& qual);
    std::string _param_ctype(Ty* t) {
        Ty* d = deref(t);
        return (d->kind == "list" || d->kind == "dict" || d->kind == "builder") ? c_type(d) + "*" : c_type(d);
    }
    std::string _addr_of(const std::string& name) {
        return cur_ptr_params.count(name) ? "v_" + name : "&v_" + name;
    }
    std::string _deref_name(const std::string& name) {
        return cur_ptr_params.count(name) ? "(*v_" + name + ")" : "v_" + name;
    }

    void _add_type(Ty* t) {
        t = resolve_ty(t, "int");
        if (t->kind == "list") {
            vec_types[type_key(t)] = t;
            _add_type(t->elem);
        } else if (t->kind == "dict") {
            map_types[type_key(t)] = t;
            _add_type(t->elem);
            _add_type(t->val);
            _add_type(Tnew("list", t->elem));
            _add_type(Tnew("list", t->val));
        } else if (t->kind == "result") {
            result_types[type_key(t)] = t;
            _add_type(t->elem);
            _add_type(t->val);
        } else if (t->kind == "task") {
            task_types[type_key(t)] = t;
            _add_type(t->elem);
        }
    }
    // gen4/gen5 out-of-line methods
    std::string _clone_if(const std::string& code, Ty* ty);
    std::string _cast_class(const std::string& code, Ty* from_ty, Ty* to_ty);
    bool _body_may_mutate(std::vector<Node*>& body, const std::string& target);
    bool _is_temp_str(Node* node);
    std::string _retain_if_borrowed_str(const std::string& code, Ty* ty, Node* node);
    bool _is_temp_container(Node* node);
    std::string _copy_for_assign(const std::string& code, Ty* ty, Node* node);
    bool _is_temp_owned(Node* node, Ty* ty);
    std::pair<std::string,Ty*> _wrap_temp_result(std::vector<std::string>& decls, std::vector<std::string>& frees, const std::string& code, Ty* ty);
    std::pair<std::string,Ty*> _gen_binop_with_temps(const std::string& op, Node* lnode, const std::string& lc, Ty* lt, Node* rnode, const std::string& rc, Ty* rt, int line);
    std::string _trait_wrap(const std::string& code, Ty* src_ty, Ty* dst_ty);
    std::string _promote(const std::string& code, Ty* from_ty, Ty* to_ty);
    std::vector<std::string> _free_value_lines(const std::string& ind, const std::string& code, Ty* ty);
    std::string _emit_call(const std::string& callee, std::vector<std::string> prefix_codes, std::vector<Node*>& args, std::vector<Ty*>& param_tys, Ty* ret_ty);
    std::pair<std::string,Ty*> gen_expr(Node* e);
    std::pair<std::string,Ty*> gen_binop(const std::string& op, const std::string& lc, Ty* lt, const std::string& rc, Ty* rt, int line);
    std::pair<std::string,Ty*> gen_binop_expr(Node* e);
    std::pair<std::string,Ty*> gen_construct(const std::string& qual, std::vector<Node*>& args, Node* e);
    std::pair<std::string,Ty*> _gen_enum_construct(Node* e);
    std::pair<std::string,Ty*> gen_user_member_call(Node* e);
    std::pair<std::string,Ty*> gen_call(Node* e);
    std::pair<std::string,Ty*> gen_module_method(const std::string& mod, const std::string& name, std::vector<Node*>& args, Node* e);
    std::pair<std::string,Ty*> _gen_module_method_inner(const std::string& mod, const std::string& name, std::vector<Node*>& args, Node* e, std::map<int,std::string>* overrides = nullptr);
    std::pair<std::string,Ty*> gen_method(Node* e);
    std::pair<std::string,Ty*> _gen_method_inner(Node* e, const std::string& oc_override = "", std::vector<std::string>* arg_overrides = nullptr);
    std::vector<std::string> gen_expr_stmt_lines(Node* e, const std::string& ind);
    std::vector<std::string> gen_stmts(const std::vector<Node*>& stmts, int level, Node* funcdef = nullptr);
    std::vector<std::string> _debug_hook_lines(Node* s, const std::string& ind, Node* funcdef);
    std::vector<std::string> gen_stmt(Node* s, int level, Node* funcdef = nullptr);
    std::vector<std::string> gen_for(Node* s, int level, Node* funcdef);
    std::string gen_function(Node* fd);
    std::string generate();
    std::string _gen_thread_wrapper(const std::string& qual);
    std::vector<std::string> _free_local_lines(const std::string& ind, Node* fd);
    std::vector<std::string> _str_local_names(Node* fd);
    Ty* _var_ty(const std::string& name, Node* funcdef);
    std::vector<Ty*> _sig_params(Node* fd);
    FuncInfo* _func_info(Node* fd);
    std::string vec_helper_defs();
    std::string map_helper_defs();
    std::string result_helper_defs();
    std::string task_helper_defs();
    std::string split_join_defs();
    std::string class_helper_defs();
    std::string enum_helper_defs();
    std::string trait_helper_defs();
    void collect() {
        _add_type(Tnew("list", Tnew("str")));
        std::vector<Node*> nodes;
        for (auto& kv : checker->funcs) nodes.push_back(kv.second->node);
        for (auto& kv : checker->classes) {
            for (auto& fl : kv.second->fields_conc) _add_type(std::get<1>(fl) ? std::get<1>(fl) : Tnew("int"));
            for (auto& mkv : kv.second->methods) nodes.push_back(mkv.second->node);
        }
        for (auto* fd : nodes) {
            auto* fi = funcs_of(fd);
            if (!fi) continue;
            for (auto* p : fi->sig_p) _add_type(p);
            _add_type(fi->sig_r);
            for (auto& lt : fi->locals_conc) _add_type(lt.second);
        }
        for (auto& lt : checker->global_conc) _add_type(lt.second);
        // Walk all statements/expressions to collect node types (checker stored tys).
        std::function<void(Node*)> walk = [&](Node* n) {
            if (!n) return;
            if (n->ty) _add_type(n->ty);
            for (auto& kv : n->f) walk(kv.second);
            for (auto* c : n->child) walk(c);
            for (auto* c : n->child2) walk(c);
            for (auto& pr : n->pairs) { walk(pr.first); walk(pr.second); }
        };
        for (auto* f : files) for (auto* s : f->stmts) walk(s);
        for (auto& kv : checker->funcs) walk(kv.second->node);
    }
    FuncInfo* funcs_of(Node* node) {
        for (auto& kv : checker->funcs) if (kv.second->node == node) return kv.second;
        for (auto& kv : checker->classes)
            for (auto& mkv : kv.second->methods) if (mkv.second->node == node) return mkv.second;
        return nullptr;
    }

    std::string _elem_eq(const std::string& a, const std::string& b, Ty* et) {
        Ty* d = deref(et);
        if (d->kind == "str") return "pv_scmp(" + a + ", " + b + ") == 0";
        if (d->kind == "list") return vec_prefix(d->elem) + "eq(" + a + ", " + b + ")";
        if (d->kind == "dict") return map_prefix(d) + "eq(" + a + ", " + b + ")";
        return "(" + a + " == " + b + ")";
    }
    std::string _clone_elem_expr(const std::string& code, Ty* ty) {
        Ty* d = deref(ty);
        if (d->kind == "str") return "pv_str_retain(" + code + ")";
        if (d->kind == "list") return vec_prefix(d->elem) + "clone(" + code + ")";
        if (d->kind == "dict") return map_prefix(d) + "clone(" + code + ")";
        if (d->kind == "builder") return "pv_sb_clone(" + code + ")";
        return code;
    }
    std::string _elem_free_stmt(const std::string& code, Ty* ty) {
        Ty* d = deref(ty);
        if (d->kind == "str") return "pv_str_decref(" + code + ");";
        if (d->kind == "list") return vec_prefix(d->elem) + "free(" + code + ");";
        if (d->kind == "dict") return map_prefix(d) + "free(" + code + ");";
        if (d->kind == "builder") return "free((" + code + ").p);";
        return "";
    }
    std::string _map_hash_expr(Ty* kt, const std::string& keyexpr) {
        Ty* d = deref(kt);
        if (d->kind == "str") return "pv_fnv1a(" + keyexpr + ")";
        if (d->kind == "int") return "pv_hash_i64(" + keyexpr + ")";
        if (d->kind == "float") return "pv_hash_f64(" + keyexpr + ")";
        if (d->kind == "bool") return "((uint64_t)(" + keyexpr + ") + 0x9e3779b97f4a7c15ULL)";
        if (d->kind == "class") return "((uint64_t)(uintptr_t)(" + keyexpr + "))";
        return "pv_hash_i64((int64_t)(" + keyexpr + "))";
    }

    std::string header() {
        std::vector<std::string> lines;
        lines.push_back("#define _POSIX_C_SOURCE 200809L");
        lines.push_back("#include <ctype.h>");
        lines.push_back("#include <math.h>");
        lines.push_back("#include <stdbool.h>");
        lines.push_back("#include <stdint.h>");
        lines.push_back("#include <stdio.h>");
        lines.push_back("#include <stdlib.h>");
        lines.push_back("#include <string.h>");
        lines.push_back("#if !defined(__wasi__) && !defined(_WIN32)");
        lines.push_back("#include <sys/wait.h>");
        lines.push_back("#endif");
        lines.push_back("#include <time.h>");
        lines.push_back("#include <unistd.h>");
        lines.push_back("#include <sched.h>");
        lines.push_back("#ifndef __wasi__");
        lines.push_back("#ifdef _WIN32");
        lines.push_back("#include <winsock2.h>");
        lines.push_back("#include <ws2tcpip.h>");
        lines.push_back("#include <windows.h>");
        lines.push_back("#else");
        lines.push_back("#include <sys/socket.h>");
        lines.push_back("#include <netinet/in.h>");
        lines.push_back("#include <arpa/inet.h>");
        lines.push_back("#endif");
        lines.push_back("#include <pthread.h>");
        lines.push_back("#endif");
        lines.push_back("#ifndef __wasi__");
        lines.push_back("#include <setjmp.h>");
        lines.push_back("#endif");
        lines.push_back("typedef struct { char* p; int64_t n; int64_t owned; } PvStr;");
        lines.push_back("typedef struct { char* p; int64_t n; int64_t cap; } PvBuilder;");
        lines.push_back("static int pv_argc = 0;");
        lines.push_back("static char** pv_argv = NULL;");
        lines.push_back("#ifndef __wasi__");
        lines.push_back("static jmp_buf pv_jmp_stack[64];");
        lines.push_back("static int pv_jmp_depth = 0;");
        lines.push_back("static const char* pv_error_msg = \"\";");
        lines.push_back("#endif");
        std::string bounds_body = "{\n#ifndef __wasi__\n    pv_error_msg = what;\n    if (pv_jmp_depth > 0) longjmp(pv_jmp_stack[pv_jmp_depth - 1], 1);\n#endif\n    fprintf(stderr, \"Pyvor runtime error: %s\\n\", what); abort(); }";
        lines.push_back("#if defined(__GNUC__) || defined(__clang__)");
        lines.push_back("__attribute__((noreturn, cold)) static void pv_bounds_fail(const char* what) " + bounds_body);
        lines.push_back("#else");
        lines.push_back("static void pv_bounds_fail(const char* what) " + bounds_body);
        lines.push_back("#endif");
        auto vecs_sorted = [&]() {
            std::vector<Ty*> v;
            for (auto& kv : vec_types) v.push_back(kv.second);
            std::sort(v.begin(), v.end(), [](Ty* a, Ty* b){ return type_depth(a) < type_depth(b); });
            return v;
        };
        auto vecs = vecs_sorted();
        for (auto* vt : vecs)
            lines.push_back("typedef struct { " + c_type(vt->elem) + "* d; int64_t n; int64_t cap; } " + c_type(vt) + ";");
        std::vector<Ty*> maps;
        for (auto& kv : map_types) maps.push_back(kv.second);
        std::sort(maps.begin(), maps.end(), [](Ty* a, Ty* b){ return type_depth(a) < type_depth(b); });
        for (auto* mt : maps)
            lines.push_back("typedef struct { " + c_type(mt->elem) + "* keys; " + c_type(mt->val) + "* vals; unsigned char* used; int64_t cap; int64_t n; } " + map_type_name(mt) + ";");
        std::vector<Ty*> results;
        for (auto& kv : result_types) results.push_back(kv.second);
        std::sort(results.begin(), results.end(), [](Ty* a, Ty* b){ return type_depth(a) < type_depth(b); });
        for (auto* rt : results)
            lines.push_back("typedef struct { int64_t tag; union { " + c_type(rt->elem) + " ok; " + c_type(rt->val) + " err; } u; } " + result_type_name(rt) + ";");
        for (auto& kv : checker->funcs) {
            auto* fd = kv.second->node;
            if (!fd->is_async) continue;
            std::string san = san_name(kv.first);
            std::string fields = "volatile int done; int refs; int scoped; ";
            for (size_t i = 0; i < kv.second->sig_p.size(); i++) fields += c_type(kv.second->sig_p[i]) + " p" + std::to_string(i) + ";";
            fields += deref(kv.second->sig_r)->kind == "void" ? " int _pv_unused;" : " " + c_type(kv.second->sig_r) + " result;";
            lines.push_back("typedef struct { " + fields + " } PvTaskBox_" + san + ";");
            lines.push_back("typedef struct { PvTaskBox_" + san + "* box; int64_t tid; } PvTask_" + san + ";");
        }
        std::vector<std::string> class_quals;
        for (auto& kv : checker->classes) class_quals.push_back(kv.first);
        std::sort(class_quals.begin(), class_quals.end());
        for (auto& qual : class_quals)
            lines.push_back("typedef struct " + cls_struct(qual) + " " + cls_struct(qual) + ";");
        for (auto& qual : class_quals) {
            auto* ci = checker->classes[qual];
            std::string fl;
            if (ci->fields_conc.empty()) fl = "int _pv_empty;";
            for (auto& f : ci->fields_conc) fl += c_type(std::get<1>(f)) + " " + std::get<0>(f) + ";";
            lines.push_back("struct " + cls_struct(qual) + " { " + fl + " };");
        }
        std::vector<std::string> enum_quals;
        for (auto& kv : checker->enums) enum_quals.push_back(kv.first);
        std::sort(enum_quals.begin(), enum_quals.end());
        for (auto& qual : enum_quals) {
            auto& einfo = checker->enums[qual];
            std::vector<std::string> vparts;
            for (size_t idx = 0; idx < einfo.variants.size(); idx++) {
                std::string fdecl;
                for (auto& fld : einfo.variants[idx].second) {
                    if (!fdecl.empty()) fdecl += "; ";
                    fdecl += c_type(fld.second) + " " + fld.first;
                }
                if (fdecl.empty()) fdecl = "int _pv_unused";
                vparts.push_back("struct { " + fdecl + " } v" + std::to_string(idx));
            }
            std::string uni = vparts.empty() ? "union { int _pv_unused; }" : "union { " + join_strs(vparts, "; ") + "; }";
            lines.push_back("typedef struct { int64_t tag; " + uni + " u; } PvEnum_" + san_name(qual) + ";");
            lines.push_back("static void pv_print_enum_" + san_name(qual) + "(PvEnum_" + san_name(qual) + ");");
            lines.push_back("static PvStr pv_tostr_enum_" + san_name(qual) + "(PvEnum_" + san_name(qual) + ");");
            lines.push_back("static int pv_enum_" + san_name(qual) + "_eq(PvEnum_" + san_name(qual) + ", PvEnum_" + san_name(qual) + ");");
        }
        std::vector<std::string> trait_quals;
        for (auto& kv : checker->traits) trait_quals.push_back(kv.first);
        std::sort(trait_quals.begin(), trait_quals.end());
        for (auto& qual : trait_quals) {
            lines.push_back("typedef struct { int64_t tag; void* obj; } PvTrait_" + san_name(qual) + ";");
            lines.push_back("static void pv_print_trait_" + san_name(qual) + "(PvTrait_" + san_name(qual) + ");");
            lines.push_back("static PvStr pv_tostr_trait_" + san_name(qual) + "(PvTrait_" + san_name(qual) + ");");
        }
        lines.push_back("static PvStr pv_scat(PvStr,PvStr);");
        lines.push_back("static int pv_scmp(PvStr,PvStr);");
        lines.push_back("static PvStr pv_supper(PvStr);");
        lines.push_back("static PvStr pv_slower(PvStr);");
        lines.push_back("static PvStr pv_sstrip(PvStr);");
        lines.push_back("static PvStr pv_sreplace(PvStr,PvStr,PvStr);");
        for (auto* vt : vecs) {
            Ty* et = vt->elem;
            std::string vtname = c_type(vt), etname = c_type(et), pre = vec_prefix(et);
            lines.push_back("static inline " + vtname + " " + pre + "from(const " + etname + "*, int64_t);");
            lines.push_back("static inline void " + pre + "push(" + vtname + "*, " + etname + ");");
            lines.push_back("static inline void " + pre + "reserve(" + vtname + "*, int64_t);");
            lines.push_back("static inline " + vtname + " " + pre + "clone(" + vtname + ");");
            lines.push_back("static inline void " + pre + "free(" + vtname + ");");
            lines.push_back("static inline " + etname + " " + pre + "get(" + vtname + ", int64_t);");
            lines.push_back("static inline void " + pre + "set(" + vtname + ", int64_t, " + etname + ");");
            lines.push_back("static inline " + vtname + " " + pre + "cat(" + vtname + ", " + vtname + ");");
            lines.push_back("static inline int " + pre + "eq(" + vtname + ", " + vtname + ");");
            if (et->kind == "int") {
                lines.push_back("static inline int64_t " + pre + "sum(" + vtname + ");");
                lines.push_back("static inline int64_t " + pre + "min(" + vtname + ");");
                lines.push_back("static inline int64_t " + pre + "max(" + vtname + ");");
            }
            if (et->kind == "float") {
                lines.push_back("static inline double " + pre + "sum(" + vtname + ");");
                lines.push_back("static inline double " + pre + "min(" + vtname + ");");
                lines.push_back("static inline double " + pre + "max(" + vtname + ");");
                lines.push_back("static inline double " + pre + "mean(" + vtname + ");");
                lines.push_back("static inline " + vtname + " " + pre + "vadd(" + vtname + ", " + vtname + ");");
                lines.push_back("static inline " + vtname + " " + pre + "vmul(" + vtname + ", " + vtname + ");");
                lines.push_back("static inline " + vtname + " " + pre + "vadd_scalar(" + vtname + ", double);");
                lines.push_back("static inline " + vtname + " " + pre + "vmul_scalar(" + vtname + ", double);");
                lines.push_back("static inline double " + pre + "vdot(" + vtname + ", " + vtname + ");");
                lines.push_back("static inline double " + pre + "vsum(" + vtname + ");");
                lines.push_back("static inline double " + pre + "vmin(" + vtname + ");");
                lines.push_back("static inline double " + pre + "vmax(" + vtname + ");");
            }
            if (et->kind == "int" || et->kind == "float" || et->kind == "bool" || et->kind == "str") {
                lines.push_back("static inline " + vtname + " " + pre + "sort(" + vtname + ");");
                lines.push_back("static inline int64_t " + pre + "indexof(" + vtname + ", " + etname + ");");
            }
            if (et->kind == "int" || et->kind == "float") {
                lines.push_back("static inline int64_t " + pre + "binary(" + vtname + ", " + etname + ");");
            }
            lines.push_back("static inline " + etname + " " + pre + "pop(" + vtname + "*);");
            lines.push_back("static inline void " + pre + "insert(" + vtname + "*, int64_t, " + etname + ");");
            lines.push_back("static inline int " + pre + "remove(" + vtname + "*, " + etname + ");");
            lines.push_back("static inline " + vtname + " " + pre + "slice(" + vtname + ", int64_t, int64_t, int64_t, int, int);");
            if (et->kind == "int" || et->kind == "float" || et->kind == "bool" || et->kind == "str") {
                lines.push_back("static inline int64_t " + pre + "count(" + vtname + ", " + etname + ");");
            }
            lines.push_back("static void pv_print_" + suffix(vt) + "(" + vtname + ");");
            lines.push_back("static PvStr pv_tostr_" + suffix(vt) + "(" + vtname + ");");
        }
        for (auto* mt : maps) {
            std::string mpre = map_prefix(mt), mtname = map_type_name(mt);
            lines.push_back("static inline void " + mpre + "set(" + mtname + "*, " + c_type(mt->elem) + ", " + c_type(mt->val) + ");");
            lines.push_back("static inline " + mtname + " " + mpre + "clone(" + mtname + ");");
            lines.push_back("static inline void " + mpre + "free(" + mtname + ");");
            lines.push_back("static inline " + c_type(mt->val) + " " + mpre + "get_or_abort(" + mtname + ", " + c_type(mt->elem) + ");");
            lines.push_back("static inline int " + mpre + "contains(" + mtname + ", " + c_type(mt->elem) + ");");
            lines.push_back("static inline int " + mpre + "remove(" + mtname + "*, " + c_type(mt->elem) + ");");
            lines.push_back("static inline " + c_type(Tnew("list", mt->elem)) + " " + mpre + "keys(" + mtname + ");");
            lines.push_back("static inline " + c_type(Tnew("list", mt->val)) + " " + mpre + "values(" + mtname + ");");
            lines.push_back("static inline int " + mpre + "eq(" + mtname + ", " + mtname + ");");
            lines.push_back("static void pv_print_" + suffix(mt) + "(" + mtname + ");");
            lines.push_back("static PvStr pv_tostr_" + suffix(mt) + "(" + mtname + ");");
        }
        for (auto* rt : results) {
            std::string rpre = result_prefix(rt), rtname = result_type_name(rt);
            lines.push_back("static inline " + rtname + " " + rpre + "ok(" + c_type(rt->elem) + ");");
            lines.push_back("static inline " + rtname + " " + rpre + "err(" + c_type(rt->val) + ");");
            lines.push_back("static inline int " + rpre + "is_ok(" + rtname + ");");
            lines.push_back("static inline " + c_type(rt->elem) + " " + rpre + "unwrap_ok(" + rtname + ");");
            lines.push_back("static inline " + c_type(rt->val) + " " + rpre + "unwrap_err(" + rtname + ");");
            lines.push_back("static inline int " + rpre + "eq(" + rtname + ", " + rtname + ");");
            lines.push_back("static void pv_print_" + suffix(rt) + "(" + rtname + ");");
            lines.push_back("static PvStr pv_tostr_" + suffix(rt) + "(" + rtname + ");");
        }
        for (auto& kv : checker->funcs) {
            auto* fd = kv.second->node;
            if (!fd->is_async) continue;
            std::string san = san_name(kv.first);
            std::string ps;
            for (size_t i = 0; i < kv.second->sig_p.size(); i++) { if (i) ps += ", "; ps += _param_ctype(kv.second->sig_p[i]) + " v_p" + std::to_string(i); }
            lines.push_back("static void* pv_task_thread_" + san + "(void*);");
            lines.push_back("static PvTask_" + san + " pv_task_spawn_" + san + "(" + (ps.empty() ? std::string("void") : ps) + ");");
        }
        for (auto& qual : class_quals) {
            auto* ci = checker->classes[qual];
            uint64_t dummy = 0; (void)dummy;
            (void)ci;
            // class print/tostr/new prototypes are declared via helper generation below
            lines.push_back("static void pv_print_" + suffix(Tnew("class", nullptr, nullptr, qual)) + "(" + cls_struct(qual) + "*);");
            lines.push_back("static PvStr pv_tostr_" + suffix(Tnew("class", nullptr, nullptr, qual)) + "(" + cls_struct(qual) + "*);");
            std::string ps;
            for (auto& fl : ci->fields_conc) { if (!ps.empty()) ps += ", "; ps += c_type(std::get<1>(fl)) + " v_" + std::get<0>(fl); }
            lines.push_back("static " + cls_struct(qual) + "* pv_new_" + san_name(qual) + "(" + (ps.empty() ? std::string("void") : ps) + ");");
        }
        lines.push_back("static PvVec_str pv_ssplit(PvStr,PvStr);");
        lines.push_back("static PvStr pv_sjoin(PvStr,PvVec_str);");
        for (auto& kv : checker->funcs) {
            auto* fi = kv.second;
            Node* fd = fi->node;
            std::string ps;
            for (size_t i = 0; i < fd->params.size() && i < fi->sig_p.size(); i++) {
                if (!ps.empty()) ps += ", ";
                ps += _param_ctype(fi->sig_p[i]) + " v_" + fd->params[i].name;
            }
            if (fd->is_extern)
                lines.push_back(c_type(fi->sig_r) + " " + fd->cname + "(" + (ps.empty() ? std::string("void") : ps) + ");");
            else
                lines.push_back("static " + c_type(fi->sig_r) + " " + fd->cname + "(" + (ps.empty() ? std::string("void") : ps) + ");");
        }
        for (auto& qual : class_quals) {
            auto* ci = checker->classes[qual];
            for (auto& mkv : ci->methods) {
                auto* mi = mkv.second;
                Node* mnode = mi->node;
                if (!mnode->strs.empty()) continue;
                std::string ps;
                for (size_t i = 0; i < mnode->params.size() && i < mi->sig_p.size(); i++) {
                    if (!ps.empty()) ps += ", ";
                    ps += _param_ctype(mi->sig_p[i]) + " v_" + mnode->params[i].name;
                }
                lines.push_back("static " + c_type(mi->sig_r) + " " + mnode->cname + "(" + ps + ");");
            }
        }
        for (auto& tq : thread_wrappers)
            lines.push_back("static void* " + _thr_name(tq) + "(void*);");
        std::string out;
        for (auto& l : lines) { out += l; out += "\n"; }
        return out;
    }
};
