#pragma once
#include "gen5.h"

inline std::pair<std::string,Ty*> Gen::gen_module_method(const std::string& mod, const std::string& name, std::vector<Node*>& args, Node* e) {
    std::vector<std::string> decls, frees;
    std::map<int,std::string> overrides;
    if (!(mod == "thread" && name == "spawn")) {
        for (size_t idx = 0; idx < args.size(); idx++) {
            Node* a = args[idx];
            Ty* at = node_ty(a);
            if (mod == "sort" && deref(at)->kind == "list" && deref(deref(at)->elem)->kind == "str") continue;
            if (_is_temp_owned(a, at)) {
                auto pr = gen_expr(a);
                std::string tmp = fresh("marg");
                decls.push_back(c_type(deref(at)) + " " + tmp + " = " + pr.first + ";");
                frees.push_back(_elem_free_stmt(tmp, at));
                overrides[(int)idx] = tmp;
            }
        }
    }
    auto res = _gen_module_method_inner(mod, name, args, e, overrides.empty() ? nullptr : &overrides);
    return _wrap_temp_result(decls, frees, res.first, res.second);
}
inline std::pair<std::string,Ty*> Gen::_gen_module_method_inner(const std::string& mod, const std::string& name, std::vector<Node*>& args, Node* e, std::map<int,std::string>* overrides) {
    std::vector<std::string> codes;
    std::vector<Ty*> tys;
    for (size_t idx = 0; idx < args.size(); idx++) {
        Node* a = args[idx];
        if (overrides && overrides->count((int)idx)) { codes.push_back((*overrides)[(int)idx]); tys.push_back(node_ty(a)); }
        else { auto pr = gen_expr(a); codes.push_back(pr.first); tys.push_back(pr.second); }
    }
    auto dbl = [&](size_t i) { return "((double)(" + codes[i] + "))"; };
    if (mod == "math") {
        if (name == "sqrt" || name == "sin" || name == "cos" || name == "tan" || name == "exp" || name == "log")
            return {name + "(" + dbl(0) + ")", Tnew("float")};
        if (name == "pow") return {"pow(" + dbl(0) + ", " + dbl(1) + ")", Tnew("float")};
        if (name == "floor") return {"((int64_t)floor(" + dbl(0) + "))", Tnew("int")};
        if (name == "ceil") return {"((int64_t)ceil(" + dbl(0) + "))", Tnew("int")};
        if (name == "abs") {
            if (deref(tys[0])->kind == "float") return {"fabs(" + codes[0] + ")", Tnew("float")};
            std::string c = codes[0];
            return {"((" + c + ") >= 0 ? (" + c + ") : -(" + c + "))", Tnew("int")};
        }
        if (name == "min" || name == "max") {
            if (deref(tys[0])->kind == "float" || deref(tys[1])->kind == "float")
                return {(name == "min" ? "fmin" : "fmax") + std::string("(") + dbl(0) + ", " + dbl(1) + ")", Tnew("float")};
            std::string sym = name == "min" ? "<" : ">";
            return {"((" + codes[0] + ") " + sym + " (" + codes[1] + ") ? (" + codes[0] + ") : (" + codes[1] + "))", Tnew("int")};
        }
        if (name == "sum_ints") return {vec_prefix(Tnew("int")) + "sum(" + codes[0] + ")", Tnew("int")};
        if (name == "sum_floats") return {vec_prefix(Tnew("float")) + "sum(" + codes[0] + ")", Tnew("float")};
        if (name == "mean_floats") return {vec_prefix(Tnew("float")) + "mean(" + codes[0] + ")", Tnew("float")};
        if (name == "min_ints") return {vec_prefix(Tnew("int")) + "min(" + codes[0] + ")", Tnew("int")};
        if (name == "max_ints") return {vec_prefix(Tnew("int")) + "max(" + codes[0] + ")", Tnew("int")};
        if (name == "min_floats") return {vec_prefix(Tnew("float")) + "min(" + codes[0] + ")", Tnew("float")};
        if (name == "max_floats") return {vec_prefix(Tnew("float")) + "max(" + codes[0] + ")", Tnew("float")};
    }
    if (mod == "random") {
        if (name == "seed") return {"pv_rand_seed(" + codes[0] + ")", Tnew("void")};
        if (name == "randint") return {"pv_rand_range(" + codes[0] + ", " + codes[1] + ")", Tnew("int")};
        if (name == "randbelow") return {"pv_rand_below(" + codes[0] + ")", Tnew("int")};
        if (name == "randfloat") return {"pv_rand_float()", Tnew("float")};
    }
    if (mod == "time") {
        if (name == "now") return {"pv_now_seconds()", Tnew("float")};
        if (name == "clock") return {"pv_clock_seconds()", Tnew("float")};
        if (name == "sleep") return {"pv_sleep_seconds(" + dbl(0) + ")", Tnew("void")};
    }
    if (mod == "os") {
        if (name == "getenv") return {"pv_getenv_str(" + codes[0] + ")", Tnew("str")};
        if (name == "setenv") return {"pv_setenv_str(" + codes[0] + ", " + codes[1] + ")", Tnew("void")};
        if (name == "cwd") return {"pv_cwd_str()", Tnew("str")};
        if (name == "system") return {"pv_system_str(" + codes[0] + ")", Tnew("int")};
        if (name == "exit") return {"exit((int)(" + codes[0] + "))", Tnew("void")};
        if (name == "args") return {"pv_os_args()", Tnew("list", Tnew("str"))};
    }
    if (mod == "fs") {
        if (name == "read_text") return {"pv_read_text_file(pv_cstr(" + codes[0] + "))", Tnew("str")};
        if (name == "write_text") return {"pv_write_text_file(pv_cstr(" + codes[0] + "), " + codes[1] + ")", Tnew("bool")};
        if (name == "exists") return {"pv_path_exists(pv_cstr(" + codes[0] + "))", Tnew("bool")};
    }
    if (mod == "json") {
        if (name == "encode_str") return {"pv_json_quote(" + codes[0] + ")", Tnew("str")};
        if (name == "encode_int") return {"pv_i64_str(" + codes[0] + ")", Tnew("str")};
        if (name == "encode_float") return {"pv_f64_str(" + codes[0] + ")", Tnew("str")};
        if (name == "encode_bool") return {"pv_tostr_bool(" + codes[0] + ")", Tnew("str")};
        if (name == "encode_str_list") return {"pv_json_encode_str_list(" + codes[0] + ")", Tnew("str")};
    }
    if (mod == "base64") {
        if (name == "encode") return {"pv_b64_encode(" + codes[0] + ")", Tnew("str")};
        if (name == "decode") return {"pv_b64_decode(" + codes[0] + ")", Tnew("str")};
    }
    if (mod == "text") {
        if (name == "builder") return {"((PvBuilder){0,0,0})", Tnew("builder")};
        if (name == "push") {
            if (args[0]->k != "name") throw PvError("codegen: text.push() target must be a builder variable", e->line);
            return {"pv_sb_push(&v_" + args[0]->name + ", " + codes[1] + ")", Tnew("void")};
        }
        if (name == "build") return {"pv_sb_build(" + codes[0] + ")", Tnew("str")};
        if (name == "size") return {"((" + codes[0] + ").n)", Tnew("int")};
        if (name == "repeat") return {"pv_srepeat(" + codes[0] + ", " + codes[1] + ")", Tnew("str")};
        if (name == "reverse") return {"pv_sreverse(" + codes[0] + ")", Tnew("str")};
        if (name == "contains") return {"pv_scontains(" + codes[0] + ", " + codes[1] + ")", Tnew("bool")};
        if (name == "starts_with") return {"pv_sstartswith(" + codes[0] + ", " + codes[1] + ")", Tnew("bool")};
        if (name == "ends_with") return {"pv_sendswith(" + codes[0] + ", " + codes[1] + ")", Tnew("bool")};
        if (name == "count") return {"pv_scount(" + codes[0] + ", " + codes[1] + ")", Tnew("int")};
    }
    if (mod == "sort") {
        if (name == "sort_ints" || name == "sort_floats" || name == "sort_strs" || name == "sort_bools")
            return {vec_prefix(deref(tys[0])->elem) + "sort(" + codes[0] + ")", tys[0]};
    }
    if (mod == "search") {
        if (name == "binary_ints") return {vec_prefix(Tnew("int")) + "binary(" + codes[0] + ", " + codes[1] + ")", Tnew("int")};
        if (name == "binary_floats") return {vec_prefix(Tnew("float")) + "binary(" + codes[0] + ", " + codes[1] + ")", Tnew("int")};
        if (name == "contains_int") return {"(" + vec_prefix(Tnew("int")) + "indexof(" + codes[0] + ", " + codes[1] + ") >= 0)", Tnew("bool")};
        if (name == "contains_str") return {"(" + vec_prefix(Tnew("str")) + "indexof(" + codes[0] + ", " + codes[1] + ") >= 0)", Tnew("bool")};
        if (name == "index_of_int") return {vec_prefix(Tnew("int")) + "indexof(" + codes[0] + ", " + codes[1] + ")", Tnew("int")};
        if (name == "index_of_str") return {vec_prefix(Tnew("str")) + "indexof(" + codes[0] + ", " + codes[1] + ")", Tnew("int")};
    }
    if (mod == "bits") {
        if (name == "band") return {"((" + codes[0] + ") & (" + codes[1] + "))", Tnew("int")};
        if (name == "bor") return {"((" + codes[0] + ") | (" + codes[1] + "))", Tnew("int")};
        if (name == "bxor") return {"((" + codes[0] + ") ^ (" + codes[1] + "))", Tnew("int")};
        if (name == "shl") return {"((" + codes[0] + ") << ((" + codes[1] + ") & 63))", Tnew("int")};
        if (name == "shr") return {"((" + codes[0] + ") >> ((" + codes[1] + ") & 63))", Tnew("int")};
        if (name == "bnot") return {"~(" + codes[0] + ")", Tnew("int")};
        if (name == "popcount") return {"pv_popcount64(" + codes[0] + ")", Tnew("int")};
    }
    if (mod == "hash") {
        if (name == "fnv1a") return {"((int64_t)pv_fnv1a(" + codes[0] + "))", Tnew("int")};
    }
    if (mod == "log") {
        if (name == "info" || name == "warn" || name == "error") {
            std::string up = name;
            for (auto& ch : up) ch = std::toupper((unsigned char)ch);
            return {"pv_log_line(\"" + up + "\", " + codes[0] + ")", Tnew("void")};
        }
    }
    if (mod == "http") {
        if (name == "get") return {"pv_http_get(" + codes[0] + ")", Tnew("str")};
        if (name == "status") return {"pv_http_status(" + codes[0] + ")", Tnew("int")};
    }
    if (mod == "simd") {
        std::string spre = vec_prefix(Tnew("float"));
        if (name == "vadd" || name == "vmul") return {spre + name + "(" + codes[0] + ", " + codes[1] + ")", Tnew("list", Tnew("float"))};
        if (name == "vadd_scalar" || name == "vmul_scalar") return {spre + name + "(" + codes[0] + ", ((double)(" + codes[1] + ")))", Tnew("list", Tnew("float"))};
        if (name == "vdot") return {spre + "vdot(" + codes[0] + ", " + codes[1] + ")", Tnew("float")};
        if (name == "vsum" || name == "vmin" || name == "vmax") return {spre + name + "(" + codes[0] + ")", Tnew("float")};
    }
    if (mod == "thread") {
        if (name == "spawn") {
            Node* fn_node = args[0];
            std::string qual;
            if (fn_node->k == "name") {
                for (auto cand : { cur_prefix.empty() ? fn_node->name : cur_prefix + "." + fn_node->name, fn_node->name })
                    if (checker->funcs.count(cand)) { qual = cand; break; }
            } else if (fn_node->k == "attr" && fn_node->f["obj"] && fn_node->f["obj"]->k == "name") {
                auto it = cur_aliases.find(fn_node->f["obj"]->name);
                if (it != cur_aliases.end() && it->second.first == "user") {
                    std::string cand = it->second.second + "." + fn_node->name;
                    if (checker->funcs.count(cand)) qual = cand;
                }
            }
            if (qual.empty()) throw PvError("codegen: thread.spawn() first argument must be a function name", e->line);
            thread_wrappers.insert(qual);
            auto* fd = checker->funcs[qual]->node;
            auto& sigp = checker->funcs[qual]->sig_p;
            std::string wname = _thr_name(qual);
            if (sigp.empty()) {
                std::string tid = fresh("tid");
                return {"({ int64_t " + tid + " = pv_thread_start(" + wname + ", NULL); pv_scope_register(" + tid + ", &pv_thr_done[" + tid + "], NULL); " + tid + "; })", Tnew("thread")};
            }
            Ty* pty = deref(sigp[0]);
            std::string ac = codes[1];
            Ty* at = tys[1];
            if (pty->kind == "class") {
                std::string tid = fresh("tid");
                return {"({ int64_t " + tid + " = pv_thread_start(" + wname + ", (void*)(" + ac + ")); pv_scope_register(" + tid + ", &pv_thr_done[" + tid + "], NULL); " + tid + "; })", Tnew("thread")};
            }
            ac = _copy_for_assign(ac, at, args[1]);
            ac = _retain_if_borrowed_str(ac, at, args[1]);
            std::string bt = fresh("box");
            std::string tid = fresh("tid");
            std::string code = "({ " + c_type(pty) + "* " + bt + " = (" + c_type(pty) + "*)malloc(sizeof(" + c_type(pty) + ")); *" + bt + " = " + ac + "; int64_t " + tid + " = pv_thread_start(" + wname + ", " + bt + "); pv_scope_register(" + tid + ", &pv_thr_done[" + tid + "], NULL); " + tid + "; })";
            return {code, Tnew("thread")};
        }
        if (name == "join") return {"pv_thread_join(" + codes[0] + ")", Tnew("void")};
        if (name == "done") return {"pv_thread_done(" + codes[0] + ")", Tnew("bool")};
    }
    if (mod == "net") {
        if (name == "listen") return {"pv_net_listen(" + codes[0] + ")", Tnew("int")};
        if (name == "accept") return {"pv_net_accept(" + codes[0] + ")", Tnew("int")};
        if (name == "read") return {"pv_net_read(" + codes[0] + ", " + codes[1] + ")", Tnew("str")};
        if (name == "write") return {"pv_net_write(" + codes[0] + ", " + codes[1] + ")", Tnew("int")};
        if (name == "close") return {"pv_net_close(" + codes[0] + ")", Tnew("void")};
    }
    throw PvError("codegen: unknown module function " + mod + "." + name + "()", e->line);
}

