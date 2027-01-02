#pragma once
#include "checker_prog.h"

inline std::vector<std::tuple<std::string, Ty*, Node*>> Checker::_effective_fields(const std::string& qual, std::set<std::string> seen) {
    auto* cinfo = classes[qual];
    if (cinfo->fields_ready) return cinfo->fields;
    if (seen.count(qual)) {
        std::string shortname = qual.substr(qual.rfind('.') + 1);
        throw PvError("cyclic class inheritance involving '" + shortname + "'", cinfo->node->line);
    }
    seen.insert(qual);
    std::vector<std::tuple<std::string, Ty*, Node*>> fields;
    if (!cinfo->base.empty()) fields = _effective_fields(cinfo->base, seen);
    std::set<std::string> inherited;
    bool seen_default = false;
    for (auto& f : fields) {
        inherited.insert(std::get<0>(f));
        if (std::get<2>(f)) seen_default = true;
    }
    for (auto& f : cinfo->own_fields) {
        std::string fname = std::get<0>(f);
        if (inherited.count(fname))
            throw PvError("field '" + fname + "' is already defined in a base class of '" + qual.substr(qual.rfind('.') + 1) + "'", cinfo->node->line);
        if (!std::get<2>(f) && seen_default)
            throw PvError("fields with defaults must come last in a class (including inherited fields)", cinfo->node->line);
        if (std::get<2>(f)) seen_default = true;
        fields.push_back(f);
        inherited.insert(fname);
    }
    cinfo->fields = fields;
    cinfo->fields_ready = true;
    return fields;
}

inline std::pair<std::string, FuncInfo*> Checker::_lookup_method(const std::string& qual0, const std::string& name) {
    std::string qual = qual0;
    std::set<std::string> seen;
    while (!qual.empty() && !seen.count(qual)) {
        seen.insert(qual);
        auto it = classes.find(qual);
        if (it == classes.end()) break;
        auto mit = it->second->methods.find(name);
        if (mit != it->second->methods.end()) return {qual, mit->second};
        qual = it->second->base;
    }
    return {"", nullptr};
}

inline void Checker::_register_class_fields(Node* node) {
    std::string qual = node->qualname;
    auto* cinfo = classes[qual];
    if (!node->name2.empty()) {
        std::string bq;
        if (!node->targs.empty()) {
            if (!node->strs.empty()) throw PvError("generic subclass inheritance is not supported yet", node->line);
            std::set<std::string> tnames;
            for (auto& kv : class_templates) tnames.insert(kv.first);
            std::string tq = _resolve_named(node->name2, tnames);
            if (tq.empty()) throw PvError("unknown generic base class '" + node->name2 + "'", node->line);
            auto& tpl = class_templates[tq];
            if (node->targs.size() != tpl.tparams.size())
                throw PvError("generic base '" + node->name2 + "' takes " + std::to_string(tpl.tparams.size()) + " type argument(s), got " + std::to_string(node->targs.size()), node->line);
            std::vector<Ty*> arg_tys;
            for (auto* a : node->targs) arg_tys.push_back(_ann_ty(a, node->line));
            bq = _instantiate_class(tq, arg_tys, node->line);
        } else {
            if (!node->strs.empty()) throw PvError("generic classes cannot inherit yet", node->line);
            std::set<std::string> cnames;
            for (auto& kv : classes) cnames.insert(kv.first);
            bq = _resolve_named(node->name2, cnames);
            if (bq.empty()) throw PvError("unknown base class '" + node->name2 + "'", node->line);
        }
        if (bq == qual) throw PvError("a class cannot inherit from itself", node->line);
        cinfo->base = bq;
    }
    std::vector<std::tuple<std::string,Ty*,Node*>> fields;
    std::map<std::string, FuncInfo*> methods;
    bool seen_default = false;
    for (auto* item : node->child) {
        if (item->k == "annassign") {
            for (auto& f : fields)
                if (std::get<0>(f) == item->name)
                    throw PvError("duplicate field '" + item->name + "' in class '" + node->name + "'", item->line);
            Ty* fty = _ann_ty(item->ann, item->line);
            Node* dexpr = item->has_expr ? item->f["expr"] : nullptr;
            if (dexpr) seen_default = true;
            else if (seen_default) throw PvError("fields with defaults must come last in a class", item->line);
            fields.push_back({item->name, fty, dexpr});
        } else if (item->k == "funcdef") {
            std::string mname = item->name;
            if (methods.count(mname))
                throw PvError("duplicate method '" + mname + "' in class '" + node->name + "'", item->line);
            if (item->params.empty())
                throw PvError("method '" + mname + "' needs a first parameter (usually 'self')", item->line);
            auto saved_tp = cur_tparams;
            cur_tparams = std::set<std::string>(item->strs.begin(), item->strs.end());
            std::vector<Ty*> ptys;
            for (size_t pi = 1; pi < item->params.size(); pi++)
                ptys.push_back(item->params[pi].ann ? _ann_ty(item->params[pi].ann, item->params[pi].line) : Tnew("var"));
            Ty* rt = item->retann ? _ann_ty(item->retann, item->line) : Tnew("var");
            cur_tparams = saved_tp;
            item->qualname = qual + "." + mname;
            item->cname = "pv_mth_" + san_name(qual) + "_" + mname;
            _validate_needs(item);
            auto* fi = new FuncInfo(); fi->node = item; fi->param_tys = ptys; fi->ret_ty = rt;
            methods[mname] = fi;
        }
    }
    cinfo->own_fields = fields;
    cinfo->methods = methods;
}

