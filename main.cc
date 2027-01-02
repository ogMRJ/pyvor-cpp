#include "gen8.h"
#ifndef _WIN32
#include <sys/wait.h>
#else
#ifndef WIFEXITED
#define WIFEXITED(st) (1)
#define WEXITSTATUS(st) ((st) & 0xff)
#endif
#endif
#ifndef _WIN32
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#else
#include <winsock2.h>
#include <ws2tcpip.h>
#endif
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <unistd.h>
namespace fs = std::filesystem;

// ---------- small utils ----------
static std::string pyvor_tmpdir();
static std::string pyvor_cache_dir();
static bool file_exists(const std::string& p) { return fs::is_regular_file(p); }
static bool dir_exists(const std::string& p) { return fs::is_directory(p); }
static std::string read_file_str(const std::string& p) {
    std::ifstream in(p);
    std::stringstream ss; ss << in.rdbuf();
    return ss.str();
}
static void write_file_str(const std::string& p, const std::string& s) {
    std::ofstream out(p);
    out << s;
}
static std::string json_escape(const std::string& s) {
    std::string out;
    for (unsigned char c : s) {
        if (c == '"') out += "\\\"";
        else if (c == '\\') out += "\\\\";
        else if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else if (c == '\t') out += "\\t";
        else if (c < 0x20) { char b[8]; std::snprintf(b, sizeof b, "\\u%04x", c); out += b; }
        else out += (char)c;
    }
    return out;
}
static std::string shell_quote(const std::string& s) {
#ifdef _WIN32
    // cmd.exe /c mangles commands starting with a quoted path; leave
    // space-free paths bare (the common case for compiler/temp paths).
    if (s.find_first_of(" \t\"&|<>^%") == std::string::npos) return s;
    std::string out = "\"";
    for (char c : s) { if (c == '"') out += "\\\""; else out += c; }
    out += "\"";
    return out;
#else
    std::string out = "'";
    for (char c : s) { if (c == '\'') out += "'\\''"; else out += c; }
    out += "'";
    return out;
#endif
}
static int run_cmd_capture(const std::string& cmd, std::string& output) {
    output.clear();
    FILE* pipe = popen((cmd + " 2>&1").c_str(), "r");
    if (!pipe) return -1;
    char buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, pipe)) > 0) output.append(buf, n);
    int rc = pclose(pipe);
    return WIFEXITED(rc) ? WEXITSTATUS(rc) : rc;
}
static std::string which_program(const std::string& name) {
    std::string out;
#ifdef _WIN32
    std::string cmd = "where " + name + " 2>nul";
#else
    std::string cmd = "command -v " + shell_quote(name) + " 2>/dev/null";
#endif
    if (run_cmd_capture(cmd, out) == 0) {
        std::string t = trim_str(out);
        if (!t.empty()) return t.substr(0, t.find('\n'));
    }
    return "";
}
static std::string getcwd_str() {
    char buf[4096];
    return getcwd(buf, sizeof buf) ? std::string(buf) : std::string(".");
}
static std::string abs_path(const std::string& p) {
    std::error_code ec;
    auto r = fs::absolute(fs::path(p), ec);
    return ec ? p : r.string();
}
static std::string dir_of(const std::string& p) {
    auto d = fs::path(p).parent_path();
    return d.empty() ? std::string(".") : d.string();
}
static std::string base_of(const std::string& p) { return fs::path(p).filename().string(); }
static std::string joinp(const std::string& a, const std::string& b) { return (fs::path(a) / b).string(); }
static std::vector<std::string> split_dotted(const std::string& s) {
    std::vector<std::string> out;
    size_t start = 0;
    while (true) {
        auto pos = s.find('.', start);
        out.push_back(s.substr(start, pos == std::string::npos ? pos : pos - start));
        if (pos == std::string::npos) break;
        start = pos + 1;
    }
    return out;
}