inline std::pair<std::string,Ty*> Gen::gen_method(Node* e) {
    if (!e->enum_variant_qual.empty()) return _gen_enum_construct(e);
    Node* obj = e->f["obj"];
    if (obj && obj->k == "name" && cur_aliases.count(obj->name)) return _gen_method_inner(e);
    Ty* ot = nullptr;
    try { ot = deref(node_ty(obj)); } catch (...) { return _gen_method_inner(e); }
    if (!ot || (ot->kind != "str" && ot->kind != "list" && ot->kind != "dict")) return _gen_method_inner(e);
    std::vector<std::string> decls, frees;
    std::string oc_override;
    bool obj_temp = _is_temp_owned(obj, ot);
    if (obj_temp) {
        auto oc_pr = gen_expr(obj);
        std::string tmp = fresh("mobj");
        decls.push_back(c_type(ot) + " " + tmp + " = " + oc_pr.first + ";");
        oc_override = tmp;
        if (e->name != "keys" && e->name != "values") frees.push_back(_elem_free_stmt(tmp, ot));
    }
    std::vector<std::string> arg_overrides;
    std::vector<std::string>* arg_ov_ptr = nullptr;
    if (e->name != "set") {
        arg_overrides.assign(e->child.size(), "");
        for (size_t idx = 0; idx < e->child.size(); idx++) {
            Node* a = e->child[idx];
            Ty* at = node_ty(a);
            if (_is_temp_owned(a, at)) {
                auto pr = gen_expr(a);
                std::string tmp = fresh("marg");
                decls.push_back(c_type(deref(at)) + " " + tmp + " = " + pr.first + ";");
                frees.push_back(_elem_free_stmt(tmp, at));
                arg_overrides[idx] = tmp;
            }
        }
        arg_ov_ptr = &arg_overrides;
    }
    auto res = _gen_method_inner(e, oc_override, arg_ov_ptr);
    std::string code = res.first;
    if (e->name == "get" && ot->kind == "dict" && obj_temp) code = _clone_elem_expr(code, res.second);
    return _wrap_temp_result(decls, frees, code, res.second);
}