inline void Checker::_check_function(Node* node) {
    FuncInfo* info = funcs[node->qualname];
    auto saved_env = env;
    auto saved_func = cur_func;
    Node* saved_node = cur_node;
    Ty* saved_ret = cur_ret_ty;
    auto saved_needs = cur_needs;
    bool saved_has = has_needs;
    auto saved_def = definite;
    env.clear();
    for (size_t i = 0; i < node->params.size(); i++) {
        auto& prm = node->params[i];
        Ty* pty = i < info->param_tys.size() ? info->param_tys[i] : Tnew("var");
        if (env.count(prm.name)) throw PvError("duplicate parameter '" + prm.name + "'", prm.line);
        env[prm.name] = pty;
    }
    definite = std::set<std::string>();
    for (auto& kv : env) definite.insert(kv.first);
    cur_func = node->qualname;
    cur_node = node;
    cur_ret_ty = info->ret_ty;
    has_needs = node->aux & 1;
    cur_needs = std::set<std::string>(node->needs.begin(), node->needs.end());
    node->aux &= ~2;
    check_block(node->child);
    node_envs[node] = env;
    env = saved_env; cur_func = saved_func; cur_node = saved_node; cur_ret_ty = saved_ret;
    cur_needs = saved_needs; has_needs = saved_has; definite = saved_def;
}

inline void Checker::_check_class_body(Node* node) {
    std::string qual = node->qualname;
    auto* cinfo = classes[qual];
    auto saved_env = env;
    auto saved_def = definite;
    env.clear();
    definite.clear();
    for (auto& fl : cinfo->fields) {
        Node* dexpr = std::get<2>(fl);
        if (dexpr) unify(std::get<1>(fl), check_expr(dexpr), dexpr->line, "field '" + std::get<0>(fl) + "' default type mismatch");
    }
    env = saved_env;
    definite = saved_def;
    for (auto& mkv : cinfo->methods) {
        Node* mnode = mkv.second->node;
        if (!mnode->strs.empty()) continue; // generic methods checked per instantiation
        auto s_env = env; auto s_func = cur_func; Node* s_node = cur_node; Ty* s_ret = cur_ret_ty;
        auto s_needs = cur_needs; bool s_has = has_needs; auto s_def = definite;
        env.clear();
        std::string selfname = mnode->params[0].name;
        env[selfname] = Tnew("class", nullptr, nullptr, qual);
        for (size_t pi = 1; pi < mnode->params.size(); pi++) {
            auto& prm = mnode->params[pi];
            if (env.count(prm.name)) throw PvError("duplicate parameter '" + prm.name + "'", prm.line);
            env[prm.name] = pi - 1 < mkv.second->param_tys.size() ? mkv.second->param_tys[pi - 1] : Tnew("var");
        }
        definite.clear();
        for (auto& kv : env) definite.insert(kv.first);
        cur_func = mnode->qualname;
        cur_node = mnode;
        cur_ret_ty = mkv.second->ret_ty;
        has_needs = mnode->aux & 1;
        cur_needs = std::set<std::string>(mnode->needs.begin(), mnode->needs.end());
        mnode->aux &= ~2;
        check_block(mnode->child);
        node_envs[mnode] = env;
        env = s_env; cur_func = s_func; cur_node = s_node; cur_ret_ty = s_ret;
        cur_needs = s_needs; has_needs = s_has; definite = s_def;
    }
}