// ---------- SHA256 (for build cache keys) ----------
struct Sha256 {
    uint32_t h[8] = {0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
    static uint32_t rotr(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }
    void block(const unsigned char* p) {
        static const uint32_t K[64] = {
            0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
            0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
            0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
            0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
            0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
            0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
            0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
            0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
        uint32_t w[64];
        for (int i = 0; i < 16; i++) w[i] = (uint32_t(p[i*4])<<24)|(uint32_t(p[i*4+1])<<16)|(uint32_t(p[i*4+2])<<8)|uint32_t(p[i*4+3]);
        for (int i = 16; i < 64; i++) {
            uint32_t s0 = rotr(w[i-15],7) ^ rotr(w[i-15],18) ^ (w[i-15] >> 3);
            uint32_t s1 = rotr(w[i-2],17) ^ rotr(w[i-2],19) ^ (w[i-2] >> 10);
            w[i] = w[i-16] + s0 + w[i-7] + s1;
        }
        uint32_t a=h[0],b=h[1],c=h[2],d=h[3],e=h[4],f=h[5],g=h[6],hh=h[7];
        for (int i = 0; i < 64; i++) {
            uint32_t S1 = rotr(e,6) ^ rotr(e,11) ^ rotr(e,25);
            uint32_t ch = (e & f) ^ (~e & g);
            uint32_t t1 = hh + S1 + ch + K[i] + w[i];
            uint32_t S0 = rotr(a,2) ^ rotr(a,13) ^ rotr(a,22);
            uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
            uint32_t t2 = S0 + maj;
            hh=g; g=f; f=e; e=d+t1; d=c; c=b; b=a; a=t1+t2;
        }
        h[0]+=a;h[1]+=b;h[2]+=c;h[3]+=d;h[4]+=e;h[5]+=f;h[6]+=g;h[7]+=hh;
    }
    std::string hex(const std::string& data) {
        std::vector<unsigned char> msg(data.begin(), data.end());
        uint64_t bits = msg.size() * 8;
        msg.push_back(0x80);
        while (msg.size() % 64 != 56) msg.push_back(0);
        for (int i = 7; i >= 0; i--) msg.push_back((unsigned char)(bits >> (i * 8)));
        for (size_t off = 0; off < msg.size(); off += 64) block(msg.data() + off);
        char buf[8];
        std::string out;
        for (int i = 0; i < 8; i++) { std::snprintf(buf, sizeof buf, "%08x", h[i]); out += buf; }
        return out;
    }
};

// ---------- project / loader ----------
static std::string find_project_root(const std::string& start_dir) {
    std::string d = abs_path(start_dir);
    while (true) {
        if (file_exists(joinp(d, "pyvor.toml"))) return d;
        std::string parent = fs::path(d).parent_path().string();
        if (parent == d || parent.empty()) return "";
        d = parent;
    }
}
struct Manifest {
    std::map<std::string,std::string> root;
    std::map<std::string,std::string> deps;
    bool exists = false;
};
static Manifest load_manifest(const std::string& root) {
    Manifest m;
    std::string path = joinp(root, "pyvor.toml");
    if (!file_exists(path)) return m;
    m.exists = true;
    std::string section = "root";
    for (auto& raw : split_lines(read_file_str(path))) {
        std::string line = trim_str(raw);
        if (line.empty() || line[0] == '#') continue;
        if (line.size() >= 2 && line.front() == '[' && line.back() == ']') { section = trim_str(line.substr(1, line.size() - 2)); continue; }
        auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string key = trim_str(line.substr(0, eq));
        std::string val = trim_str(line.substr(eq + 1));
        if (val.size() >= 2 && val.front() == '"' && val.back() == '"') val = val.substr(1, val.size() - 2);
        if (section == "dependencies") m.deps[key] = val;
        else if (section == "root") m.root[key] = val;
    }
    return m;
}
struct Resolved { std::string kind; std::string qual; std::string path; };
static Resolved resolve_module(const std::string& name, const std::string& importer_dir,
                               const std::string& entry_dir, const std::string& project_root, int line) {
    if (name.find('.') == std::string::npos && is_module(name)) return {"builtin", name, ""};
    auto parts = split_dotted(name);
    std::vector<std::string> roots;
    for (auto* r : {&importer_dir, &entry_dir, &project_root}) {
        if (!r->empty() && std::find(roots.begin(), roots.end(), *r) == roots.end()) roots.push_back(*r);
    }
    auto join_parts = [](const std::string& base, const std::vector<std::string>& ps) {
        fs::path p = base;
        for (auto& x : ps) p /= x;
        return p.string();
    };
    for (auto& r : roots) {
        std::vector<std::pair<std::string,std::vector<std::string>>> cands;
        cands.push_back({r, parts});
        { auto pp = parts; cands.push_back({joinp(r, ".pyvor/packages"), pp}); }
        { std::vector<std::string> rest = parts.size() == 1 ? parts : std::vector<std::string>(parts.begin() + 1, parts.end());
          cands.push_back({joinp(joinp(r, ".pyvor/packages"), parts[0]), rest}); }
        { std::vector<std::string> rest(parts.begin() + 1, parts.end());
          cands.push_back({joinp(joinp(joinp(r, ".pyvor/packages"), parts[0]), "src"), rest}); }
        { std::vector<std::string> rest(parts.begin() + 1, parts.end());
          cands.push_back({joinp(joinp(r, parts[0]), "src"), rest}); }
        for (auto& c : cands) {
            std::string cand = join_parts(c.first, c.second) + ".pv";
            if (file_exists(cand)) return {"user", name, abs_path(cand)};
        }
    }
    std::string where = entry_dir + (project_root.empty() ? "" : " and project " + project_root);
    throw PvError("unknown module '" + name + "' (searched " + where + ")", line);
}
struct Program {
    std::vector<FileInfo*> files;
    std::string entry_dir;
    std::string project_root;
    std::string entry_path;
};
static Program load_program(const std::string& entry_path) {
    Program prog;
    prog.entry_path = abs_path(entry_path);
    if (!file_exists(prog.entry_path)) throw PvError("cannot read file '" + entry_path + "'");
    prog.entry_dir = dir_of(prog.entry_path);
    prog.project_root = find_project_root(prog.entry_dir);
    std::map<std::string,std::string> by_qualified;
    std::map<std::string,std::string> seen;
    std::vector<std::pair<std::string,std::string>> queue = {{prog.entry_path, ""}};
    while (!queue.empty()) {
        auto front = queue.front();
        queue.erase(queue.begin());
        std::string path = front.first, prefix = front.second;
        std::string real = fs::weakly_canonical(fs::path(path)).string();
        if (seen.count(real)) continue;
        seen[real] = prefix;
        std::string src;
        try { src = read_file_str(path); } catch (...) { throw PvError("cannot read file '" + path + "'"); }
        if (src.empty() && !file_exists(path)) throw PvError("cannot read file '" + path + "'");
        auto stmts = parse_source_cpp(src);
        if (!prefix.empty()) {
            for (auto* s : stmts) {
                if (s->k != "funcdef" && s->k != "classdef" && s->k != "import" &&
                    s->k != "enumdef" && s->k != "traitdef" && s->k != "impldef" && s->k != "externdef")
                    throw PvError("module '" + prefix + "' may only contain imports, classes and functions", s->line);
            }
        }
        auto* fi = new FileInfo();
        fi->stmts = stmts; fi->prefix = prefix; fi->path = path;
        prog.files.push_back(fi);
        if (!prefix.empty()) by_qualified[prefix] = path;
        std::string importer_dir = dir_of(path);
        for (auto* s : stmts) {
            if (s->k != "import") continue;
            auto res = resolve_module(s->name, importer_dir, prog.entry_dir, prog.project_root, s->line);
            std::string alias = s->name2.empty() ? split_dotted(s->name).back() : s->name2;
            if (fi->aliases.count(alias)) throw PvError("duplicate import alias '" + alias + "'", s->line);
            if (res.kind == "builtin") {
                fi->aliases[alias] = {"builtin", res.qual};
            } else {
                fi->aliases[alias] = {"user", res.qual};
                bool queued = false;
                for (auto& q : queue) if (q.second == res.qual) queued = true;
                if (!by_qualified.count(res.qual) && !queued) queue.push_back({res.path, res.qual});
            }
        }
    }
    return prog;
}
static std::string compile_entry(const std::string& entry_path, bool test_mode = false, bool overflow_check = true, bool debug_mode = false) {
    auto prog = load_program(entry_path);
    std::string cache_path;
    try {
        std::string buf = "pyvor-src-v13-simd";
        buf += test_mode ? "test" : "prog";
        buf += overflow_check ? "check" : "wrap";
        buf += debug_mode ? "debug" : "nodebug";
        for (auto* f : prog.files) {
            buf += f->path;
            buf += '\0';
            buf += read_file_str(f->path);
            buf += '\0';
        }
        std::string cache_dir = pyvor_cache_dir();
        cache_path = cache_dir + "/src_" + Sha256().hex(buf) + ".c";
        if (file_exists(cache_path)) return read_file_str(cache_path);
    } catch (...) {
        cache_path.clear();
    }
    Checker checker;
    auto* entry_file = prog.files[0];
    checker.check_program(entry_file->stmts, prog.files);
    Gen gen(entry_file->stmts, &checker, prog.files, test_mode, overflow_check, debug_mode);
    std::string code = gen.generate();
    if (!cache_path.empty()) {
        try {
            std::error_code ec;
            fs::create_directories(dir_of(cache_path), ec);
            std::string tmp = cache_path + ".tmp" + std::to_string((long long)getpid());
            write_file_str(tmp, code);
            fs::rename(tmp, cache_path, ec);
        } catch (...) {}
    }
    return code;
}
static Checker check_entry(const std::string& entry_path) {
    auto prog = load_program(entry_path);
    Checker checker;
    checker.check_program(prog.files[0]->stmts, prog.files);
    return checker;
}

// ---------- build backends ----------
static std::string pyvor_tmpdir() {
    const char* env = std::getenv("PYVOR_TMPDIR");
    if (env && *env) {
        std::error_code ec;
        fs::create_directories(env, ec);
        return env;
    }
    return fs::temp_directory_path().string();
}
static std::string pyvor_cache_dir() {
    const char* env = std::getenv("PYVOR_CACHE_DIR");
    if (env && *env) {
        std::error_code ec;
        fs::create_directories(env, ec);
        return env;
    }
    const char* xdg = std::getenv("XDG_CACHE_HOME");
    if (xdg && *xdg) {
        std::string p = (fs::path(xdg) / "pyvor").string();
        std::error_code ec; fs::create_directories(p, ec);
        return p;
    }
#ifdef _WIN32
    const char* local = std::getenv("LOCALAPPDATA");
    if (local && *local) {
        std::string p = (fs::path(local) / "pyvor" / "cache").string();
        std::error_code ec; fs::create_directories(p, ec);
        return p;
    }
#endif
    std::string p = (fs::path(pyvor_tmpdir()) / "pyvor-cache").string();
    std::error_code ec; fs::create_directories(p, ec);
    return p;
}
static std::string _find_cc() {
    const char* env = std::getenv("CC");
    if (env && *env) return env;
    for (auto cand : {"cc", "gcc", "clang"}) {
        std::string f = which_program(cand);
        if (!f.empty()) return f;
    }
    throw PvError("no C compiler found: install gcc or clang and put it on PATH (Windows/MinGW provides 'gcc', not 'cc'), or set CC to a compiler path");
}
static std::vector<std::string> _extra_link_libs() {
#ifdef _WIN32
    return {"-lws2_32", "-lpthread"};
#else
    return {"-lpthread"};
#endif
}
static bool g_use_cache = true;
static void build_c(const std::string& c_code, const std::string& out_path, const std::string& opt = "2",
                    bool march_native = false, bool overflow_check = true) {
    std::string cc = _find_cc();
    std::string cache_dir = pyvor_cache_dir();
    std::string cache_exe;
    if (g_use_cache) {
        Sha256 sha;
        std::string keysrc = cc + opt + (march_native ? "march" : "generic") + (overflow_check ? "check" : "wrap") + std::string("\0v2\0") + c_code;
        cache_exe = cache_dir + "/" + sha.hex(keysrc);
#ifdef _WIN32
        cache_exe += ".exe";
#endif
        std::error_code ec;
        if (fs::is_regular_file(cache_exe, ec)) {
            fs::copy_file(cache_exe, out_path, fs::copy_options::overwrite_existing, ec);
            if (!ec) {
                try { fs::permissions(out_path, fs::perms::owner_all | fs::perms::group_read | fs::perms::others_read, fs::perm_options::replace, ec); } catch (...) {}
                return;
            }
        }
    }
    std::string tmpdir = pyvor_tmpdir();
    std::string c_path = tmpdir + "/pyvor_gen_" + std::to_string((long long)getpid()) + ".c";
    write_file_str(c_path, c_code);
    std::string cmd = shell_quote(cc) + " -O" + opt + (overflow_check ? "" : " -fwrapv") + " -std=gnu11 -Wno-incompatible-pointer-types";
    if (march_native) cmd += " -march=native";
    cmd += " -o " + shell_quote(out_path) + " " + shell_quote(c_path) + " -lm";
    for (auto& l : _extra_link_libs()) cmd += " " + l;
    std::string output;
    int rc = run_cmd_capture(cmd, output);
    std::error_code ec;
    fs::remove(c_path, ec);
    if (rc != 0) throw PvError("C compilation failed:\n" + trim_str(output));
    if (g_use_cache && !cache_exe.empty()) {
        std::error_code ec2;
        fs::create_directories(cache_dir, ec2);
        fs::copy_file(out_path, cache_exe, fs::copy_options::overwrite_existing, ec2);
    }
}
static std::string _require_clang() {
    std::string c = which_program("clang");
    if (c.empty()) throw PvError("LLVM backend needs clang installed (apt install clang, or use --target native)");
    return c;
}
static std::string gen_llvm_ir(const std::string& srcfile, const std::string& opt = "2", bool march_native = false, bool overflow_check = true) {
    std::string clang = _require_clang();
    std::string c_code = compile_entry(srcfile, false, overflow_check);
    std::string tmpdir = fs::temp_directory_path().string();
    std::string c_path = tmpdir + "/pyvor_gen_" + std::to_string((long long)getpid()) + ".c";
    std::string ll_path = tmpdir + "/pyvor_gen_" + std::to_string((long long)getpid()) + ".ll";
    write_file_str(c_path, c_code);
    std::string cmd = shell_quote(clang) + " -S -emit-llvm -O" + opt + (overflow_check ? "" : " -fwrapv") + " -std=gnu11 -Wno-incompatible-pointer-types";
    if (march_native) cmd += " -march=native";
    cmd += " -o " + shell_quote(ll_path) + " " + shell_quote(c_path);
    std::string output;
    int rc = run_cmd_capture(cmd, output);
    std::error_code ec; fs::remove(c_path, ec);
    if (rc != 0) throw PvError("LLVM IR emission failed:\n" + trim_str(output));
    std::string ir = read_file_str(ll_path);
    fs::remove(ll_path, ec);
    return ir;
}
static std::string build_llvm_native(const std::string& srcfile, const std::string& out_path, const std::string& opt = "2",
                                     bool march_native = false, bool overflow_check = true) {
    std::string clang = _require_clang();
    std::string ir = gen_llvm_ir(srcfile, opt, march_native, overflow_check);
    std::string tmpdir = fs::temp_directory_path().string();
    std::string ll_path = tmpdir + "/pyvor_gen_" + std::to_string((long long)getpid()) + ".ll";
    write_file_str(ll_path, ir);
    std::string cmd = shell_quote(clang) + " -O" + opt;
    if (march_native) cmd += " -march=native";
    cmd += " -o " + shell_quote(out_path) + " " + shell_quote(ll_path) + " -lm";
    for (auto& l : _extra_link_libs()) cmd += " " + l;
    std::string output;
    int rc = run_cmd_capture(cmd, output);
    std::error_code ec; fs::remove(ll_path, ec);
    if (rc != 0) throw PvError("LLVM native build failed:\n" + trim_str(output));
    return out_path;
}

// ---------- fmt ----------
static std::string fmt_ann(Ann* ann) {
    if (!ann) return "";
    if (ann->kind == "list") return "list[" + fmt_ann(ann->a) + "]";
    if (ann->kind == "dict") return "dict[" + fmt_ann(ann->a) + ", " + fmt_ann(ann->b) + "]";
    if (ann->kind == "result") return "Result[" + fmt_ann(ann->a) + ", " + fmt_ann(ann->b) + "]";
    if (ann->kind == "task") return "Task[" + fmt_ann(ann->a) + "]";
    if (ann->kind == "generic") {
        std::string s = join_strs(ann->parts, ".") + "[";
        for (size_t i = 0; i < ann->args.size(); i++) { if (i) s += ", "; s += fmt_ann(ann->args[i]); }
        return s + "]";
    }
    if (ann->kind == "qclass") return join_strs(ann->parts, ".");
    if (ann->kind == "class") return ann->parts.empty() ? std::string("") : ann->parts[0];
    return ann->kind;
}
static std::string fmt_str_lit(const std::string& s) {
    std::string out = "\"";
    for (unsigned char ch : s) {
        if (ch == '"') out += "\\\"";
        else if (ch == '\\') out += "\\\\";
        else if (ch == '\n') out += "\\n";
        else if (ch == '\t') out += "\\t";
        else if (ch == '\r') out += "\\r";
        else out += (char)ch;
    }
    out += "\"";
    return out;
}
static std::string fmt_float_lit(double v) {
    if (std::isinf(v)) return v > 0 ? "1e999" : "-1e999";
    if (std::isnan(v)) return "1e999";
    for (int prec : {15, 16, 17}) {
        char buf[64];
        std::snprintf(buf, sizeof buf, "%.*g", prec, v);
        if (std::strtod(buf, nullptr) == v) {
            std::string r = buf;
            if (r.find('e') == std::string::npos && r.find('E') == std::string::npos && r.find('.') == std::string::npos) r += ".0";
            return r;
        }
    }
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.17g", v);
    std::string r = buf;
    if (r.find('.') == std::string::npos && r.find('e') == std::string::npos) r += ".0";
    return r;
}
static int fmt_prec(const std::string& op) {
    if (op == "or") return 1;
    if (op == "and") return 2;
    if (op == "+" || op == "-") return 5;
    if (op == "*" || op == "/" || op == "//" || op == "%") return 6;
    return 4;
}
static std::string fmt_expr(Node* e, int min_prec = 0);
static std::string fmt_expr(Node* e, int min_prec) {
    std::string k = e->k;
    if (k == "int") return std::to_string(e->iv);
    if (k == "float") return fmt_float_lit(e->fv);
    if (k == "bool") return e->bv ? "True" : "False";
    if (k == "str") return fmt_str_lit(e->name);
    if (k == "name") return e->name;
    if (k == "fstr") {
        std::string s = "f\"";
        for (auto* c : e->child) {
            if (c->k == "strlit") {
                std::string lit = fmt_str_lit(c->name);
                s += lit.substr(1, lit.size() - 2);
            } else {
                s += "{" + fmt_expr(c) + "}";
            }
        }
        return s + "\"";
    }
    if (k == "list") {
        std::string s = "[";
        for (size_t i = 0; i < e->child.size(); i++) { if (i) s += ", "; s += fmt_expr(e->child[i]); }
        return s + "]";
    }
    if (k == "dictlit") {
        std::string s = "{";
        for (size_t i = 0; i < e->pairs.size(); i++) { if (i) s += ", "; s += fmt_expr(e->pairs[i].first) + ": " + fmt_expr(e->pairs[i].second); }
        return s + "}";
    }
    if (k == "compr") {
        std::string s = "[" + fmt_expr(e->f["expr"]) + " for " + e->name + " in " + fmt_expr(e->f["it"]);
        if (e->f.count("cond")) s += " if " + fmt_expr(e->f["cond"]);
        return s + "]";
    }
    if (k == "index") return fmt_expr(e->f["obj"], 8) + "[" + fmt_expr(e->f["idx"]) + "]";
    if (k == "slice") {
        auto bound = [&](const char* pn) -> std::string {
            auto it = e->f.find(pn);
            return it != e->f.end() ? fmt_expr(it->second) : std::string("");
        };
        std::string s = fmt_expr(e->f["obj"], 8) + "[" + bound("start") + ":" + bound("stop");
        if (e->f.count("step")) s += ":" + bound("step");
        return s + "]";
    }
    if (k == "attr") return fmt_expr(e->f["obj"], 8) + "." + e->name;
    if (k == "call") {
        std::string s = fmt_expr(e->f["fn"], 8) + "(";
        for (size_t i = 0; i < e->child.size(); i++) { if (i) s += ", "; s += fmt_expr(e->child[i]); }
        return s + ")";
    }
    if (k == "method") {
        std::string s = fmt_expr(e->f["obj"], 8) + "." + e->name + "(";
        for (size_t i = 0; i < e->child.size(); i++) { if (i) s += ", "; s += fmt_expr(e->child[i]); }
        return s + ")";
    }
    if (k == "await") return "await " + fmt_expr(e->f["e"], 8);
    if (k == "tryop") return fmt_expr(e->f["e"], 8) + "?";
    if (k == "unary") {
        if (e->op == "not") {
            std::string s = "not " + fmt_expr(e->f["e"], 3);
            return min_prec > 3 ? "(" + s + ")" : s;
        }
        std::string s = "-" + fmt_expr(e->f["e"], 7);
        return min_prec > 7 ? "(" + s + ")" : s;
    }
    if (k == "binop") {
        int p = fmt_prec(e->op);
        std::string s = fmt_expr(e->f["l"], p) + " " + e->op + " " + fmt_expr(e->f["r"], p + 1);
        return p < min_prec ? "(" + s + ")" : s;
    }
    throw PvError("fmt: unsupported expression '" + k + "'", e->line);
}
static std::string fmt_pattern(Node* p) {
    if (p->k == "wild") return "_";
    std::string s = join_strs(p->strs, ".");
    if (!p->strs2.empty()) s += "(" + join_strs(p->strs2, ", ") + ")";
    return s;
}
static std::string fmt_params(const std::vector<Param>& params) {
    std::string s;
    for (size_t i = 0; i < params.size(); i++) {
        if (i) s += ", ";
        s += params[i].name;
        if (params[i].ann) s += ": " + fmt_ann(params[i].ann);
    }
    return s;
}
static std::vector<std::string> fmt_stmt(Node* s, const std::string& ind);
static std::vector<std::string> fmt_suite(const std::vector<Node*>& body, const std::string& ind) {
    if (body.empty()) return {ind + "pass"};
    std::vector<std::string> lines;
    for (auto* st : body) {
        auto ls = fmt_stmt(st, ind);
        lines.insert(lines.end(), ls.begin(), ls.end());
    }
    return lines;
}
static std::vector<std::string> fmt_funcdef(Node* s, const std::string& ind, const std::string& prefix) {
    std::string head = ind + prefix + "def " + s->name;
    if (!s->strs.empty()) head += "<" + join_strs(s->strs, ", ") + ">";
    head += "(" + fmt_params(s->params) + ")";
    if (s->retann) head += " -> " + fmt_ann(s->retann);
    if (!s->needs.empty()) head += " needs { " + join_strs(s->needs, ", ") + " }";
    head += ":";
    std::vector<std::string> lines = {head};
    auto body = fmt_suite(s->child, ind + "    ");
    lines.insert(lines.end(), body.begin(), body.end());
    return lines;
}
static std::vector<std::string> fmt_stmt(Node* s, const std::string& ind) {
    std::string k = s->k;
    if (k == "import") {
        std::string line = ind + "import " + s->name;
        if (!s->name2.empty()) line += " as " + s->name2;
        return {line};
    }
    if (k == "annassign") {
        std::string line = ind + s->name + ": " + fmt_ann(s->ann);
        if (s->has_expr) line += " = " + fmt_expr(s->f["expr"]);
        return {line};
    }
    if (k == "assign") return {ind + s->name + " = " + fmt_expr(s->f["expr"])};
    if (k == "augassign") {
        std::string tgt = s->f.count("target") ? fmt_expr(s->f["target"]) : s->name;
        return {ind + tgt + " " + s->op + "= " + fmt_expr(s->f["expr"])};
    }
    if (k == "attrassign") return {ind + fmt_expr(s->f["obj"]) + "." + s->name + " = " + fmt_expr(s->f["expr"])};
    if (k == "indexassign") return {ind + fmt_expr(s->f["obj"]) + "[" + fmt_expr(s->f["idx"]) + "] = " + fmt_expr(s->f["expr"])};
    if (k == "exprstmt") return {ind + fmt_expr(s->f["expr"])};
    if (k == "if") {
        std::vector<std::string> lines;
        for (size_t i = 0; i < s->pairs.size(); i++) {
            lines.push_back(ind + (i == 0 ? "if " : "elif ") + fmt_expr(s->pairs[i].first) + ":");
            auto body = fmt_suite(s->pairs[i].second->child, ind + "    ");
            lines.insert(lines.end(), body.begin(), body.end());
        }
        if (!s->child2.empty()) {
            lines.push_back(ind + "else:");
            auto body = fmt_suite(s->child2[0]->child, ind + "    ");
            lines.insert(lines.end(), body.begin(), body.end());
        }
        return lines;
    }
    if (k == "while") {
        std::vector<std::string> lines = {ind + "while " + fmt_expr(s->f["cond"]) + ":"};
        auto body = fmt_suite(s->child, ind + "    ");
        lines.insert(lines.end(), body.begin(), body.end());
        return lines;
    }
    if (k == "for") {
        std::vector<std::string> lines = {ind + "for " + s->name + " in " + fmt_expr(s->f["it"]) + ":"};
        auto body = fmt_suite(s->child, ind + "    ");
        lines.insert(lines.end(), body.begin(), body.end());
        return lines;
    }
    if (k == "scope") {
        std::vector<std::string> lines = {ind + "scope:"};
        auto body = fmt_suite(s->child, ind + "    ");
        lines.insert(lines.end(), body.begin(), body.end());
        return lines;
    }
    if (k == "try") {
        std::vector<std::string> lines = {ind + "try:"};
        auto body = fmt_suite(s->child, ind + "    ");
        lines.insert(lines.end(), body.begin(), body.end());
        for (auto* h : s->child2) {
            std::string head = ind + "except";
            if (!h->name.empty()) head += " " + h->name;
            if (!h->name2.empty()) head += " as " + h->name2;
            lines.push_back(head + ":");
            auto hb = fmt_suite(h->child, ind + "    ");
            lines.insert(lines.end(), hb.begin(), hb.end());
        }
        return lines;
    }
    if (k == "match") {
        std::vector<std::string> lines = {ind + "match " + fmt_expr(s->f["expr"]) + ":"};
        for (auto& pr : s->pairs) {
            lines.push_back(ind + "    case " + fmt_pattern(pr.first) + ":");
            auto body = fmt_suite(pr.second->child, ind + "        ");
            lines.insert(lines.end(), body.begin(), body.end());
        }
        return lines;
    }
    if (k == "return") {
        if (!s->has_expr) return {ind + "return"};
        return {ind + "return " + fmt_expr(s->f["expr"])};
    }
    if (k == "break" || k == "continue" || k == "pass") return {ind + k};
    if (k == "funcdef") return fmt_funcdef(s, ind, s->is_async ? "async " : "");
    if (k == "externdef") {
        std::string head = ind + "extern fn " + s->name + "(" + fmt_params(s->params) + ")";
        if (s->retann) head += " -> " + fmt_ann(s->retann);
        if (!s->name2.empty() && s->name2 != s->name) head += " = " + fmt_str_lit(s->name2);
        return {head};
    }
    if (k == "classdef") {
        std::string head = ind + "class " + s->name;
        if (!s->strs.empty()) head += "<" + join_strs(s->strs, ", ") + ">";
        if (!s->name2.empty()) {
            head += "(" + s->name2;
            if (!s->targs.empty()) {
                head += "[";
                for (size_t i = 0; i < s->targs.size(); i++) { if (i) head += ", "; head += fmt_ann(s->targs[i]); }
                head += "]";
            }
            head += ")";
        }
        head += ":";
        std::vector<std::string> lines = {head};
        for (auto* item : s->child) {
            auto ls = fmt_stmt(item, ind + "    ");
            lines.insert(lines.end(), ls.begin(), ls.end());
        }
        return lines;
    }
    if (k == "enumdef") {
        std::vector<std::string> lines = {ind + "enum " + s->name + ":"};
        for (auto* v : s->child) {
            if (v->fields.empty()) {
                lines.push_back(ind + "    " + v->name);
            } else {
                lines.push_back(ind + "    " + v->name + ":");
                for (auto& fl : v->fields)
                    lines.push_back(ind + "        " + std::get<0>(fl) + ": " + fmt_ann(std::get<1>(fl)));
            }
        }
        return lines;
    }
    if (k == "traitdef") {
        std::vector<std::string> lines = {ind + "trait " + s->name + ":"};
        for (auto* m : s->child) {
            std::string head = ind + "    def " + m->name;
            if (!m->strs.empty()) head += "<" + join_strs(m->strs, ", ") + ">";
            head += "(" + fmt_params(m->params) + ")";
            if (m->retann) head += " -> " + fmt_ann(m->retann);
            lines.push_back(head);
        }
        return lines;
    }
    if (k == "impldef") {
        std::vector<std::string> lines = {ind + "impl " + s->name + " for " + s->name2 + ":"};
        for (auto* m : s->child) {
            auto ls = fmt_stmt(m, ind + "    ");
            lines.insert(lines.end(), ls.begin(), ls.end());
        }
        return lines;
    }
    throw PvError("fmt: unsupported statement '" + k + "'", s->line);
}
static std::string format_source(const std::string& src) {
    auto stmts = parse_source_cpp(src);
    std::vector<std::string> out;
    bool prev_def = false;
    static const std::set<std::string> DEF_KINDS = {"funcdef", "classdef", "enumdef", "traitdef", "impldef", "externdef"};
    for (auto* s : stmts) {
        auto block = fmt_stmt(s, "");
        bool is_def = DEF_KINDS.count(s->k) > 0;
        if (!out.empty() && (prev_def || is_def)) out.push_back("");
        out.insert(out.end(), block.begin(), block.end());
        prev_def = is_def;
    }
    while (!out.empty() && out.back().empty()) out.pop_back();
    if (out.empty()) return "";
    return join_strs(out, "\n") + "\n";
}
static int cmd_fmt(const std::vector<std::string>& args) {
    bool check_only = std::find(args.begin(), args.end(), "--check") != args.end();
    std::vector<std::string> files;
    for (auto& a : args) if (a != "--check") files.push_back(a);
    if (files.empty()) throw PvError("usage: pyvor fmt [--check] FILE.pv ...");
    std::vector<std::string> targets;
    for (auto& path : files) {
        if (dir_exists(path)) {
            for (auto& ent : fs::recursive_directory_iterator(path)) {
                if (ent.is_regular_file() && ent.path().extension() == ".pv") targets.push_back(ent.path().string());
            }
        } else if (file_exists(path)) targets.push_back(path);
        else throw PvError("no such file '" + path + "'");
    }
    std::sort(targets.begin(), targets.end());
    targets.erase(std::unique(targets.begin(), targets.end()), targets.end());
    int changed = 0;
    for (auto& path : targets) {
        std::string src = read_file_str(path);
        std::string formatted = format_source(src);
        if (formatted != src) {
            changed++;
            if (check_only) std::printf("%s: would reformat\n", path.c_str());
            else { write_file_str(path, formatted); std::printf("formatted %s\n", path.c_str()); }
        }
    }
    if (check_only && changed) { std::printf("%d file(s) need formatting\n", changed); return 1; }
    return 0;
}

// ---------- LSP ----------
static std::vector<std::map<std::string, std::string>> lsp_diagnostics(const std::string& text) {
    std::vector<std::map<std::string,std::string>> diags;
    Checker checker;
    try {
        auto stmts = parse_source_cpp(text);
        checker.check_program(stmts, {});
    } catch (PvError& err) {
        std::vector<std::pair<int,std::string>> pairs = checker.errors.empty()
            ? std::vector<std::pair<int,std::string>>{{err.line ? err.line : 1, err.msg}}
            : checker.errors;
        for (auto& pr : pairs) diags.push_back({{"line", std::to_string(std::max(pr.first - 1, 0))}, {"message", pr.second}});
    }
    return diags;
}
static std::string json_find_string(const std::string& s, const std::string& key) {
    std::string needle = "\"" + key + "\"";
    auto idx = s.find(needle);
    if (idx == std::string::npos) return "";
    auto colon = s.find(':', idx + needle.size());
    if (colon == std::string::npos) return "";
    size_t i = colon + 1;
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t')) i++;
    if (i >= s.size() || s[i] != '"') return "";
    i++;
    std::string out;
    while (i < s.size() && s[i] != '"') {
        if (s[i] == '\\' && i + 1 < s.size()) {
            char esc = s[i + 1];
            i += 2;
            switch (esc) {
                case 'n': out += '\n'; break;
                case 't': out += '\t'; break;
                case 'r': out += '\r'; break;
                case 'b': out += '\b'; break;
                case 'f': out += '\f'; break;
                case 'u': {
                    if (i + 4 <= s.size()) {
                        unsigned int cp = 0;
                        for (int kk = 0; kk < 4; kk++) {
                            char h = s[i + kk];
                            cp <<= 4;
                            cp += (h >= '0' && h <= '9') ? (unsigned int)(h - '0') : (h >= 'a' && h <= 'f') ? (unsigned int)(h - 'a' + 10) : (h >= 'A' && h <= 'F') ? (unsigned int)(h - 'A' + 10) : 0;
                        }
                        i += 4;
                        if (cp < 0x80) out += (char)cp;
                        else if (cp < 0x800) { out += (char)(0xC0 | (cp >> 6)); out += (char)(0x80 | (cp & 0x3F)); }
                        else { out += (char)(0xE0 | (cp >> 12)); out += (char)(0x80 | ((cp >> 6) & 0x3F)); out += (char)(0x80 | (cp & 0x3F)); }
                    }
                    break;
                }
                default: out += esc; break;
            }
        } else {
            out += s[i];
            i++;
        }
    }
    return out;
}
static const std::vector<std::string> LSP_KEYWORDS = {"def","return","if","elif","else","while","for","in","break","continue","pass","and","or","not","import","class","needs","enum","trait","impl","extern","match","case","as","try","except"};
static std::map<std::string, std::string> lsp_builtins_map() {
    return {
        {"print", "```pyvor\nprint(...)\n```\n\nWrites values separated by spaces, then a newline."},
        {"len", "```pyvor\nlen(x) -> int\n```\n\nLength of a str, list, or dict."},
        {"int", "```pyvor\nint(x) -> int\n```\n\nConvert a str/float/bool to int."},
        {"float", "```pyvor\nfloat(x) -> float\n```\n\nConvert a str/int to float."},
        {"bool", "```pyvor\nbool(x) -> bool\n```\n\nTruthiness of a value (nonempty containers, nonzero numbers, Ok results)."},
        {"str", "```pyvor\nstr(x) -> str\n```\n\nText representation of a value."},
        {"input", "```pyvor\ninput(prompt?) -> str\n```\n\nRead one line from stdin (prompt printed first if given)."},
        {"range", "```pyvor\nrange(stop) / range(start, stop[, step])\n```\n\nInteger ranges, mainly in for loops."},
        {"flush", "```pyvor\nflush()\n```\n\nFlush stdout."},
        {"abs", "```pyvor\nabs(x) -> int | float\n```\n\nAbsolute value."},
        {"assert", "```pyvor\nassert(cond[, message])\n```\n\nAbort with message when cond is false (catchable as Assert)."},
        {"assert_eq", "```pyvor\nassert_eq(a, b)\n```\n\nAbort unless a == b."},
        {"assert_ne", "```pyvor\nassert_ne(a, b)\n```\n\nAbort unless a != b."},
        {"Ok", "```pyvor\nOk(value) -> Result[T, E]\n```\n\nSuccess case of Result[T, E]."},
        {"Err", "```pyvor\nErr(error) -> Result[T, E]\n```\n\nFailure case of Result[T, E]."},
    };
}
static std::map<std::string, std::vector<std::string>> lsp_module_funcs_map() {
    return {
        {"math", {"sqrt","sin","cos","tan","exp","log","pow","floor","ceil","abs","min","max","sum_ints","sum_floats","mean_floats","min_ints","max_ints","min_floats","max_floats"}},
        {"random", {"seed","randint","randbelow","randfloat"}},
        {"time", {"now","clock","sleep"}},
        {"os", {"getenv","setenv","cwd","system","exit","args"}},
        {"fs", {"read_text","write_text","exists"}},
        {"json", {"encode_str","encode_int","encode_float","encode_bool","encode_str_list"}},
        {"base64", {"encode","decode"}},
        {"text", {"repeat","reverse","contains","starts_with","ends_with","count","builder","push","build","size"}},
        {"sort", {"sort_ints","sort_floats","sort_strs","sort_bools"}},
        {"search", {"binary_ints","binary_floats","contains_int","contains_str","index_of_int","index_of_str"}},
        {"bits", {"band","bor","bxor","shl","shr","bnot","popcount"}},
        {"hash", {"fnv1a"}},
        {"log", {"info","warn","error"}},
        {"http", {"get","status"}},
        {"net", {"listen","accept","read","write","close"}},
        {"thread", {"spawn","join","done"}},
    };
}
static std::vector<std::string> lsp_generic_methods() {
    return {"append","pop","insert","remove","index","count","reserve","get","contains","keys","values","set","upper","lower","strip","replace","split","join","is_ok","is_err","ok","err","unwrap_or"};
}
static std::vector<std::string> lsp_split_lines(const std::string& text) {
    std::vector<std::string> lines;
    std::string cur;
    for (char c : text) {
        if (c == '\n') { lines.push_back(cur); cur.clear(); }
        else cur += c;
    }
    lines.push_back(cur);
    return lines;
}
static std::string lsp_word_at(const std::string& text, int line_no, int ch, std::string& before) {
    auto lines = lsp_split_lines(text);
    before = "";
    if (line_no < 0 || line_no >= (int)lines.size()) return "";
    std::string s = lines[line_no];
    if (ch < 0) ch = 0;
    if (ch > (int)s.size()) ch = (int)s.size();
    before = s.substr(0, (size_t)ch);
    int a = ch;
    while (a > 0 && (std::isalnum((unsigned char)s[a - 1]) || s[a - 1] == '_')) a--;
    int b = ch;
    while (b < (int)s.size() && (std::isalnum((unsigned char)s[b]) || s[b] == '_')) b++;
    return s.substr((size_t)a, (size_t)(b - a));
}
static std::vector<std::tuple<std::string, std::string, std::string>> lsp_user_defs(const std::string& text) {
    std::vector<std::tuple<std::string, std::string, std::string>> out;
    static const std::vector<std::pair<std::string, std::string>> PREFIXES = {{"def ", "def"}, {"class ", "class"}, {"enum ", "enum"}, {"trait ", "trait"}, {"extern fn ", "def"}};
    for (auto& raw : lsp_split_lines(text)) {
        size_t start = raw.find_first_not_of(" \t");
        if (start == std::string::npos) continue;
        std::string t = raw.substr(start);
        for (auto& pr : PREFIXES) {
            if (t.rfind(pr.first, 0) == 0) {
                std::string rest = t.substr(pr.first.size());
                size_t i = 0;
                while (i < rest.size() && rest[i] == ' ') i++;
                size_t j = i;
                while (j < rest.size() && (std::isalnum((unsigned char)rest[j]) || rest[j] == '_')) j++;
                if (j > i) out.push_back({rest.substr(i, j - i), pr.second, trim_str(t).substr(0, 160)});
                break;
            }
        }
    }
    return out;
}
static std::string lsp_hover_json(const std::string& text, int line_no, int ch) {
    std::string before;
    std::string word = lsp_word_at(text, line_no, ch, before);
    if (word.empty()) return "null";
    for (auto& d : lsp_user_defs(text)) {
        if (std::get<0>(d) == word)
            return "{\"contents\":{\"kind\":\"markdown\",\"value\":\"" + json_escape("```pyvor\n" + std::get<2>(d) + "\n```") + "\"}}";
    }
    auto builtins = lsp_builtins_map();
    auto bit = builtins.find(word);
    if (bit != builtins.end())
        return "{\"contents\":{\"kind\":\"markdown\",\"value\":\"" + json_escape(bit->second) + "\"}}";
    for (auto& m : MODULES)
        if (m == word)
            return "{\"contents\":{\"kind\":\"markdown\",\"value\":\"" + json_escape("Pyvor built-in module `" + word + "`. Import with `import " + word + "`.") + "\"}}";
    for (auto& kw : LSP_KEYWORDS)
        if (kw == word)
            return "{\"contents\":{\"kind\":\"markdown\",\"value\":\"" + json_escape("Pyvor keyword `" + word + "`.") + "\"}}";
    return "null";
}
static std::string lsp_completion_json(const std::string& text, int line_no, int ch) {
    std::string before;
    lsp_word_at(text, line_no, ch, before);
    std::string out = "[";
    bool first = true;
    auto add = [&](const std::string& label, int kind, const std::string& detail) {
        if (!first) out += ",";
        first = false;
        out += "{\"label\":\"" + json_escape(label) + "\",\"kind\":" + std::to_string(kind) + ",\"detail\":\"" + json_escape(detail) + "\"}";
    };
    std::string recv;
    {
        int i = (int)before.size() - 1;
        while (i >= 0 && (std::isalnum((unsigned char)before[i]) || before[i] == '_')) i--;
        if (i >= 0 && before[i] == '.') {
            int j = i - 1;
            while (j >= 0 && (std::isalnum((unsigned char)before[j]) || before[j] == '_')) j--;
            if (j < i - 1) recv = before.substr((size_t)j + 1, (size_t)(i - j - 1));
        }
    }
    if (!recv.empty()) {
        auto mf = lsp_module_funcs_map();
        auto it = mf.find(recv);
        if (it != mf.end()) {
            for (auto& f : it->second) add(f, 3, recv + "." + f);
        } else {
            for (auto& f : lsp_generic_methods()) add(f, 2, "method");
        }
        out += "]";
        return out;
    }
    for (auto& kw : LSP_KEYWORDS) add(kw, 14, "keyword");
    for (auto& kv : lsp_builtins_map()) add(kv.first, 3, "built-in");
    for (auto& m : MODULES) add(m, 9, "built-in module");
    for (auto& d : lsp_user_defs(text)) add(std::get<0>(d), std::get<1>(d) == "def" ? 3 : 7, std::get<2>(d));
    out += "]";
    return out;
}

static int cmd_lsp(const std::vector<std::string>& args) {
    (void)args;
    bool shutdown_seen = false;
    std::map<std::string, std::string> docs;
    auto send = [](const std::string& body) {
        std::string header = "Content-Length: " + std::to_string(body.size()) + "\r\n\r\n";
        fwrite(header.data(), 1, header.size(), stdout);
        fwrite(body.data(), 1, body.size(), stdout);
        fflush(stdout);
    };
    std::string pending;
    auto read_exact = [&](size_t n) -> std::string {
        std::string data;
        char buf[8192];
        while (data.size() < n) {
            size_t want = std::min(sizeof buf, n - data.size());
            size_t got = fread(buf, 1, want, stdin);
            if (got == 0) break;
            data.append(buf, got);
        }
        return data;
    };
    while (true) {
        // read headers line by line via std::getline on stdin (binary)
        std::map<std::string,std::string> headers;
        std::string line;
        bool any = false;
        while (std::getline(std::cin, line)) {
            any = true;
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty()) break;
            auto colon = line.find(':');
            if (colon != std::string::npos) {
                std::string k = trim_str(line.substr(0, colon));
                std::transform(k.begin(), k.end(), k.begin(), ::tolower);
                headers[k] = trim_str(line.substr(colon + 1));
            }
        }
        if (!any) break;
        int length = 0;
        try { length = std::stoi(headers["content-length"]); } catch (...) { length = 0; }
        if (length <= 0) continue;
        std::string body = read_exact((size_t)length);
        if ((int)body.size() < length) break;
        std::string method = json_find_string(body, "method");
        // id raw token
        std::string id_raw = "null";
        {
            auto idx = body.find("\"id\"");
            if (idx != std::string::npos) {
                auto colon = body.find(':', idx + 4);
                if (colon != std::string::npos) {
                    size_t i = colon + 1;
                    while (i < body.size() && (body[i] == ' ' || body[i] == '\t')) i++;
                    size_t start = i;
                    if (i < body.size() && body[i] == '"') {
                        i++;
                        while (i < body.size() && body[i] != '"') { if (body[i] == '\\' && i + 1 < body.size()) i++; i++; }
                        if (i < body.size()) i++;
                    } else {
                        while (i < body.size() && body[i] != ',' && body[i] != '}') i++;
                    }
                    id_raw = trim_str(body.substr(start, i - start));
                }
            }
        }
        bool has_id = body.find("\"id\"") != std::string::npos;
        if (method == "exit") break;
        if (method == "shutdown") {
            shutdown_seen = true;
            if (has_id) send("{\"jsonrpc\":\"2.0\",\"id\":" + id_raw + ",\"result\":null}");
            continue;
        }
        if (method == "initialize") {
            if (has_id) send("{\"jsonrpc\":\"2.0\",\"id\":" + id_raw + ",\"result\":{\"capabilities\":{\"textDocumentSync\":1,\"hoverProvider\":true,\"completionProvider\":{\"triggerCharacters\":[\".\"]}},\"serverInfo\":{\"name\":\"pyvor-lsp\",\"version\":\"" + std::string(VERSION_STR) + "\"}}}");
            continue;
        }
        if (method == "textDocument/didOpen" || method == "textDocument/didChange") {
            std::string uri = json_find_string(body, "uri");
            std::string text;
            if (method == "textDocument/didOpen") {
                text = json_find_string(body, "text");
            } else {
                // last "text":"..." occurrence: approximate by scanning all and taking last via find from end
                auto pos = body.rfind("\"text\"");
                if (pos != std::string::npos) {
                    std::string sub = body.substr(pos);
                    text = json_find_string(sub, "text");
                }
            }
            docs[uri] = text;
            auto diags = lsp_diagnostics(text);
            std::string dstr = "[";
            for (size_t i = 0; i < diags.size(); i++) {
                if (i) dstr += ",";
                dstr += "{\"range\":{\"start\":{\"line\":" + diags[i]["line"] + ",\"character\":0},\"end\":{\"line\":" + diags[i]["line"] + ",\"character\":1}},\"severity\":1,\"source\":\"pyvor\",\"message\":\"" + json_escape(diags[i]["message"]) + "\"}";
            }
            dstr += "]";
            send("{\"jsonrpc\":\"2.0\",\"method\":\"textDocument/publishDiagnostics\",\"params\":{\"uri\":\"" + json_escape(uri) + "\",\"diagnostics\":" + dstr + "}}");
            continue;
        }
        if (method == "textDocument/didClose") {
            std::string uri = json_find_string(body, "uri");
            docs.erase(uri);
            send("{\"jsonrpc\":\"2.0\",\"method\":\"textDocument/publishDiagnostics\",\"params\":{\"uri\":\"" + json_escape(uri) + "\",\"diagnostics\":[]}}");
            continue;
        }
        if (method == "textDocument/hover" || method == "textDocument/completion") {
            std::string uri = json_find_string(body, "uri");
            auto parse_pos = [&](const char* key) -> int {
                std::string pat = std::string("\"") + key + "\"";
                auto p = body.find(pat);
                if (p == std::string::npos) return 0;
                auto c = body.find(':', p + pat.size());
                if (c == std::string::npos) return 0;
                try { return std::stoi(trim_str(body.substr(c + 1, 12))); } catch (...) { return 0; }
            };
            int ln = parse_pos("line"), ch = parse_pos("character");
            std::string text = docs.count(uri) ? docs[uri] : "";
            std::string result = method == "textDocument/hover" ? lsp_hover_json(text, ln, ch) : lsp_completion_json(text, ln, ch);
            if (has_id) send("{\"jsonrpc\":\"2.0\",\"id\":" + id_raw + ",\"result\":" + result + "}");
            continue;
        }
        if (method == "initialized") continue;
        if (has_id)
            send("{\"jsonrpc\":\"2.0\",\"id\":" + id_raw + ",\"error\":{\"code\":-32601,\"message\":\"method not found: " + json_escape(method) + "\"}}");
    }
    return shutdown_seen ? 0 : 1;
}

// ---------- packages ----------
static std::string find_project_for_cli() {
    std::string root = find_project_root(getcwd_str());
    if (root.empty()) throw PvError("not inside a Pyvor project (no pyvor.toml found upward; run 'pyvor init <name>' first)");
    return root;
}
struct LockEntry { std::string source; std::string version; std::vector<std::string> files; };
static std::map<std::string, LockEntry> read_lock(const std::string& root) {
    std::map<std::string, LockEntry> out;
    std::string path = joinp(root, "pyvor.lock");
    if (!file_exists(path)) return out;
    std::string text = read_file_str(path);
    // Minimal extraction: find "name": { ... } blocks inside "packages".
    auto pidx = text.find("\"packages\"");
    if (pidx == std::string::npos) return out;
    size_t i = text.find('{', text.find('{', pidx));
    if (i == std::string::npos) return out;
    i++;
    auto skip_ws = [&]() { while (i < text.size() && std::isspace((unsigned char)text[i])) i++; };
    auto parse_str = [&]() -> std::string {
        if (i >= text.size() || text[i] != '"') return "";
        i++;
        std::string s;
        while (i < text.size() && text[i] != '"') {
            if (text[i] == '\\' && i + 1 < text.size()) { i++; s += text[i]; }
            else s += text[i];
            i++;
        }
        i++;
        return s;
    };
    while (true) {
        skip_ws();
        if (i >= text.size() || text[i] == '}') break;
        if (text[i] == ',') { i++; continue; }
        std::string name = parse_str();
        skip_ws();
        if (i < text.size() && text[i] == ':') i++;
        skip_ws();
        if (i >= text.size() || text[i] != '{') break;
        i++;
        LockEntry e;
        while (true) {
            skip_ws();
            if (i >= text.size() || text[i] == '}') { i++; break; }
            if (text[i] == ',') { i++; continue; }
            std::string key = parse_str();
            skip_ws();
            if (i < text.size() && text[i] == ':') i++;
            skip_ws();
            if (key == "source") e.source = parse_str();
            else if (key == "version") e.version = parse_str();
            else if (key == "files") {
                if (i < text.size() && text[i] == '[') {
                    i++;
                    while (true) {
                        skip_ws();
                        if (i < text.size() && text[i] == ']') { i++; break; }
                        if (i < text.size() && text[i] == ',') { i++; continue; }
                        e.files.push_back(parse_str());
                    }
                }
            } else {
                // skip value
                if (i < text.size() && text[i] == '"') parse_str();
                else while (i < text.size() && text[i] != ',' && text[i] != '}') i++;
            }
        }
        if (!name.empty()) out[name] = e;
    }
    return out;
}
static void write_lock(const std::string& root, const std::map<std::string, LockEntry>& lock) {
    std::string out = "{\n  \"packages\": {";
    bool first = true;
    for (auto& kv : lock) {
        out += first ? "\n" : ",\n";
        first = false;
        out += "    \"" + json_escape(kv.first) + "\": {\n";
        out += "      \"source\": \"" + json_escape(kv.second.source) + "\",\n";
        out += "      \"version\": \"" + json_escape(kv.second.version) + "\",\n";
        out += "      \"files\": [";
        for (size_t i = 0; i < kv.second.files.size(); i++) {
            if (i) out += ", ";
            out += "\"" + json_escape(kv.second.files[i]) + "\"";
        }
        out += "]\n    }";
    }
    out += lock.empty() ? "}\n}\n" : "\n  }\n}\n";
    write_file_str(joinp(root, "pyvor.lock"), out);
}
static std::array<long,3> version_tuple(const std::string& v) {
    std::array<long,3> out{0,0,0};
    size_t start = 0;
    for (int i = 0; i < 3; i++) {
        size_t dot = (i < 2) ? v.find('.', start) : std::string::npos;
        std::string part = v.substr(start, dot == std::string::npos ? std::string::npos : dot - start);
        if (part.empty() || part.find_first_not_of("0123456789") != std::string::npos)
            throw PvError("invalid package version '" + v + "' (expected x.y.z)");
        out[(size_t)i] = std::stol(part);
        if (i < 2) {
            if (dot == std::string::npos) throw PvError("invalid package version '" + v + "' (expected x.y.z)");
            start = dot + 1;
        } else if (v.find('.', start) != std::string::npos) {
            throw PvError("invalid package version '" + v + "' (expected x.y.z)");
        }
    }
    return out;
}
static bool version_ok(const std::string& v) {
    try { version_tuple(v); return true; } catch (...) { return false; }
}
static std::string pick_version(std::vector<std::string> versions, const std::string& spec) {
    if (versions.empty()) throw PvError("registry package has no versions");
    auto by_tuple = [](const std::string& a, const std::string& b) { return version_tuple(a) < version_tuple(b); };
    std::sort(versions.begin(), versions.end(), by_tuple);
    if (spec.empty()) return versions.back();
    if (spec[0] == '^') {
        auto base = version_tuple(spec.substr(1));
        std::vector<std::string> cand;
        for (auto& v : versions) {
            auto t = version_tuple(v);
            if (t < base) continue;
            bool ok = false;
            if (base[0] > 0) ok = t[0] == base[0];
            else if (base[1] > 0) ok = t[0] == 0 && t[1] == base[1];
            else ok = t == base;
            if (ok) cand.push_back(v);
        }
        if (cand.empty()) throw PvError("no version satisfying '" + spec + "' (available: " + join_strs(versions, ", ") + ")");
        return cand.back();
    }
    (void)version_tuple(spec);
    if (std::find(versions.begin(), versions.end(), spec) != versions.end()) return spec;
    throw PvError("version '" + spec + "' not found in registry (available: " + join_strs(versions, ", ") + ")");
}
static std::string fetch_url_text(const std::string& url) {
    std::string out;
    int rc = run_cmd_capture("curl -fsSL " + shell_quote(url), out);
    if (rc != 0) throw PvError("cannot fetch " + url + ": " + trim_str(out).substr(0, 200));
    return out;
}
static std::vector<std::string> json_versions(const std::string& index) {
    std::vector<std::string> out;
    size_t i = 0;
    while (i < index.size()) {
        if (index[i] != '"') { i++; continue; }
        size_t j = index.find('"', i + 1);
        if (j == std::string::npos) break;
        std::string tok = index.substr(i + 1, j - i - 1);
        size_t k = j + 1;
        while (k < index.size() && std::isspace((unsigned char)index[k])) k++;
        if (k < index.size() && index[k] == ':' && version_ok(tok) &&
            std::find(out.begin(), out.end(), tok) == out.end())
            out.push_back(tok);
        i = j + 1;
    }
    return out;
}
static std::vector<std::string> json_files_for(const std::string& index, const std::string& ver) {
    std::vector<std::string> out;
    std::string needle = "\"" + ver + "\"";
    auto p = index.find(needle);
    if (p == std::string::npos) return out;
    auto lb = index.find('[', p);
    if (lb == std::string::npos) return out;
    auto rb = index.find(']', lb);
    if (rb == std::string::npos) return out;
    std::string seg = index.substr(lb, rb - lb + 1);
    size_t i = 0;
    while (i < seg.size()) {
        auto q1 = seg.find('"', i);
        if (q1 == std::string::npos) break;
        auto q2 = seg.find('"', q1 + 1);
        if (q2 == std::string::npos) break;
        out.push_back(seg.substr(q1 + 1, q2 - q1 - 1));
        i = q2 + 1;
    }
    return out;
}
struct PkgSource { std::string name; std::string version; std::vector<std::pair<std::string,std::string>> files; };
static PkgSource read_package_source(const std::string& source) {
    std::error_code ec;
    if (fs::is_directory(source, ec)) {
        std::string manifest_name, version = "0.1.0";
        if (file_exists(joinp(source, "pyvor.toml"))) {
            auto mf = load_manifest(source);
            auto it = mf.root.find("name");
            if (it != mf.root.end()) manifest_name = it->second;
            auto vit = mf.root.find("version");
            if (vit != mf.root.end()) version = vit->second;
        }
        if (manifest_name.empty()) manifest_name = base_of(abs_path(source));
        std::string srcdir = dir_exists(joinp(source, "src")) ? joinp(source, "src") : source;
        std::vector<std::pair<std::string,std::string>> files;
        for (auto& ent : fs::recursive_directory_iterator(srcdir)) {
            if (ent.is_regular_file() && ent.path().extension() == ".pv") {
                std::string rel = fs::relative(ent.path(), srcdir, ec).string();
                files.push_back({rel, ent.path().string()});
            }
        }
        std::sort(files.begin(), files.end());
        if (files.empty()) throw PvError("package '" + source + "' contains no .pv modules");
        return {manifest_name, version, files};
    }
    if (file_exists(source) && source.size() >= 3 && source.substr(source.size() - 3) == ".pv") {
        std::string base = base_of(source);
        return {base.substr(0, base.size() - 3), "0.1.0", {{base, source}}};
    }
    if (source.rfind("http", 0) == 0 || source.rfind("git@", 0) == 0) {
        std::string tmpdir = pyvor_tmpdir();
        tmpdir += "/pyvor_pkg_" + std::to_string((long long)getpid());
        std::string dest = tmpdir + "/pkg";
        std::string output;
        int rc = run_cmd_capture("git clone --quiet --depth 1 " + shell_quote(source) + " " + shell_quote(dest), output);
        if (rc != 0) throw PvError("git clone failed for '" + source + "': " + trim_str(output).substr(0, 300));
        return read_package_source(dest);
    }
    {
        const char* rurl = std::getenv("PYVOR_REGISTRY_URL");
        std::string nm = source, spec;
        auto at = source.find('@');
        if (at != std::string::npos) { nm = source.substr(0, at); spec = source.substr(at + 1); }
        bool name_ok = !nm.empty() && nm.find_first_of("/:\\") == std::string::npos;
        if (rurl && *rurl && name_ok) {
            std::string base = trim_str(rurl);
            while (!base.empty() && base.back() == '/') base.pop_back();
            std::string index = fetch_url_text(base + "/" + nm + "/index.json");
            std::string ver = pick_version(json_versions(index), spec);
            auto rels = json_files_for(index, ver);
            if (rels.empty()) throw PvError("registry package '" + nm + "@" + ver + "' lists no files");
            std::string tmpdir = (pyvor_tmpdir()) + "/pyvor_reg_" + std::to_string((long long)getpid());
            std::vector<std::pair<std::string, std::string>> files;
            for (auto& rel : rels) {
                std::string dest = joinp(tmpdir, rel);
                std::error_code ec2;
                fs::create_directories(dir_of(dest), ec2);
                write_file_str(dest, fetch_url_text(base + "/" + nm + "/" + ver + "/" + rel));
                files.push_back({rel, dest});
            }
            std::sort(files.begin(), files.end());
            return {nm, ver, files};
        }
    }
    const char* envr = std::getenv("PYVOR_REGISTRY");
    std::string registry = envr ? std::string(envr) : dir_of(abs_path("/proc/self/exe")) + "/registry";
    if (envr && !*envr) registry = dir_of(abs_path("/proc/self/exe")) + "/registry";
    std::string cand = joinp(registry, source);
    if (dir_exists(cand)) return read_package_source(cand);
    throw PvError("cannot find package '" + source + "' (not a local path, git URL, or registry entry in " + registry + ")");
}
static int cmd_publish(const std::vector<std::string>& args) {
    if (args.size() != 2) { std::fprintf(stderr, "usage: pyvor publish <package-dir> <registry-dir>\n"); return 2; }
    std::string pkgdir = args[0], regdir = args[1];
    std::error_code ec;
    if (!dir_exists(pkgdir)) throw PvError("package directory not found: " + pkgdir);
    std::string name, version = "0.1.0";
    if (file_exists(joinp(pkgdir, "pyvor.toml"))) {
        auto mf = load_manifest(pkgdir);
        auto it = mf.root.find("name");
        if (it != mf.root.end()) name = it->second;
        auto vit = mf.root.find("version");
        if (vit != mf.root.end()) version = vit->second;
    }
    if (name.empty()) name = base_of(abs_path(pkgdir));
    (void)version_tuple(version);
    std::string srcdir = dir_exists(joinp(pkgdir, "src")) ? joinp(pkgdir, "src") : pkgdir;
    std::vector<std::string> rels;
    for (auto& ent : fs::recursive_directory_iterator(srcdir)) {
        if (ent.is_regular_file() && ent.path().extension() == ".pv")
            rels.push_back(fs::relative(ent.path(), srcdir, ec).string());
    }
    std::sort(rels.begin(), rels.end());
    if (rels.empty()) throw PvError("package '" + pkgdir + "' contains no .pv modules");
    std::string dest = joinp(joinp(regdir, name), version);
    for (auto& rel : rels) {
        std::string target = joinp(dest, rel);
        fs::create_directories(dir_of(target), ec);
        fs::copy_file(joinp(srcdir, rel), target, fs::copy_options::overwrite_existing, ec);
    }
    std::string pkgreg = joinp(regdir, name);
    std::vector<std::string> vers;
    for (auto& ent : fs::directory_iterator(pkgreg))
        if (ent.is_directory() && version_ok(ent.path().filename().string())) vers.push_back(ent.path().filename().string());
    std::sort(vers.begin(), vers.end(), [](const std::string& a, const std::string& b){ return version_tuple(a) < version_tuple(b); });
    std::string idx = "{\"name\": \"" + json_escape(name) + "\", \"versions\": {";
    for (size_t i = 0; i < vers.size(); i++) {
        if (i) idx += ", ";
        idx += "\"" + vers[i] + "\": {\"files\": [";
        std::vector<std::string> frels;
        std::string vdir = joinp(pkgreg, vers[i]);
        for (auto& ent : fs::recursive_directory_iterator(vdir))
            if (ent.is_regular_file() && ent.path().extension() == ".pv") frels.push_back(fs::relative(ent.path(), vdir, ec).string());
        std::sort(frels.begin(), frels.end());
        for (size_t j = 0; j < frels.size(); j++) { if (j) idx += ", "; idx += "\"" + json_escape(frels[j]) + "\""; }
        idx += "]}";
    }
    idx += "}}\n";
    write_file_str(joinp(pkgreg, "index.json"), idx);
    std::printf("published %s@%s (%zu file(s)) to %s\n", name.c_str(), version.c_str(), rels.size(), pkgreg.c_str());
    return 0;
}
static void update_manifest_deps(const std::string& root, const std::string& name, const std::string& source) {
    std::string path = joinp(root, "pyvor.toml");
    std::string text = file_exists(path) ? read_file_str(path) : "";
    auto lines = split_lines(text);
    std::vector<std::string> out;
    bool in_dep = false, replaced = false, saw = false;
    for (auto& ln : lines) {
        std::string stripped = trim_str(ln);
        if (!stripped.empty() && stripped[0] == '[') {
            if (in_dep && !replaced) { out.push_back(name + " = \"" + source + "\""); replaced = true; }
            in_dep = stripped == "[dependencies]";
            saw = saw || in_dep;
            out.push_back(ln);
            continue;
        }
        if (in_dep) {
            auto eq = stripped.find('=');
            if (eq != std::string::npos && trim_str(stripped.substr(0, eq)) == name) {
                out.push_back(name + " = \"" + source + "\"");
                replaced = true;
                continue;
            }
        }
        out.push_back(ln);
    }
    if (in_dep && !replaced) { out.push_back(name + " = \"" + source + "\""); replaced = true; }
    if (!saw) {
        if (!out.empty() && !trim_str(out.back()).empty()) out.push_back("");
        out.push_back("[dependencies]");
        out.push_back(name + " = \"" + source + "\"");
    }
    write_file_str(path, join_strs(out, "\n") + "\n");
}
static std::string install_package(const std::string& source, bool update_manifest = true, const std::string& project_root = "") {
    std::string root = project_root.empty() ? find_project_for_cli() : project_root;
    auto pkg = read_package_source(source);
    std::string dest = joinp(joinp(joinp(root, ".pyvor"), "packages"), pkg.name);
    std::error_code ec;
    if (dir_exists(dest)) fs::remove_all(dest, ec);
    for (auto& pr : pkg.files) {
        std::string target = joinp(dest, pr.first);
        fs::create_directories(dir_of(target), ec);
        fs::copy_file(pr.second, target, fs::copy_options::overwrite_existing, ec);
    }
    auto lock = read_lock(root);
    LockEntry e; e.source = source; e.version = pkg.version;
    for (auto& pr : pkg.files) e.files.push_back(pr.first);
    lock[pkg.name] = e;
    write_lock(root, lock);
    if (update_manifest) update_manifest_deps(root, pkg.name, source);
    std::printf("installed %s@%s (%zu module file(s)) -> .pyvor/packages/%s\n", pkg.name.c_str(), pkg.version.c_str(), pkg.files.size(), pkg.name.c_str());
    return pkg.name;
}
static void remove_package(const std::string& name) {
    std::string root = find_project_for_cli();
    std::string dest = joinp(joinp(joinp(root, ".pyvor"), "packages"), name);
    std::error_code ec;
    if (dir_exists(dest)) fs::remove_all(dest, ec);
    auto lock = read_lock(root);
    lock.erase(name);
    write_lock(root, lock);
    // remove dependency line from manifest (simple: rewrite via load + write)
    std::string path = joinp(root, "pyvor.toml");
    if (file_exists(path)) {
        std::vector<std::string> out;
        bool in_dep = false;
        for (auto& ln : split_lines(read_file_str(path))) {
            std::string st = trim_str(ln);
            if (!st.empty() && st[0] == '[') { in_dep = st == "[dependencies]"; out.push_back(ln); continue; }
            if (in_dep) {
                auto eq = st.find('=');
                if (eq != std::string::npos && trim_str(st.substr(0, eq)) == name) continue;
            }
            out.push_back(ln);
        }
        write_file_str(path, join_strs(out, "\n") + "\n");
    }
    std::printf("removed %s\n", name.c_str());
}
static void list_packages() {
    std::string root = find_project_for_cli();
    auto lock = read_lock(root);
    for (auto& kv : lock)
        std::printf("%s@%s  <- %s\n", kv.first.c_str(), kv.second.version.c_str(), kv.second.source.c_str());
}

// ---------- init/test ----------
static void cmd_init(const std::vector<std::string>& args) {
    std::string name, target;
    if (!args.empty()) {
        name = args[0];
        target = joinp(getcwd_str(), name);
    } else {
        target = getcwd_str();
        name = base_of(target);
        if (name.empty()) name = "myapp";
    }
    bool valid = !name.empty() && (std::isalpha((unsigned char)name[0]) || name[0] == '_');
    for (char c : name) if (!(std::isalnum((unsigned char)c) || c == '_' || c == '-')) valid = false;
    if (!valid) throw PvError("invalid project name '" + name + "'");
    if (file_exists(joinp(target, "pyvor.toml"))) throw PvError("'" + target + "' is already a Pyvor project");
    std::error_code ec;
    fs::create_directories(joinp(target, "tests"), ec);
    write_file_str(joinp(target, "pyvor.toml"), "name = \"" + name + "\"\nversion = \"0.1.0\"\ndescription = \"A Pyvor project\"\n\n[dependencies]\n");
    write_file_str(joinp(target, "main.pv"), "print(\"Hello from " + name + "!\")\n");
    write_file_str(joinp(target, "tests/test_main.pv"), "def test_hello() -> void needs { io }:\n    assert_eq(1 + 1, 2)\n    assert(True)\n");
    write_file_str(joinp(target, "README.md"), "# " + name + "\n\nRun: `pyvor run main.pv`  \nTest: `pyvor test`\n");
    std::printf("created Pyvor project '%s' in %s\n", name.c_str(), target.c_str());
}
static int cmd_test(const std::vector<std::string>& args) {
    std::vector<std::string> paths = args.empty() ? std::vector<std::string>{getcwd_str()} : args;
    std::vector<std::string> files;
    for (auto& p : paths) {
        if (file_exists(p)) files.push_back(p);
        else if (dir_exists(p)) {
            for (auto& ent : fs::recursive_directory_iterator(p)) {
                if (!ent.is_regular_file()) continue;
                std::string fn = ent.path().filename().string();
                if (fn.rfind("test_", 0) == 0 || fn.find("_test.pv") != std::string::npos) files.push_back(ent.path().string());
            }
        } else throw PvError("no such path '" + p + "'");
    }
    std::sort(files.begin(), files.end());
    files.erase(std::unique(files.begin(), files.end()), files.end());
    if (files.empty()) {
        std::printf("no test files found (looked for test_*.pv and *_test.pv)\n");
        return 1;
    }
    int overall = 0;
    for (auto& f : files) {
        std::printf("== %s\n", f.c_str());
        std::string c_code = compile_entry(f, true, true);
        std::string tmpdir = pyvor_tmpdir();
        std::string exe = tmpdir + "/pyvor_test_" + std::to_string((long long)getpid()) + "_" + std::to_string(std::hash<std::string>{}(f) % 100000);
        build_c(c_code, exe, "2");
        int rc = std::system((shell_quote(abs_path(exe))).c_str());
        std::error_code ec; fs::remove(exe, ec);
        if (rc != 0) overall = 1;
    }
    return overall;
}

static bool repl_is_expr(const std::string& text) {
    try {
        auto toks = lex_pyvor(text + "\n");
        Parser p(toks);
        Node* e = p.parse_expr();
        while (p.peek().type == "NEWLINE") p.advance();
        if (p.peek().type != "EOF") return false;
        if (e->k == "call" && e->f.count("fn") && e->f["fn"]->k == "name" && e->f["fn"]->name == "print") return false;
        return true;
    } catch (...) {
        return false;
    }
}

static int cmd_debug(const std::vector<std::string>& args) {
    if (args.empty()) { std::fprintf(stderr, "usage: pyvor debug FILE.pv [-- USERARGS...]\n"); return 2; }
    std::string srcfile = args[0];
    std::vector<std::string> user_args;
    for (size_t i = 1; i < args.size(); i++) {
        if (args[i] == "--") {
            for (size_t j = i + 1; j < args.size(); j++) user_args.push_back(args[j]);
            break;
        }
    }
    if (!file_exists(srcfile)) { std::fprintf(stderr, "%s: error: cannot read file '%s'\n", srcfile.c_str(), srcfile.c_str()); return 1; }
    std::string c_code = compile_entry(srcfile, false, true, true);
    std::string out = (fs::temp_directory_path() / ("pyvor_debug_" + std::to_string((long long)getpid()))).string();
    build_c(c_code, out, "2");
    std::string cmdline = shell_quote(abs_path(out));
    for (auto& ua : user_args) cmdline += " " + shell_quote(ua);
    int rc = std::system(cmdline.c_str());
    std::error_code ec;
    fs::remove(out, ec);
    return rc == -1 ? 1 : (WIFEXITED(rc) ? WEXITSTATUS(rc) : rc);
}

static int cmd_repl(std::vector<std::string> args) {
    (void)args;
    std::string history, prev_out;
    std::vector<std::string> chunk;
    auto run_source = [&](const std::string& source, std::string& out, int& rc) -> bool {
        std::string tmpdir = fs::temp_directory_path().string();
        std::string pv = tmpdir + "/pyvor_repl_" + std::to_string((long long)getpid()) + ".pv";
        write_file_str(pv, source);
        std::string c_code;
        try {
            c_code = compile_entry(pv, false, true);
        } catch (PvError& e) {
            std::fprintf(stderr, "error: %s\n", e.msg.c_str());
            std::error_code ec;
            fs::remove(pv, ec);
            return false;
        }
        std::string exe = tmpdir + "/pyvor_repl_" + std::to_string((long long)getpid());
        build_c(c_code, exe, "2");
        std::error_code ec;
        fs::remove(pv, ec);
        std::string output;
        rc = run_cmd_capture(shell_quote(abs_path(exe)), output);
        fs::remove(exe, ec);
        out = output;
        return true;
    };
    auto joined_chunk = [&]() {
        std::string t;
        for (auto& l : chunk) t += l + "\n";
        return t;
    };
    auto process = [&](const std::string& text) {
        std::vector<std::string> candidates;
        std::string stripped = trim_str(text);
        if (stripped.find('\n') == std::string::npos && repl_is_expr(text))
            candidates.push_back("print(" + stripped + ")\n");
        candidates.push_back(text);
        for (auto& cand : candidates) {
            std::string out;
            int rc = 0;
            if (!run_source(history + cand, out, rc)) continue;
            if (rc != 0) {
                if (!out.empty()) {
                    if (out.rfind(prev_out, 0) == 0) std::fwrite(out.data() + prev_out.size(), 1, out.size() - prev_out.size(), stdout);
                    else std::fputs(out.c_str(), stdout);
                    std::fflush(stdout);
                }
                std::fprintf(stderr, "runtime error (exit %d)\n", rc);
                return;
            }
            if (out.rfind(prev_out, 0) == 0) std::fwrite(out.data() + prev_out.size(), 1, out.size() - prev_out.size(), stdout);
            else std::fputs(out.c_str(), stdout);
            std::fflush(stdout);
            prev_out = out;
            history += text;
            return;
        }
    };
    std::printf("Pyvor REPL — type Pyvor code, blank line ends a block, 'exit' quits\n");
    std::string line;
    while (true) {
        std::printf("%s", chunk.empty() ? ">>> " : "... ");
        std::fflush(stdout);
        if (!std::getline(std::cin, line)) {
            if (!chunk.empty()) process(joined_chunk());
            break;
        }
        std::string stripped = trim_str(line);
        if (chunk.empty() && (stripped == "exit" || stripped == "quit")) break;
        if (stripped.empty()) {
            if (!chunk.empty()) {
                process(joined_chunk());
                chunk.clear();
            }
            continue;
        }
        chunk.push_back(line);
        bool opens = !stripped.empty() && stripped.back() == ':';
        bool indented = !line.empty() && (line[0] == ' ' || line[0] == '\t');
        if (!opens && !indented && chunk.size() == 1) {
            process(chunk[0] + "\n");
            chunk.clear();
        }
    }
    return 0;
}

// ---------- main ----------
static void print_help() {
    std::printf("Pyvor %s — a Python-shaped language compiled to fast native code\n", VERSION_STR);
    std::printf("usage:\n");
    std::printf("  pyvor run FILE.pv [-- USERARGS...]\n");
    std::printf("  pyvor build FILE.pv [-o OUT] [--emit-c FILE.c] [--emit-llvm FILE.ll] [-O0..3] [--march=native] [--overflow=check|wrap] [--target native|wasm|llvm]\n");
    std::printf("  pyvor check FILE.pv [--json]\n");
    std::printf("  pyvor test [PATH...]              run test_*.pv / *_test.pv files\n");
    std::printf("  pyvor fmt [--check] FILE...       format source in place\n");
    std::printf("  pyvor lsp                         language server (stdio, diagnostics)\n");
    std::printf("  pyvor repl                        interactive REPL\n");
    std::printf("  pyvor debug FILE.pv [-- USERARGS...]  debug (b <line>, s, c, p <var>, w <var>, bt, q)\n");
    std::printf("  pyvor publish <pkgdir> <regdir>   publish a package to a registry directory\n");
    std::printf("  pyvor registry serve <regdir> [--port N]  host a registry over HTTP\n");
    std::printf("  pyvor init [NAME]                 scaffold a project\n");
    std::printf("  pyvor add <name|path|git-url>     install a package into .pyvor/packages\n");
    std::printf("  pyvor install | remove <name> | list\n");
}
// Minimal self-hostable Pyvor registry HTTP server (no Python required).
static int cmd_registry(const std::vector<std::string>& args) {
    if (args.empty() || args[0] != "serve") {
        std::fprintf(stderr, "usage: pyvor registry serve <registry-dir> [--port N]\n");
        return 2;
    }
    std::string regdir;
    int port = 8787;
    for (size_t i = 1; i < args.size();) {
        if (args[i] == "--port" && i + 1 < args.size()) {
            try { port = std::stoi(args[++i]); } catch (...) { throw PvError("registry --port must be an integer"); }
            i++;
        } else if (regdir.empty()) { regdir = args[i++]; }
        else throw PvError("unexpected registry argument '" + args[i] + "'");
    }
    if (regdir.empty() || !dir_exists(regdir)) throw PvError("registry directory not found: " + regdir);
    std::error_code ec;
    std::string root = fs::weakly_canonical(fs::path(regdir), ec).string();
    int srv = socket(AF_INET, SOCK_STREAM, 0);
    if (srv < 0) throw PvError("cannot create registry socket");
    int one = 1;
    setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, (const char*)&one, sizeof one);
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof addr);
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons((uint16_t)port);
    if (bind(srv, (struct sockaddr*)&addr, sizeof addr) != 0 || listen(srv, 32) != 0) {
        close(srv);
        throw PvError("cannot bind registry server on 127.0.0.1:" + std::to_string(port));
    }
    std::printf("Pyvor registry serving %s at http://127.0.0.1:%d\n", root.c_str(), port);
    std::fflush(stdout);
    while (true) {
        int client = accept(srv, nullptr, nullptr);
        if (client < 0) continue;
        char req[8192];
        int got = recv(client, req, sizeof req - 1, 0);
        if (got <= 0) { close(client); continue; }
        req[got] = '\0';
        std::string line(req);
        auto sp1 = line.find(' ');
        std::string path = "404";
        if (line.rfind("GET ", 0) == 0 && sp1 != std::string::npos) {
            auto sp2 = line.find(' ', sp1 + 1);
            path = line.substr(sp1 + 1, sp2 == std::string::npos ? sp2 : sp2 - sp1 - 1);
        }
        // Strip query and percent-decode basic escapes; reject traversal.
        auto qpos = path.find('?');
        if (qpos != std::string::npos) path = path.substr(0, qpos);
        std::string decoded;
        for (size_t i = 0; i < path.size(); i++) {
            if (path[i] == '%' && i + 2 < path.size() && std::isxdigit((unsigned char)path[i+1]) && std::isxdigit((unsigned char)path[i+2])) {
                auto hexv = [](char c) { return c >= '0' && c <= '9' ? c - '0' : (c >= 'a' && c <= 'f' ? c - 'a' + 10 : c - 'A' + 10); };
                decoded += (char)(hexv(path[i+1]) * 16 + hexv(path[i+2]));
                i += 2;
            } else decoded += path[i];
        }
        while (!decoded.empty() && decoded[0] == '/') decoded.erase(decoded.begin());
        std::string target = fs::weakly_canonical(fs::path(root) / decoded, ec).string();
        std::string body;
        std::string status = "404 Not Found";
        if (decoded.find("..") == std::string::npos &&
            (target == root || target.compare(0, root.size() + 1, root + "/") == 0) &&
            file_exists(target)) {
            std::ifstream in(target, std::ios::binary);
            std::stringstream ss; ss << in.rdbuf();
            body = ss.str();
            status = "200 OK";
        }
        std::string ctype = target.size() > 5 && target.substr(target.size() - 5) == ".json" ? "application/json" : "text/plain; charset=utf-8";
        std::string resp = "HTTP/1.1 " + status + "\r\nContent-Type: " + ctype +
                           "\r\nContent-Length: " + std::to_string(body.size()) +
                           "\r\nConnection: close\r\n\r\n" + body;
        size_t sent = 0;
        while (sent < resp.size()) {
            int n = send(client, resp.data() + sent, (int)(resp.size() - sent), 0);
            if (n <= 0) break;
            sent += (size_t)n;
        }
        close(client);
    }
    close(srv);
    return 0;
}

