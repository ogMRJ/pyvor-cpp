#pragma once
#include "checker.h"

inline void Checker::check_program(std::vector<Node*> entry_stmts, std::vector<FileInfo*> in_files) {
    std::vector<FileInfo*> files = in_files;
    if (files.empty()) {
        static FileInfo entry_file;
        entry_file.stmts = entry_stmts;
        entry_file.prefix = "";
        for (auto* s : entry_stmts) {
            if (s->k == "import") {
                if (!is_module(s->name))
                    throw PvError("unknown module '" + s->name + "' (built-in modules: " + join_strs(MODULES, ", ") + "; user modules need a project entry file)", s->line);
                std::string alias = s->name2.empty() ? s->name.substr(s->name.find_last_of('.') == std::string::npos ? 0 : s->name.find_last_of('.') + 1) : s->name2;
                entry_file.aliases[alias] = {"builtin", s->name};
            }
        }
        files = {&entry_file};
    }
    this->files = files;
    // Phase A
    for (auto* f : files) {
        std::string prefix = f->prefix;
        for (auto* s : f->stmts) {
            if (s->k == "funcdef" || s->k == "externdef") {
                std::string qual = _qual(prefix, s->name);
                s->qualname = qual;
                if (funcs.count(qual) || templates.count(qual))
                    throw PvError("duplicate function '" + s->name + "'", s->line);
                if (s->strs.size() && s->k == "funcdef") {
                    templates[qual] = {s, prefix, s->strs, {}, Tnew("var")};
                } else {
                    auto* fi = new FuncInfo(); fi->node = s; fi->prefix = prefix; fi->ret_ty = Tnew("var");
                    funcs[qual] = fi;
                }
            } else if (s->k == "classdef") {
                std::string qual = _qual(prefix, s->name);
                s->qualname = qual;
                if (classes.count(qual) || class_templates.count(qual))
                    throw PvError("duplicate class '" + s->name + "'", s->line);
                if (!s->strs.empty()) {
                    class_templates[qual] = {s, prefix, s->strs, {}};
                } else {
                    auto* ci = new ClassInfo(); ci->node = s; ci->prefix = prefix;
                    classes[qual] = ci;
                }
            } else if (s->k == "enumdef") {
                std::string qual = _qual(prefix, s->name);
                s->qualname = qual;
                if (enums.count(qual)) throw PvError("duplicate enum '" + s->name + "'", s->line);
                enums[qual] = {s, prefix, {}};
            } else if (s->k == "traitdef") {
                std::string qual = _qual(prefix, s->name);
                s->qualname = qual;
                if (traits.count(qual)) throw PvError("duplicate trait '" + s->name + "'", s->line);
                traits[qual] = {s, prefix, {}};
            }
        }
    }
    // Phase B
    for (auto* f : files) {
        cur_prefix = f->prefix;
        cur_aliases = f->aliases;
        for (auto* s : f->stmts) {
            if (s->k == "funcdef" && !s->strs.empty()) {
                auto& tpl = templates[s->qualname];
                cur_tparams = std::set<std::string>(s->strs.begin(), s->strs.end());
                for (auto& prm : s->params) tpl.param_tys.push_back(prm.ann ? _ann_ty(prm.ann, prm.line) : Tnew("var"));
                tpl.ret_ty = s->retann ? _ann_ty(s->retann, s->line) : Tnew("var");
                cur_tparams.clear();
                _validate_needs(s);
            } else if (s->k == "funcdef") {
                auto* fi = funcs[s->qualname];
                for (auto& prm : s->params) fi->param_tys.push_back(prm.ann ? _ann_ty(prm.ann, prm.line) : Tnew("var"));
                fi->ret_ty = s->retann ? _ann_ty(s->retann, s->line) : Tnew("var");
                s->cname = "pv_fn_" + san_name(s->qualname);
                _validate_needs(s);
            } else if (s->k == "externdef") {
                auto* fi = funcs[s->qualname];
                for (auto& prm : s->params) fi->param_tys.push_back(prm.ann ? _ann_ty(prm.ann, prm.line) : Tnew("var"));
                fi->ret_ty = s->retann ? _ann_ty(s->retann, s->line) : Tnew("void");
                s->cname = s->name2;
                s->is_extern = true;
                for (auto* pt : fi->param_tys) {
                    std::string kk = deref(pt)->kind;
                    if (kk != "int" && kk != "float" && kk != "bool")
                        throw PvError("extern parameter types must be int, float or bool in Pyvor v0.1, got " + show_ty(pt), s->line);
                }
                std::string rk = deref(fi->ret_ty)->kind;
                if (rk != "int" && rk != "float" && rk != "bool" && rk != "void")
                    throw PvError("extern return type must be int, float, bool or void in Pyvor v0.1, got " + show_ty(fi->ret_ty), s->line);
            } else if (s->k == "classdef" && !s->strs.empty()) {
                auto& tpl = class_templates[s->qualname];
                cur_tparams = std::set<std::string>(s->strs.begin(), s->strs.end());
                for (auto* item : s->child) {
                    if (item->k == "annassign")
                        tpl.fields.push_back({item->name, _ann_ty(item->ann, item->line), item->has_expr ? item->f["expr"] : nullptr});
                }
                cur_tparams.clear();
            } else if (s->k == "classdef") {
                _register_class_fields(s);
            } else if (s->k == "enumdef") {
                auto& einfo = enums[s->qualname];
                std::set<std::string> seen;
                for (auto* v : s->child) {
                    if (seen.count(v->name)) throw PvError("duplicate variant '" + v->name + "' in enum '" + s->name + "'", v->line);
                    seen.insert(v->name);
                    std::vector<std::pair<std::string,Ty*>> flds;
                    for (auto& fl : v->fields) flds.push_back({std::get<0>(fl), _ann_ty(std::get<1>(fl), std::get<2>(fl))});
                    einfo.variants.push_back({v->name, flds});
                }
            } else if (s->k == "traitdef") {
                auto& tinfo = traits[s->qualname];
                for (auto* msig : s->child) {
                    if (msig->params.empty()) throw PvError("trait method '" + msig->name + "' needs a first parameter (usually 'self')", msig->line);
                    auto saved_tp = cur_tparams;
                    cur_tparams = std::set<std::string>(msig->strs.begin(), msig->strs.end());
                    std::vector<Ty*> ptys;
                    for (size_t pi = 1; pi < msig->params.size(); pi++)
                        ptys.push_back(msig->params[pi].ann ? _ann_ty(msig->params[pi].ann, msig->params[pi].line) : Tnew("var"));
                    Ty* rt = msig->retann ? _ann_ty(msig->retann, msig->line) : Tnew("var");
                    cur_tparams = saved_tp;
                    TraitMethodInfo tmi;
                    tmi.tparams = msig->strs;
                    tmi.param_tys = ptys;
                    tmi.ret_ty = rt;
                    tinfo.methods[msig->name] = tmi;
                }
            }
        }
    }
    // Resolve inheritance: effective fields + override validation
    for (auto& kv : classes) _effective_fields(kv.first, {});
    for (auto& kv : classes) {
        auto* cinfo = kv.second;
        if (cinfo->base.empty()) continue;
        for (auto& mkv : cinfo->methods) {
            auto found = _lookup_method(cinfo->base, mkv.first);
            if (!found.second) continue;
            auto* binfo = found.second;
            auto* minfo = mkv.second;
            if (binfo->param_tys.size() != minfo->param_tys.size())
                throw PvError("override of '" + mkv.first + "' must take the same number of arguments as the base method", minfo->node->line);
            for (size_t i = 0; i < binfo->param_tys.size(); i++)
                unify(binfo->param_tys[i], minfo->param_tys[i], minfo->node->line, "override of '" + mkv.first + "' parameter type mismatch");
            unify(binfo->ret_ty, minfo->ret_ty, minfo->node->line, "override of '" + mkv.first + "' return type mismatch");
        }
    }
    // impl registration
    {
        std::set<std::string> trait_names, class_names;
        for (auto& kv : traits) trait_names.insert(kv.first);
        for (auto& kv : classes) class_names.insert(kv.first);
        for (auto* f : files) {
            cur_prefix = f->prefix;
            cur_aliases = f->aliases;
            for (auto* s : f->stmts) {
                if (s->k != "impldef") continue;
                std::string tq = _resolve_named(s->name, trait_names);
                std::string cq = _resolve_named(s->name2, class_names);
                if (tq.empty()) throw PvError("impl of unknown trait '" + s->name + "'", s->line);
                if (cq.empty()) throw PvError("impl for unknown class '" + s->name2 + "'", s->line);
                auto& tmethods = traits[tq].methods;
                for (auto* mnode : s->child) {
                    auto tit = tmethods.find(mnode->name);
                    if (tit == tmethods.end())
                        throw PvError("trait '" + tq.substr(tq.rfind('.') == std::string::npos ? 0 : tq.rfind('.') + 1) + "' has no method '" + mnode->name + "'", mnode->line);
                    if (mnode->params.empty())
                        throw PvError("method '" + mnode->name + "' needs a first parameter (usually 'self')", mnode->line);
                    auto saved_tp = cur_tparams;
                    cur_tparams = std::set<std::string>(mnode->strs.begin(), mnode->strs.end());
                    std::vector<Ty*> ptys;
                    for (size_t pi = 1; pi < mnode->params.size(); pi++)
                        ptys.push_back(mnode->params[pi].ann ? _ann_ty(mnode->params[pi].ann, mnode->params[pi].line) : Tnew("var"));
                    Ty* rt = mnode->retann ? _ann_ty(mnode->retann, mnode->line) : Tnew("var");
                    cur_tparams = saved_tp;
                    if (mnode->strs != tit->second.tparams)
                        throw PvError("impl method '" + mnode->name + "' type parameters do not match trait '" + tq.substr(tq.rfind('.') == std::string::npos ? 0 : tq.rfind('.') + 1) + "'", mnode->line);
                    std::vector<std::string> a1, a2;
                    for (auto* p : ptys) a1.push_back(show_ty(p));
                    for (auto* p : tit->second.param_tys) a2.push_back(show_ty(p));
                    if (a1 != a2 || show_ty(rt) != show_ty(tit->second.ret_ty))
                        throw PvError("impl method '" + mnode->name + "' signature does not match trait '" + tq.substr(tq.rfind('.') == std::string::npos ? 0 : tq.rfind('.') + 1) + "'", mnode->line);
                    mnode->qualname = cq + "." + mnode->name;
                    mnode->cname = "pv_mth_" + san_name(cq) + "_" + mnode->name;
                    _validate_needs(mnode);
                    auto* fi = new FuncInfo(); fi->node = mnode; fi->prefix = cq; fi->param_tys = ptys; fi->ret_ty = rt;
                    classes[cq]->methods[mnode->name] = fi;
                }
                auto& lst = trait_impls[tq];
                if (std::find(lst.begin(), lst.end(), cq) == lst.end()) lst.push_back(cq);
            }
        }
    }
    // Phase C
    global_env.clear();
    global_conc.clear();
    definite.clear();
    for (size_t idx = 0; idx < files.size(); idx++) {
        auto* f = files[idx];
        cur_prefix = f->prefix;
        cur_aliases = f->aliases;
        modules.clear();
        for (auto& kv : f->aliases) if (kv.second.first == "builtin") modules.insert(kv.first);
        bool is_entry = idx == 0;
        if (is_entry) {
            env = global_env;
            cur_func = ""; cur_node = nullptr; cur_ret_ty = nullptr; has_needs = false; cur_needs.clear();
            definite.clear();
        }
        for (auto* s : f->stmts) {
            try {
                if (s->k == "funcdef" && !s->strs.empty()) {
                    // template: checked per instantiation
                } else if (s->k == "funcdef") {
                    _check_function(s);
                } else if (s->k == "classdef" && !s->strs.empty()) {
                    // generic class template: checked per instantiation
                } else if (s->k == "classdef") {
                    _check_class_body(s);
                } else if (s->k == "externdef" || s->k == "enumdef" || s->k == "traitdef" || s->k == "impldef") {
                    // declarations only
                } else if (is_entry) {
                    check_stmt(s);
                }
            } catch (PvError& err) {
                auto entry = std::make_pair(err.line, err.msg);
                if (std::find(errors.begin(), errors.end(), entry) == errors.end()) errors.push_back(entry);
            }
        }
        if (is_entry) global_env = env;
    }
    if (!errors.empty()) {
        std::string joined;
        for (auto& e : errors) {
            if (!joined.empty()) joined += "\n";
            joined += "line " + std::to_string(e.first) + ": " + e.second;
        }
        throw PvError(std::to_string(errors.size()) + " compile error(s):\n" + joined, errors[0].first);
    }
    // Finalize
    for (auto& kv : funcs) {
        auto* fi = kv.second;
        Node* node = fi->node;
        std::string ret_fb = node->aux ? "int" : "void"; // has_retval stored in aux for methods? set below
        // has_retval tracked via node->aux bit1 set by return checking
        ret_fb = (node->aux & 2) ? "int" : "void";
        fi->sig_p.clear();
        for (auto* p : fi->param_tys) fi->sig_p.push_back(resolve_ty(p, "int"));
        fi->sig_r = resolve_ty(fi->ret_ty, ret_fb);
        fi->locals_conc.clear();
        // env snapshot stored on node via aux map not available; use node->strs2? Instead checker stores env in a side map keyed by node ptr via env_of
        auto* envmap = env_of(node);
        if (envmap) for (auto& e2 : *envmap) fi->locals_conc[e2.first] = resolve_ty(e2.second, "int");
    }
    for (auto& kv : classes) {
        auto* ci = kv.second;
        ci->fields_conc.clear();
        for (auto& fl : ci->fields) ci->fields_conc.push_back({std::get<0>(fl), resolve_ty(std::get<1>(fl), "int"), std::get<2>(fl)});
        for (auto& mkv : ci->methods) {
            auto* mi = mkv.second;
            Node* mnode = mi->node;
            std::string ret_fb = (mnode->aux & 2) ? "int" : "void";
            mi->sig_p.clear();
            mi->sig_p.push_back(Tnew("class", nullptr, nullptr, kv.first));
            for (auto* p : mi->param_tys) mi->sig_p.push_back(resolve_ty(p, "int"));
            mi->sig_r = resolve_ty(mi->ret_ty, ret_fb);
            mi->locals_conc.clear();
            auto* envmap = env_of(mnode);
            if (envmap) for (auto& e2 : *envmap) mi->locals_conc[e2.first] = resolve_ty(e2.second, "int");
        }
    }
    for (auto& kv : global_env) global_conc[kv.first] = resolve_ty(kv.second, "int");
}