static Ann* clone_ann(Ann* a) {
    if (!a) return nullptr;
    Ann* c = new_ann(a->kind);
    c->parts = a->parts;
    c->a = clone_ann(a->a);
    c->b = clone_ann(a->b);
    for (auto* x : a->args) c->args.push_back(clone_ann(x));
    return c;
}
static Node* clone_node(Node* n) {
    if (!n) return nullptr;
    Node* c = new_node(n->k, n->line);
    c->name = n->name; c->name2 = n->name2; c->op = n->op;
    c->iv = n->iv; c->fv = n->fv; c->bv = n->bv; c->aux = n->aux;
    c->strs = n->strs; c->strs2 = n->strs2; c->needs = n->needs;
    c->qualname = n->qualname; c->cname = n->cname; c->inst_qual = n->inst_qual;
    c->enum_variant_qual = n->enum_variant_qual; c->enum_variant_idx = n->enum_variant_idx;
    c->is_extern = n->is_extern; c->has_expr = n->has_expr;
    c->ann = clone_ann(n->ann);
    c->retann = clone_ann(n->retann);
    for (auto& prm : n->params) c->params.push_back({prm.name, clone_ann(prm.ann), prm.line});
    for (auto& fl : n->fields) c->fields.push_back({std::get<0>(fl), clone_ann(std::get<1>(fl)), std::get<2>(fl)});
    for (auto* a : n->targs) c->targs.push_back(clone_ann(a));
    c->is_async = n->is_async; c->trait_insts = n->trait_insts;
    for (auto& fl : n->rfields) c->rfields.push_back({std::get<0>(fl), copy_ty(std::get<1>(fl)), std::get<2>(fl)});
    for (auto& kv : n->f) c->f[kv.first] = clone_node(kv.second);
    for (auto* x : n->child) c->child.push_back(clone_node(x));
    for (auto* x : n->child2) c->child2.push_back(clone_node(x));
    for (auto& pr : n->pairs) c->pairs.push_back({clone_node(pr.first), clone_node(pr.second)});
    if (n->ty) c->ty = copy_ty(n->ty);
    return c;
}