int main(int argc, char** argv) {
    std::vector<std::string> av(argv + 1, argv + argc);
    if (av.empty() || av[0] == "-h" || av[0] == "--help") { print_help(); return 0; }
    if (av[0] == "-V" || av[0] == "--version") { std::printf("Pyvor %s\n", VERSION_STR); return 0; }
    std::string cmd = av[0];
    try {
        if (cmd == "registry") return cmd_registry(std::vector<std::string>(av.begin() + 1, av.end()));
        if (cmd == "publish") return cmd_publish(std::vector<std::string>(av.begin() + 1, av.end()));
        if (cmd == "debug") return cmd_debug(std::vector<std::string>(av.begin() + 1, av.end()));
        if (cmd == "repl") return cmd_repl(std::vector<std::string>(av.begin() + 1, av.end()));
        if (cmd == "lsp") return cmd_lsp(std::vector<std::string>(av.begin() + 1, av.end()));
        if (cmd == "fmt") return cmd_fmt(std::vector<std::string>(av.begin() + 1, av.end()));
        if (cmd == "init") { cmd_init(std::vector<std::string>(av.begin() + 1, av.end())); return 0; }
        if (cmd == "add") {
            if (av.size() < 2) { std::fprintf(stderr, "usage: pyvor add <name|path|git-url>\n"); return 2; }
            install_package(av[1]);
            return 0;
        }
        if (cmd == "install") {
            std::string root = find_project_for_cli();
            auto mf = load_manifest(root);
            if (mf.deps.empty()) { std::printf("no dependencies in pyvor.toml\n"); return 0; }
            for (auto& kv : mf.deps) install_package(kv.second, false, root);
            return 0;
        }
        if (cmd == "remove") {
            if (av.size() < 2) { std::fprintf(stderr, "usage: pyvor remove <name>\n"); return 2; }
            remove_package(av[1]);
            return 0;
        }
        if (cmd == "list") { list_packages(); return 0; }
        if (cmd == "test") return cmd_test(std::vector<std::string>(av.begin() + 1, av.end()));
        if (cmd != "run" && cmd != "build" && cmd != "check") {
            std::fprintf(stderr, "unknown command '%s' (expected run, build, check, test, init, add, install, remove, list, fmt or lsp)\n", cmd.c_str());
            return 2;
        }
        if (av.size() < 2) { std::fprintf(stderr, "pyvor %s: missing FILE.pv\n", cmd.c_str()); return 2; }
        std::string srcfile = av[1];
        std::string out, emit_c, emit_llvm, opt = "2", target = "native";
        bool json_mode = false, march_native = false, overflow_check = true;
        std::vector<std::string> user_args;
        for (size_t i = 2; i < av.size();) {
            std::string a = av[i];
            auto need = [&](const char* what) -> std::string {
                if (i + 1 >= av.size()) throw PvError(std::string("missing value for ") + what);
                return av[++i];
            };
            if (a == "-o") { out = need("-o"); i++; }
            else if (a == "--emit-c") { emit_c = need("--emit-c"); i++; }
            else if (a == "--target") { target = need("--target"); i++; }
            else if (a == "--json") { json_mode = true; i++; }
            else if (a == "--emit-llvm") { emit_llvm = need("--emit-llvm"); i++; }
            else if (a == "--march=native") { march_native = true; i++; }
            else if (a == "--march") {
                std::string v = need("--march");
                if (v != "native") { std::fprintf(stderr, "unsupported --march value '%s' (only 'native')\n", v.c_str()); return 2; }
                march_native = true; i++;
            } else if (a == "--overflow=wrap") { overflow_check = false; i++; }
            else if (a == "--overflow=check") { overflow_check = true; i++; }
            else if (a == "--overflow") {
                std::string v = need("--overflow");
                if (v == "wrap") overflow_check = false;
                else if (v == "check") overflow_check = true;
                else { std::fprintf(stderr, "unsupported --overflow value '%s' (expected wrap or check)\n", v.c_str()); return 2; }
                i++;
            } else if (a.rfind("-O", 0) == 0 && a.size() > 2) { opt = a.substr(2); i++; }
            else if (a == "--") { for (size_t j = i + 1; j < av.size(); j++) user_args.push_back(av[j]); break; }
            else { std::fprintf(stderr, "unknown option '%s'\n", a.c_str()); return 2; }
        }
        if (!file_exists(srcfile)) throw PvError("cannot read file '" + srcfile + "'");
        if (cmd == "check") {
            check_entry(srcfile);
            if (json_mode) std::printf("{\"file\": \"%s\", \"ok\": true}\n", json_escape(srcfile).c_str());
            else std::printf("OK %s: valid Pyvor (syntax + types)\n", srcfile.c_str());
            return 0;
        }
        std::string c_code = compile_entry(srcfile, false, overflow_check);
        if (!emit_llvm.empty())
            write_file_str(emit_llvm, gen_llvm_ir(srcfile, opt, march_native, overflow_check));
        if (target == "llvm") {
            std::string exe = build_llvm_native(srcfile, out.empty() ? srcfile.substr(0, srcfile.rfind('.')) : out, opt, march_native, overflow_check);
            std::printf("built %s\n", exe.c_str());
            return 0;
        }
        if (!emit_c.empty()) write_file_str(emit_c, c_code);
        if (target == "wasm") {
            std::string emcc = which_program("emcc");
            std::string clang = which_program("clang");
            std::string tmpdir = fs::temp_directory_path().string();
            std::string c_path = tmpdir + "/pyvor_gen_" + std::to_string((long long)getpid()) + ".c";
            write_file_str(c_path, c_code);
            if (!emcc.empty()) {
                if (out.empty()) out = srcfile.substr(0, srcfile.rfind('.')) + ".wasm";
                std::string o2;
                int rc = run_cmd_capture(shell_quote(emcc) + " -O" + opt + " -std=gnu11 -Wno-incompatible-pointer-types -o " + shell_quote(out) + " " + shell_quote(c_path), o2);
                std::error_code ec; fs::remove(c_path, ec);
                return rc;
            }
            if (!clang.empty()) {
                if (out.empty()) out = srcfile.substr(0, srcfile.rfind('.')) + ".wasm";
                std::string errs;
                int rc = 1;
                for (auto* tgt : {"wasm32-wasi", "wasm32-wasip1"}) {
                    std::string o2;
                    rc = run_cmd_capture(shell_quote(clang) + " --target=" + tgt + " -O" + opt + " -std=gnu11 -Wno-incompatible-pointer-types -o " + shell_quote(out) + " " + shell_quote(c_path) + " -lm", o2);
                    if (rc == 0) break;
                    errs += "[" + std::string(tgt) + "] " + trim_str(o2) + "\n";
                }
                std::error_code ec; fs::remove(c_path, ec);
                if (rc != 0) throw PvError("WebAssembly compilation failed (install emcc, or clang + wasi-libc):\n" + errs);
                return 0;
            }
            throw PvError("WebAssembly target needs emcc or clang installed (the portable C backend was emitted; install emcc/clang, or use --emit-c)");
        }
        if (cmd == "run") {
            if (out.empty()) out = (fs::temp_directory_path() / ("pyvor_run_" + std::to_string((long long)getpid()))).string();
            build_c(c_code, out, opt, march_native, overflow_check);
            std::string cmdline = shell_quote(abs_path(out));
            for (auto& ua : user_args) cmdline += " " + shell_quote(ua);
            int rc = std::system(cmdline.c_str());
            std::error_code ec; fs::remove(out, ec);
            return rc == -1 ? 1 : (WIFEXITED(rc) ? WEXITSTATUS(rc) : rc);
        }
        if (out.empty()) out = srcfile.substr(0, srcfile.rfind('.'));
        build_c(c_code, out, opt, march_native, overflow_check);
        std::printf("built %s\n", out.c_str());
        return 0;
    } catch (PvError& e) {
        std::fprintf(stderr, "%s: error: %s\n", cmd.c_str(), e.msg.c_str());
        return 1;
    }
}