inline std::pair<std::string,Ty*> Gen::_gen_method_inner(Node* e, const std::string& oc_override, std::vector<std::string>* arg_overrides) {
    std::string name = e->name;
    if (e->f["obj"] && e->f["obj"]->k == "name" && cur_aliases.count(e->f["obj"]->name)) {
        auto target = cur_aliases[e->f["obj"]->name];
        if (target.first == "builtin") return gen_module_method(target.second, name, e->child, e);
        return gen_user_member_call(e);
    }
    std::string oc;
    Ty* ot = nullptr;
    if (!oc_override.empty()) {
        oc = oc_override;
        ot = deref(node_ty(e->f["obj"]));
    } else {
        auto oc_pr = gen_expr(e->f["obj"]);
        oc = oc_pr.first;
        ot = oc_pr.second;
    }
    std::vector<std::string> arg_codes;
    for (size_t idx = 0; idx < e->child.size(); idx++) {
        if (arg_overrides && !(*arg_overrides)[idx].empty()) arg_codes.push_back((*arg_overrides)[idx]);
        else arg_codes.push_back(gen_expr(e->child[idx]).first);
    }
    if (deref(ot)->kind == "trait") {
        auto& tinfo = checker->traits[deref(ot)->cls];
        auto mit = tinfo.methods.find(name);
        if (mit == tinfo.methods.end()) throw PvError("codegen: trait has no method '" + name + "'", e->line);
        Ty* ret_ty = e->trait_insts.empty() ? mit->second.ret_ty : node_ty(e);
        std::vector<Ty*> ptys = mit->second.param_tys;
        std::vector<std::string> acodes;
        for (size_t i = 0; i < e->child.size(); i++) {
            Ty* pty = i < ptys.size() ? ptys[i] : node_ty(e->child[i]);
            acodes.push_back(_copy_for_assign(arg_codes[i], pty, e->child[i]));
        }
        std::string tv = fresh("tv");
        std::vector<std::string> stmts;
        stmts.push_back(c_type(deref(ot)) + " " + tv + " = " + oc + ";");
        std::string rv;
        if (deref(ret_ty)->kind != "void") {
            rv = fresh("tr");
            stmts.push_back(c_type(deref(ret_ty)) + " " + rv + " = " + zero_expr(deref(ret_ty)) + ";");
        }
        std::string cases;
        auto iit = checker->trait_impls.find(deref(ot)->cls);
        std::vector<std::string> impls = iit == checker->trait_impls.end() ? std::vector<std::string>{} : iit->second;
        for (size_t idx = 0; idx < impls.size(); idx++) {
            auto* cinfo = checker->classes[impls[idx]];
            auto mit2 = cinfo->methods.find(name);
            if (mit2 == cinfo->methods.end()) continue;
            std::string cn = mit2->second->node->cname;
            auto iit2 = e->trait_insts.find(impls[idx]);
            if (iit2 != e->trait_insts.end()) cn = checker->funcs[iit2->second]->node->cname;
            std::string call = cn + "((" + cls_struct(impls[idx]) + "*)" + tv + ".obj";
            for (auto& ac : acodes) call += ", " + ac;
            call += ")";
            cases += "case " + std::to_string(idx) + ": " + (rv.empty() ? call + "; break;" : rv + " = " + call + "; break;");
        }
        stmts.push_back("switch (" + tv + ".tag) { " + cases + " }");
        stmts.push_back(rv.empty() ? "0;" : rv + ";");
        std::string code = "({ " + join_strs(stmts, " ") + " })";
        return {code, ret_ty};
    }
    if (deref(ot)->kind == "result") {
        std::string pre = result_prefix(deref(ot));
        if (name == "is_ok") return {pre + "is_ok(" + oc + ")", Tnew("bool")};
        if (name == "is_err") return {"(!" + pre + "is_ok(" + oc + "))", Tnew("bool")};
        if (name == "ok") return {pre + "unwrap_ok(" + oc + ")", deref(ot)->elem};
        if (name == "err") return {pre + "unwrap_err(" + oc + ")", deref(ot)->val};
        if (name == "unwrap_or") {
            std::string tmp = fresh("r");
            return {"({ " + c_type(deref(ot)) + " " + tmp + " = " + oc + "; " + tmp + ".tag ? " + tmp + ".u.ok : (" + arg_codes[0] + "); })", deref(ot)->elem};
        }
        throw PvError("codegen: unknown Result method '" + name + "'", e->line);
    }
    if (deref(ot)->kind == "class") {
        std::string owner;
        FuncInfo* mi = nullptr;
        std::string q = deref(ot)->cls;
        std::set<std::string> seen_inh;
        while (!q.empty() && !seen_inh.count(q)) {
            seen_inh.insert(q);
            auto cit = checker->classes.find(q);
            if (cit == checker->classes.end()) break;
            auto mit = cit->second->methods.find(name);
            if (mit != cit->second->methods.end()) { owner = q; mi = mit->second; break; }
            q = cit->second->base;
        }
        if (!mi) throw PvError("codegen: class has no method '" + name + "'", e->line);
        auto iit3 = e->trait_insts.find(owner);
        if (iit3 != e->trait_insts.end()) mi = checker->funcs[iit3->second];
        std::vector<Ty*> rest(mi->sig_p.begin() + (mi->sig_p.empty() ? 0 : 1), mi->sig_p.end());
        std::string self_code = owner == deref(ot)->cls ? oc : "((" + cls_struct(owner) + "*)(" + oc + "))";
        return {_emit_call(mi->node->cname, {self_code}, e->child, rest, mi->sig_r), mi->sig_r};
    }
    if (deref(ot)->kind == "dict") {
        std::string pre = map_prefix(deref(ot));
        if (name == "get") return {pre + "get_or_abort(" + oc + ", " + arg_codes[0] + ")", deref(ot)->val};
        if (name == "contains") return {pre + "contains(" + oc + ", " + arg_codes[0] + ")", Tnew("bool")};
        if (name == "keys") return {pre + "keys(" + oc + ")", Tnew("list", deref(ot)->elem)};
        if (name == "values") return {pre + "values(" + oc + ")", Tnew("list", deref(ot)->val)};
        if (name == "remove") {
            if (e->f["obj"]->k != "name") throw PvError("dict.remove() target must be a dict variable in Pyvor", e->line);
            return {pre + "remove(" + _addr_of(e->f["obj"]->name) + ", " + arg_codes[0] + ")", Tnew("bool")};
        }
        if (name == "set") {
            if (e->f["obj"]->k != "name") throw PvError("dict.set() target must be a dict variable in Pyvor", e->line);
            std::string kc = _clone_if(arg_codes[0], deref(ot)->elem);
            std::string vc = _clone_if(arg_codes[1], deref(ot)->val);
            kc = _retain_if_borrowed_str(kc, deref(ot)->elem, e->child[0]);
            vc = _retain_if_borrowed_str(vc, deref(ot)->val, e->child[1]);
            return {pre + "set(" + _addr_of(e->f["obj"]->name) + ", " + kc + ", " + vc + ")", Tnew("void")};
        }
        throw PvError("codegen: unknown dict method '" + name + "'", e->line);
    }
    if (deref(ot)->kind == "list" && (name == "pop" || name == "remove" || name == "index" || name == "count" || name == "insert" || name == "reserve")) {
        std::string pre = vec_prefix(deref(ot)->elem);
        if (name == "index") return {pre + "indexof(" + oc + ", " + arg_codes[0] + ")", Tnew("int")};
        if (name == "count") return {pre + "count(" + oc + ", " + arg_codes[0] + ")", Tnew("int")};
        if (name == "reserve") return {pre + "reserve(" + _addr_of(e->f["obj"]->name) + ", " + arg_codes[0] + ")", Tnew("void")};
        if (e->f["obj"]->k != "name") throw PvError(name + "() target must be a list variable in Pyvor", e->line);
        if (name == "pop") return {pre + "pop(" + _addr_of(e->f["obj"]->name) + ")", deref(ot)->elem};
        if (name == "remove") return {pre + "remove(" + _addr_of(e->f["obj"]->name) + ", " + arg_codes[0] + ")", Tnew("bool")};
        throw PvError("insert() can only be used as a statement on a list variable", e->line);
    }
    if (name == "append") throw PvError("append() can only be used as a statement on a list variable", e->line);
    if (name == "upper") return {"pv_supper(" + oc + ")", Tnew("str")};
    if (name == "lower") return {"pv_slower(" + oc + ")", Tnew("str")};
    if (name == "strip") return {"pv_sstrip(" + oc + ")", Tnew("str")};
    if (name == "replace") return {"pv_sreplace(" + oc + ", " + arg_codes[0] + ", " + arg_codes[1] + ")", Tnew("str")};
    if (name == "split") return {"pv_ssplit(" + oc + ", " + arg_codes[0] + ")", Tnew("list", Tnew("str"))};
    if (name == "join") return {"pv_sjoin(" + oc + ", " + arg_codes[0] + ")", Tnew("str")};
    throw PvError("codegen: unknown method '" + name + "'", e->line);
}