inline std::string Checker::_instantiate_class(const std::string& tq, std::vector<Ty*> arg_tys, int line) {
    auto& tpl = class_templates[tq];
    std::vector<std::string> keyparts;
    for (auto* a : arg_tys) keyparts.push_back(show_ty(a));
    auto key = std::make_pair(tq, keyparts);
    auto it = class_instantiations.find(key);
    if (it != class_instantiations.end()) return it->second;
    std::map<std::string,Ty*> subst;
    for (size_t i = 0; i < tpl.tparams.size(); i++) subst[tpl.tparams[i]] = arg_tys[i];
    std::string conc = tq;
    for (auto* a : arg_tys) conc += "$" + san_name(show_ty(a));
    class_instantiations[key] = conc;
    Node* node_copy = clone_node(tpl.node);
    node_copy->qualname = conc;
    node_copy->strs.clear();
    std::string saved_prefix = cur_prefix;
    auto saved_subst = cur_subst;
    cur_prefix = tpl.prefix;
    for (auto& kv : subst) cur_subst[kv.first] = kv.second;
    try {
        std::string base_qual;
        std::vector<std::tuple<std::string,Ty*,Node*>> fields;
        if (!node_copy->name2.empty()) {
            if (!node_copy->targs.empty()) {
                std::set<std::string> tnames;
                for (auto& kv : class_templates) tnames.insert(kv.first);
                std::string btq = _resolve_named(node_copy->name2, tnames);
                if (btq.empty()) throw PvError("unknown generic base class '" + node_copy->name2 + "'", line);
                auto& btpl = class_templates[btq];
                if (node_copy->targs.size() != btpl.tparams.size())
                    throw PvError("generic base '" + node_copy->name2 + "' takes " + std::to_string(btpl.tparams.size()) + " type argument(s), got " + std::to_string(node_copy->targs.size()), line);
                std::vector<Ty*> barg_tys;
                for (auto* a : node_copy->targs) barg_tys.push_back(_ann_ty(a, line));
                base_qual = _instantiate_class(btq, barg_tys, line);
            } else {
                std::set<std::string> cnames;
                for (auto& kv : classes) cnames.insert(kv.first);
                base_qual = _resolve_named(node_copy->name2, cnames);
                if (base_qual.empty()) {
                    std::set<std::string> tnames2;
                    for (auto& kv : class_templates) tnames2.insert(kv.first);
                    if (!_resolve_named(node_copy->name2, tnames2).empty())
                        throw PvError("generic base '" + node_copy->name2 + "' needs type arguments (e.g. " + node_copy->name2.substr(node_copy->name2.rfind('.') == std::string::npos ? 0 : node_copy->name2.rfind('.') + 1) + "[int])", line);
                    throw PvError("unknown base class '" + node_copy->name2 + "'", line);
                }
            }
            if (base_qual == conc) throw PvError("a class cannot inherit from itself", line);
            fields = _effective_fields(base_qual, {});
        }
        std::set<std::string> inherited;
        bool seen_default = false;
        for (auto& f : fields) {
            inherited.insert(std::get<0>(f));
            if (std::get<2>(f)) seen_default = true;
        }
        for (auto* item : node_copy->child) {
            if (item->k == "annassign") {
                if (inherited.count(item->name))
                    throw PvError("field '" + item->name + "' is already defined in a base class of '" + conc.substr(conc.rfind('.') == std::string::npos ? 0 : conc.rfind('.') + 1) + "'", item->line);
                Node* dexpr = item->has_expr ? item->f["expr"] : nullptr;
                if (!dexpr && seen_default)
                    throw PvError("fields with defaults must come last in a class (including inherited fields)", item->line);
                if (dexpr) seen_default = true;
                fields.push_back({item->name, _ann_ty(item->ann, item->line), dexpr});
                inherited.insert(item->name);
            }
        }
        auto* cinfo = new ClassInfo();
        cinfo->node = node_copy; cinfo->prefix = tpl.prefix; cinfo->fields = fields;
        cinfo->own_fields = fields; cinfo->fields_ready = true; cinfo->base = base_qual;
        classes[conc] = cinfo;
        for (auto* item : node_copy->child) {
            if (item->k != "funcdef") continue;
            if (item->params.empty())
                throw PvError("method '" + item->name + "' needs a first parameter (usually 'self')", item->line);
            auto saved_tp = cur_tparams;
            cur_tparams = std::set<std::string>(item->strs.begin(), item->strs.end());
            std::vector<Ty*> ptys;
            for (size_t pi = 1; pi < item->params.size(); pi++)
                ptys.push_back(item->params[pi].ann ? _ann_ty(item->params[pi].ann, item->params[pi].line) : Tnew("var"));
            Ty* rt = item->retann ? _ann_ty(item->retann, item->line) : Tnew("var");
            cur_tparams = saved_tp;
            item->qualname = conc + "." + item->name;
            item->cname = "pv_mth_" + san_name(conc) + "_" + item->name;
            _validate_needs(item);
            auto* fi = new FuncInfo(); fi->node = item; fi->prefix = conc; fi->param_tys = ptys; fi->ret_ty = rt;
            cinfo->methods[item->name] = fi;
        }
        if (!base_qual.empty()) {
            for (auto& mkv : cinfo->methods) {
                auto found = _lookup_method(base_qual, mkv.first);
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
        _check_class_body(node_copy);
    } catch (...) {
        cur_subst = saved_subst; cur_prefix = saved_prefix;
        throw;
    }
    cur_subst = saved_subst;
    cur_prefix = saved_prefix;
    return conc;
}

inline std::string Checker::_instantiate_trait_method(const std::string& cq, const std::string& mname, const std::vector<std::string>& tps, std::map<std::string,Ty*>& subst, int line) {
    auto cit = classes.find(cq);
    if (cit == classes.end() || !cit->second->methods.count(mname))
        throw PvError("class '" + cq.substr(cq.rfind('.') == std::string::npos ? 0 : cq.rfind('.') + 1) + "' has no method '" + mname + "'", line);
    auto* impl = cit->second->methods[mname];
    std::string suffix;
    for (auto& tp : tps) { if (!suffix.empty()) suffix += "_"; suffix += san_name(show_ty(subst[tp])); }
    std::string iqual = cq + "." + mname + "$" + suffix;
    if (funcs.count(iqual)) return iqual;
    Node* node_copy = clone_node(impl->node);
    node_copy->qualname = iqual;
    node_copy->strs.clear();
    node_copy->cname = "pv_mth_" + san_name(iqual);
    auto* fi = new FuncInfo();
    fi->node = node_copy;
    fi->prefix = cit->second->prefix;
    fi->param_tys.push_back(Tnew("class", nullptr, nullptr, cq));
    for (auto* p : impl->param_tys) fi->param_tys.push_back(_subst_ty(p, subst));
    fi->ret_ty = _subst_ty(impl->ret_ty, subst);
    funcs[iqual] = fi;
    instantiated_quals.push_back(iqual);
    auto saved_subst = cur_subst;
    for (auto& kv : subst) cur_subst[kv.first] = kv.second;
    try { _check_function(node_copy); } catch (...) { cur_subst = saved_subst; throw; }
    cur_subst = saved_subst;
    return iqual;
}

inline Ty* Checker::_call_generic(const std::string& qual, std::vector<Node*>& args, int line, Node* call_node) {
    auto& tpl = templates[qual];
    if (args.size() != tpl.param_tys.size())
        throw PvError("function '" + qual.substr(qual.rfind('.') == std::string::npos ? 0 : qual.rfind('.') + 1) + "' takes " + std::to_string(tpl.param_tys.size()) + " argument(s), got " + std::to_string(args.size()), line);
    std::map<std::string,Ty*> subst;
    for (size_t i = 0; i < args.size(); i++) {
        Ty* aty = check_expr(args[i]);
        _solve_tparam(tpl.param_tys[i], aty, subst, args[i]->line);
    }
    for (auto& tp : tpl.tparams)
        if (!subst.count(tp))
            throw PvError("cannot infer type parameter '" + tp + "' for call to '" + qual.substr(qual.rfind('.') == std::string::npos ? 0 : qual.rfind('.') + 1) + "'", line);
    std::vector<std::string> keyparts;
    for (auto& tp : tpl.tparams) keyparts.push_back(show_ty(subst[tp]));
    auto key = std::make_pair(qual, keyparts);
    Ty* ret_ty = _subst_ty(tpl.ret_ty, subst);
    auto it = instantiations.find(key);
    if (it != instantiations.end()) {
        if (call_node) call_node->inst_qual = it->second;
        return ret_ty;
    }
    std::vector<std::string> sfx;
    for (auto& tp : tpl.tparams) sfx.push_back(san_name(show_ty(subst[tp])));
    std::string iqual = qual + "$" + join_strs(sfx, "_");
    instantiations[key] = iqual;
    if (call_node) call_node->inst_qual = iqual;
    Node* node_copy = clone_node(tpl.node);
    node_copy->qualname = iqual;
    node_copy->strs.clear();
    node_copy->cname = "pv_fn_" + san_name(iqual);
    auto* fi = new FuncInfo();
    fi->node = node_copy; fi->prefix = tpl.prefix;
    for (auto* p : tpl.param_tys) fi->param_tys.push_back(_subst_ty(p, subst));
    fi->ret_ty = _subst_ty(tpl.ret_ty, subst);
    funcs[iqual] = fi;
    instantiated_quals.push_back(iqual);
    auto saved_subst = cur_subst;
    for (auto& kv : subst) cur_subst[kv.first] = kv.second;
    try {
        _check_function(node_copy);
    } catch (...) {
        cur_subst = saved_subst;
        throw;
    }
    cur_subst = saved_subst;
    return ret_ty;
}

inline std::vector<std::tuple<std::string,Ty*,Node*>> Checker::_template_fields(const std::string& qual, std::set<std::string> seen) {
    auto& tpl = class_templates[qual];
    Node* node = tpl.node;
    seen.insert(qual);
    std::vector<std::tuple<std::string,Ty*,Node*>> fields;
    if (!node->name2.empty()) {
        if (!node->targs.empty()) {
            std::set<std::string> tnames;
            for (auto& kv : class_templates) tnames.insert(kv.first);
            std::string btq = _resolve_named(node->name2, tnames);
            if (!btq.empty() && !seen.count(btq)) {
                auto& btpl = class_templates[btq];
                auto saved_tp = cur_tparams;
                cur_tparams = std::set<std::string>(tpl.tparams.begin(), tpl.tparams.end());
                std::map<std::string,Ty*> subst_b;
                for (size_t i = 0; i < btpl.tparams.size() && i < node->targs.size(); i++)
                    subst_b[btpl.tparams[i]] = _ann_ty(node->targs[i], node->line);
                cur_tparams = saved_tp;
                for (auto& bf : _template_fields(btq, seen))
                    fields.push_back({std::get<0>(bf), _subst_ty(std::get<1>(bf), subst_b), std::get<2>(bf)});
            }
        } else {
            std::set<std::string> cnames;
            for (auto& kv : classes) cnames.insert(kv.first);
            std::string bq = _resolve_named(node->name2, cnames);
            if (!bq.empty()) fields = _effective_fields(bq, {});
        }
    }
    for (auto& f : tpl.fields) fields.push_back(f);
    return fields;
}

inline Ty* Checker::_check_construct(const std::string& qual, std::vector<Node*>& args, int line, Node* call_node) {
    if (class_templates.count(qual)) {
        auto& tpl = class_templates[qual];
        auto tfields = _template_fields(qual, {});
        int required = 0;
        for (auto& f : tfields) if (!std::get<2>(f)) required++;
        if (!((int)args.size() >= required && (int)args.size() <= (int)tfields.size())) {
            std::string span = required == (int)tfields.size() ? std::to_string(required) : std::to_string(required) + ".." + std::to_string(tfields.size());
            throw PvError(qual.substr(qual.rfind('.') == std::string::npos ? 0 : qual.rfind('.') + 1) + "() takes " + span + " argument(s), got " + std::to_string(args.size()), line);
        }
        std::map<std::string,Ty*> subst;
        for (size_t i = 0; i < args.size(); i++) {
            Ty* aty = check_expr(args[i]);
            _solve_tparam(std::get<1>(tfields[i]), aty, subst, args[i]->line);
        }
        for (auto& tp : tpl.tparams)
            if (!subst.count(tp)) throw PvError("cannot infer type parameter '" + tp + "'", line);
        std::vector<Ty*> arg_tys;
        for (auto& tp : tpl.tparams) arg_tys.push_back(subst[tp]);
        std::string conc = _instantiate_class(qual, arg_tys, line);
        if (call_node) call_node->inst_qual = conc;
        return Tnew("class", nullptr, nullptr, conc);
    }
    auto* ci = classes[qual];
    int required = 0;
    for (auto& f : ci->fields) if (!std::get<2>(f)) required++;
    if (!((int)args.size() >= required && (int)args.size() <= (int)ci->fields.size())) {
        std::string span = required == (int)ci->fields.size() ? std::to_string(required) : std::to_string(required) + ".." + std::to_string(ci->fields.size());
        throw PvError(qual.substr(qual.rfind('.') == std::string::npos ? 0 : qual.rfind('.') + 1) + "() takes " + span + " argument(s), got " + std::to_string(args.size()), line);
    }
    for (size_t i = 0; i < args.size(); i++)
        unify(std::get<1>(ci->fields[i]), check_expr(args[i]), args[i]->line, "constructor argument '" + std::get<0>(ci->fields[i]) + "' type mismatch");
    return Tnew("class", nullptr, nullptr, qual);
}

inline Ty* Checker::_check_user_member(const std::string& modqual, const std::string& member, std::vector<Node*>& args, int line, Node* call_node) {
    std::string fkey = modqual + "." + member;
    if (classes.count(fkey) || class_templates.count(fkey))
        return _check_construct(fkey, args, line, call_node);
    if (templates.count(fkey))
        return _call_generic(fkey, args, line, call_node);
    auto it = funcs.find(fkey);
    if (it != funcs.end()) {
        auto* info = it->second;
        if (args.size() != info->param_tys.size())
            throw PvError("function '" + member + "' takes " + std::to_string(info->param_tys.size()) + " argument(s), got " + std::to_string(args.size()), line);
        for (size_t i = 0; i < args.size(); i++)
            unify(info->param_tys[i], check_expr(args[i]), args[i]->line, "argument type mismatch in call to '" + member + "'");
        return info->ret_ty;
    }
    throw PvError("module '" + modqual + "' has no function or class '" + member + "'", line);
}

inline void Checker::check_block(const std::vector<Node*>& body) {
    for (auto* s : body) {
        try { check_stmt(s); }
        catch (PvError& err) {
            auto entry = std::make_pair(err.line, err.msg);
            if (std::find(errors.begin(), errors.end(), entry) == errors.end()) errors.push_back(entry);
        }
    }
}

inline Ty* Checker::_binop_type(const std::string& op, Ty* lt, Ty* rt, int line) {
    Ty* dl = deref(lt); Ty* dr = deref(rt);
    if (op == "and" || op == "or") {
        unify(lt, Tnew("bool"), line, "'" + op + "' operands must be bool");
        unify(rt, Tnew("bool"), line, "'" + op + "' operands must be bool");
        return Tnew("bool");
    }
    if (op == "==" || op == "!=" || op == "<" || op == "<=" || op == ">" || op == ">=") {
        if (dl->kind == "void" || dr->kind == "void")
            throw PvError("cannot compare a value with no result", line);
        if (dl->kind == "list" || dl->kind == "dict" || dl->kind == "class" || dl->kind == "enum" || dl->kind == "result" ||
            dr->kind == "list" || dr->kind == "dict" || dr->kind == "class" || dr->kind == "enum" || dr->kind == "result") {
            if (op != "==" && op != "!=")
                throw PvError(show_ty(lt) + " values only support == and != comparisons", line);
            unify(lt, rt, line, "comparison of different types");
        } else {
            unify_numeric(lt, rt, line);
        }
        return Tnew("bool");
    }
    if (op == "+") {
        if (dl->kind == "str" || dr->kind == "str") {
            unify(lt, Tnew("str"), line, "string concatenation requires str operands");
            unify(rt, Tnew("str"), line, "string concatenation requires str operands");
            return Tnew("str");
        }
        if (dl->kind == "list" || dr->kind == "list") {
            unify(lt, rt, line, "list concatenation requires the same element type");
            return lt;
        }
        unify_numeric(lt, rt, line);
        return numeric_result(lt, rt);
    }
    if (op == "/") {
        unify_numeric(lt, rt, line);
        return Tnew("float");
    }
    // - * // %
    if (dl->kind == "str" || dr->kind == "str" || dl->kind == "list" || dr->kind == "list" || dl->kind == "dict" || dr->kind == "dict")
        throw PvError("operator '" + op + "' requires numeric operands", line);
    unify_numeric(lt, rt, line);
    return numeric_result(lt, rt);
}

inline Ty* Checker::_iter_elem(Node* it, int line) {
    if (it->k == "call" && it->f["fn"] && it->f["fn"]->k == "name" && it->f["fn"]->name == "range") {
        auto& args = it->child;
        if (args.size() < 1 || args.size() > 3)
            throw PvError("range() takes 1 to 3 arguments", it->line);
        for (auto* a : args) unify(Tnew("int"), check_expr(a), a->line, "range() arguments must be int");
        it->ty = Tnew("range");
        return Tnew("int");
    }
    Ty* ty = deref(check_expr(it));
    if (ty->kind == "list") return ty->elem;
    if (ty->kind == "dict") return ty->elem;
    if (ty->kind == "str") return Tnew("str");
    if (ty->kind == "var") {
        Ty* elem = Tnew("var");
        ty->link = Tnew("list", elem);
        return elem;
    }
    throw PvError("cannot iterate over " + show_ty(ty), line);
}
