#pragma once
#include "lexer.h"

struct Ann;
struct Node;
struct Param { std::string name; Ann* ann = nullptr; int line = 0; };
struct Ann {
    std::string kind; // int float bool str void list dict class qclass generic
    Ann* a = nullptr;
    Ann* b = nullptr;
    std::vector<std::string> parts;
    std::vector<Ann*> args;
};
static std::vector<std::unique_ptr<Ann>> g_ann_arena;
static Ann* new_ann(const std::string& kind) {
    g_ann_arena.push_back(std::make_unique<Ann>());
    Ann* a = g_ann_arena.back().get();
    a->kind = kind;
    return a;
}

struct Node {
    std::string k;
    int line = 0;
    std::string name;
    std::string name2;
    std::string op;
    long long iv = 0;
    double fv = 0;
    bool bv = false;
    int aux = 0;
    std::map<std::string, Node*> f;
    std::vector<Node*> child;
    std::vector<Node*> child2;
    std::vector<std::pair<Node*, Node*>> pairs;
    std::vector<std::string> strs;
    std::vector<std::string> strs2;
    std::vector<Param> params;
    Ann* ann = nullptr;
    Ann* retann = nullptr;
    std::vector<std::string> needs;
    std::vector<std::tuple<std::string, Ann*, int>> fields; // enum payload / class raw fields
    std::vector<Ann*> targs; // base class type arguments (generic inheritance)
    std::vector<std::tuple<std::string, Ty*, int>> rfields; // match-resolved payload fields
    Ty* ty = nullptr;
    std::string qualname;
    std::string cname;
    std::string inst_qual;
    std::map<std::string, std::string> trait_insts; // cq -> instantiated qualname (generic trait/method calls)
    std::string enum_variant_qual;
    int enum_variant_idx = -1;
    bool is_extern = false;
    bool is_async = false;
    bool has_expr = false;
};
static std::vector<std::unique_ptr<Node>> g_node_arena;
static Node* new_node(const std::string& kind, int line) {
    g_node_arena.push_back(std::make_unique<Node>());
    Node* n = g_node_arena.back().get();
    n->k = kind; n->line = line;
    return n;
}
