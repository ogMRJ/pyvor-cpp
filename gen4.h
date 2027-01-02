#pragma once
#include "gen3.h"

// ---- Gen expression/call helpers (declared in gen5 via out-of-line defs) ----
inline std::vector<std::string> Gen::_free_value_lines(const std::string& ind, const std::string& code, Ty* ty) {
    std::string stmt = _elem_free_stmt(code, ty);
    if (stmt.empty()) return {};
    return {ind + stmt};
}
inline std::string Gen::_clone_if(const std::string& code, Ty* ty) {
    if (!ty) return code;
    Ty* d = resolve_ty(ty, "int");
    if (d->kind == "list") return vec_prefix(d->elem) + "clone(" + code + ")";
    if (d->kind == "dict") return map_prefix(d) + "clone(" + code + ")";
    if (d->kind == "builder") return "pv_sb_clone(" + code + ")";
    return code;
}
inline bool Gen::_is_temp_str(Node* node) {
    if (!node) return false;
    std::string k = node->k;
    try {
        if (k == "fstr") return true;
        if (k == "binop") return node->op == "+";
        if (k == "slice") return deref(node_ty(node->f["obj"]))->kind == "str";
        if (k == "index") return deref(node_ty(node->f["obj"]))->kind == "str";
        if (k == "call") {
            Node* fn = node->f["fn"];
            if (fn->k == "name") {
                if (fn->name == "input") return true;
                if (fn->name == "str") return false;
                std::string qual = cur_prefix.empty() ? fn->name : cur_prefix + "." + fn->name;
                auto it = checker->funcs.find(qual);
                if (it == checker->funcs.end() && !cur_prefix.empty()) it = checker->funcs.find(fn->name);
                if (it != checker->funcs.end()) return deref(it->second->sig_r)->kind == "str";
                return false;
            }
            if (fn->k == "attr") return false;
            return false;
        }
        if (k == "method") {
            std::string nm = node->name;
            if (nm == "upper" || nm == "lower" || nm == "strip" || nm == "replace" || nm == "join") return true;
            Node* obj = node->f["obj"];
            if (obj->k == "name" && cur_aliases.count(obj->name)) {
                auto target = cur_aliases[obj->name];
                if (target.first == "builtin") {
                    const std::string& mod = target.second;
                    if (mod == "http" && nm == "get") return true;
                    if (mod == "os" && nm == "getenv") return true;
                    if (mod == "fs" && nm == "read_text") return true;
                    if (mod == "text" && nm == "build") return true;
                    if (mod == "json" || mod == "base64") return true;
                    return false;
                }
                // user module method returning str -> temp (transfer)
                std::string qual = target.second + "." + nm;
                auto it = checker->funcs.find(qual);
                if (it != checker->funcs.end()) return deref(it->second->sig_r)->kind == "str";
                return false;
            }
            Ty* ot = deref(node_ty(obj));
            if (ot->kind == "class") {
                auto& methods = checker->classes[ot->cls]->methods;
                auto it = methods.find(nm);
                if (it != methods.end()) return deref(it->second->sig_r)->kind == "str";
            }
            if (ot->kind == "trait") {
                auto& tm = checker->traits[ot->cls].methods;
                auto it = tm.find(nm);
                if (it != tm.end()) return deref(it->second.ret_ty)->kind == "str";
            }
            return false;
        }
    } catch (...) { return false; }
    return false;
}
inline std::string Gen::_retain_if_borrowed_str(const std::string& code, Ty* ty, Node* node) {
    if (deref(ty)->kind == "str" && !_is_temp_str(node)) return "pv_str_retain(" + code + ")";
    return code;
}
inline bool Gen::_is_temp_container(Node* node) {
    if (!node) return false;
    try {
        std::string kk = deref(node_ty(node))->kind;
        if (kk != "list" && kk != "dict") return false;
        std::string k = node->k;
        if (k == "list" || k == "dictlit" || k == "compr") return true;
        if (k == "binop" && node->op == "+" && kk == "list") return true;
        if (k == "slice" && kk == "list") return true;
        if (k == "call") {
            Node* fn = node->f["fn"];
            if (fn->k == "name") {
                std::string qual = cur_prefix.empty() ? fn->name : cur_prefix + "." + fn->name;
                if (checker->funcs.count(qual) || checker->funcs.count(fn->name)) return true;
                return false;
            }
            if (fn->k == "attr") {
                Node* obj = fn->f["obj"];
                if (obj->k == "name" && cur_aliases.count(obj->name)) {
                    auto target = cur_aliases[obj->name];
                    if (target.first == "builtin") return target.second == "os" && fn->name == "args";
                    return checker->funcs.count(target.second + "." + fn->name) > 0;
                }
                Ty* ot = deref(node_ty(obj));
                if (ot->kind == "class") return checker->_lookup_method(ot->cls, fn->name).second != nullptr;
                return false;
            }
            return false;
        }
        if (k == "method") {
            if (node->name == "split") return true;
            Node* obj = node->f["obj"];
            if (obj->k == "name" && cur_aliases.count(obj->name)) {
                auto target = cur_aliases[obj->name];
                if (target.first == "builtin") return false;
                return checker->funcs.count(target.second + "." + node->name) > 0;
            }
            Ty* ot = deref(node_ty(obj));
            if (ot->kind == "class") return checker->_lookup_method(ot->cls, node->name).second != nullptr;
            if (ot->kind == "trait") return checker->traits[ot->cls].methods.count(node->name) > 0;
            return false;
        }
    } catch (...) { return false; }
    return false;
}
inline std::string Gen::_copy_for_assign(const std::string& code, Ty* ty, Node* node) {
    std::string kk = deref(ty)->kind;
    if ((kk == "list" || kk == "dict" || kk == "builder") && !_is_temp_container(node))
        return _clone_if(code, ty);
    return code;
}
inline bool Gen::_is_temp_owned(Node* node, Ty* ty) {
    if (!node || !ty) return false;
    std::string kk = deref(ty)->kind;
    if (kk == "list" || kk == "dict") return _is_temp_container(node);
    if (kk == "str") return _is_temp_str(node);
    return false;
}
inline std::pair<std::string,Ty*> Gen::_wrap_temp_result(std::vector<std::string>& decls, std::vector<std::string>& frees, const std::string& code, Ty* ty) {
    if (decls.empty()) return {code, ty};
    std::string body = join_strs(decls, " ");
    std::string fr = join_strs(frees, " ");
    if (!ty || deref(ty)->kind == "void")
        return {"({ " + body + " " + code + "; " + fr + " 0; })", ty};
    std::string rtmp = fresh("tr");
    return {"({ " + body + " " + c_type(deref(ty)) + " " + rtmp + " = " + code + "; " + fr + " " + rtmp + "; })", ty};
}
inline std::string Gen::_trait_wrap(const std::string& code, Ty* src_ty, Ty* dst_ty) {
    if (!dst_ty || !src_ty) return code;
    Ty* dst = deref(dst_ty);
    Ty* src = deref(src_ty);
    if (dst->kind == "trait" && src->kind == "class") {
        auto it = checker->trait_impls.find(dst->cls);
        if (it != checker->trait_impls.end()) {
            auto pos = std::find(it->second.begin(), it->second.end(), src->cls);
            if (pos != it->second.end()) {
                int tag = (int)(pos - it->second.begin());
                return "((" + c_type(dst) + "){" + std::to_string(tag) + ", (void*)(" + code + ")})";
            }
        }
    }
    return code;
}
inline std::string Gen::_promote(const std::string& code, Ty* from_ty, Ty* to_ty) {
    if (deref(to_ty)->kind == "float" && (deref(from_ty)->kind == "int" || deref(from_ty)->kind == "bool"))
        return "((double)(" + code + "))";
    if (deref(to_ty)->kind == "int" && deref(from_ty)->kind == "float")
        return "((int64_t)(" + code + "))";
    return code;
}
inline std::string Gen::_cast_class(const std::string& code, Ty* from_ty, Ty* to_ty) {
    if (!from_ty || !to_ty) return code;
    Ty* f = deref(from_ty);
    Ty* t = deref(to_ty);
    if (f->kind == "class" && t->kind == "class" && f->cls != t->cls)
        return "((" + c_type(t) + ")(" + code + "))";
    return code;
}
inline std::string Gen::_emit_call(const std::string& callee, std::vector<std::string> prefix_codes,
                                   std::vector<Node*>& args, std::vector<Ty*>& param_tys, Ty* ret_ty) {
    std::vector<std::string> codes = prefix_codes;
    std::vector<std::string> decls;
    std::vector<std::string> decl_frees;
    for (size_t idx = 0; idx < args.size(); idx++) {
        Node* a = args[idx];
        Ty* pty = idx < param_tys.size() ? param_tys[idx] : nullptr;
        auto pr = gen_expr(a);
        std::string ac = pr.first;
        Ty* at = pr.second;
        if (pty && deref(pty)->kind == "trait") {
            codes.push_back(_trait_wrap(ac, at, pty));
        } else if (pty && (deref(pty)->kind == "list" || deref(pty)->kind == "dict" || deref(pty)->kind == "builder")) {
            if (a->k == "name") {
                codes.push_back(cur_ptr_params.count(a->name) ? "v_" + a->name : "&v_" + a->name);
            } else if (a->k == "attr" && a->f["obj"] && a->f["obj"]->k == "name") {
                auto oc = gen_expr(a->f["obj"]);
                codes.push_back("&(" + oc.first + "->" + a->name + ")");
            } else {
                std::string tmp = fresh("arg");
                decls.push_back(c_type(deref(pty)) + " " + tmp + " = " + _copy_for_assign(ac, pty, a) + ";");
                std::string fs = _elem_free_stmt(tmp, pty);
                if (!fs.empty()) decl_frees.push_back(fs);
                codes.push_back("&" + tmp);
            }
        } else if (pty && deref(pty)->kind == "str" && !_is_temp_str(a)) {
            codes.push_back("pv_str_retain(" + ac + ")");
        } else {
            codes.push_back(pty ? _cast_class(ac, at, pty) : ac);
        }
    }
    std::string call = callee + "(" + join_strs(codes, ", ") + ")";
    if (decls.empty()) return call;
    std::string body = join_strs(decls, " ");
    std::string frees = join_strs(decl_frees, " ");
    if (!ret_ty || deref(ret_ty)->kind == "void")
        return "({ " + body + " " + call + "; " + frees + " 0; })";
    std::string rtmp = fresh("ret");
    return "({ " + body + " " + c_type(deref(ret_ty)) + " " + rtmp + " = " + call + "; " + frees + " " + rtmp + "; })";
}
