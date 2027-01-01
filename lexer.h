#pragma once
#include "pyvor.h"

struct Tok {
    std::string type; // NAME INT FLOAT STRING OP NEWLINE INDENT DEDENT EOF
    std::string val;  // text or canonical number string; STRING: raw content
    bool is_f = false;
    long long iv = 0;
    double fv = 0;
    int line = 0;
};

static std::vector<Tok> lex_pyvor(const std::string& src) {
    static const std::vector<std::string> OPS = {
        "//=", "==", "!=", "<=", ">=", "//", "+=", "-=", "*=", "/=", "%=", "->",
        "+", "-", "*", "/", "%", "<", ">", "=", "(", ")", "[", "]", ",", ":", ".", "{", "}", "?"};
    static const std::map<char,char> ESCAPES = {{'n','\n'},{'t','\t'},{'r','\r'},{'\\','\\'},{'\'','\''},{'"','"'}};
    std::vector<Tok> toks;
    std::vector<int> stack = {0};
    int depth = 0;
    auto lines = split_lines(src);
    for (size_t li = 0; li < lines.size(); li++) {
        int lineno = (int)li + 1;
        std::string line;
        for (char c : lines[li]) {
            if (c == '\t') line += "    ";
            else line += c;
        }
        std::string stripped = trim_str(line);
        if (stripped.empty() || stripped[0] == '#') continue;
        if (depth == 0) {
            size_t indent = 0;
            while (indent < line.size() && line[indent] == ' ') indent++;
            if ((int)indent > stack.back()) {
                stack.push_back((int)indent);
                toks.push_back({"INDENT", "INDENT", false, 0, 0, lineno});
            } else if ((int)indent < stack.back()) {
                while (!stack.empty() && (int)indent < stack.back()) {
                    stack.pop_back();
                    toks.push_back({"DEDENT", "DEDENT", false, 0, 0, lineno});
                }
                if (stack.empty() || (int)indent != stack.back())
                    throw PvError("inconsistent indentation (unindent does not match any outer level)", lineno);
            }
        }
        size_t i = 0;
        int line_toks = 0;
        while (i < line.size()) {
            char c = line[i];
            if (c == ' ') { i++; continue; }
            if (c == '#') break;
            bool is_f = false;
            if (c == '"' || c == '\'' || ((c == 'f' || c == 'F') && i + 1 < line.size() && (line[i+1] == '"' || line[i+1] == '\''))) {
                if (c == 'f' || c == 'F') { is_f = true; i++; c = line[i]; }
                char quote = c;
                i++;
                std::string out;
                bool closed = false;
                while (i < line.size()) {
                    char ch = line[i];
                    if (ch == '\\' && i + 1 < line.size()) {
                        char nxt = line[i+1];
                        auto it = ESCAPES.find(nxt);
                        out += (it == ESCAPES.end() ? std::string(1, nxt) : std::string(1, it->second));
                        i += 2;
                    } else if (ch == quote) { closed = true; i++; break; }
                    else { out += ch; i++; }
                }
                if (!closed) throw PvError("unterminated string literal", lineno);
                toks.push_back({"STRING", out, is_f, 0, 0, lineno});
                line_toks++;
                continue;
            }
            if (std::isalpha((unsigned char)c) || c == '_') {
                size_t j = i;
                while (j < line.size() && (std::isalnum((unsigned char)line[j]) || line[j] == '_')) j++;
                toks.push_back({"NAME", line.substr(i, j - i), false, 0, 0, lineno});
                i = j; line_toks++;
                continue;
            }
            if (std::isdigit((unsigned char)c)) {
                size_t j = i;
                while (j < line.size() && (std::isdigit((unsigned char)line[j]) || line[j] == '_')) j++;
                bool isfloat = false;
                if (j < line.size() && line[j] == '.' && j + 1 < line.size() && std::isdigit((unsigned char)line[j+1])) {
                    isfloat = true; j++;
                    while (j < line.size() && (std::isdigit((unsigned char)line[j]) || line[j] == '_')) j++;
                }
                if (j < line.size() && (line[j] == 'e' || line[j] == 'E')) {
                    size_t k = j + 1;
                    if (k < line.size() && (line[k] == '+' || line[k] == '-')) k++;
                    if (k < line.size() && std::isdigit((unsigned char)line[k])) {
                        isfloat = true;
                        while (k < line.size() && std::isdigit((unsigned char)line[k])) k++;
                        j = k;
                    }
                }
                std::string text;
                for (size_t k = i; k < j; k++) if (line[k] != '_') text += line[k];
                Tok tk;
                tk.line = lineno;
                if (isfloat) { tk.type = "FLOAT"; tk.fv = std::strtod(text.c_str(), nullptr); tk.val = text; }
                else {
                    tk.type = "INT";
                    try { tk.iv = std::stoll(text); } catch (...) { tk.iv = 0; }
                    tk.val = text;
                }
                toks.push_back(tk);
                i = j; line_toks++;
                continue;
            }
            std::string matched;
            for (auto& op : OPS) {
                if (line.compare(i, op.size(), op) == 0) { matched = op; break; }
            }
            if (!matched.empty()) {
                toks.push_back({"OP", matched, false, 0, 0, lineno});
                if (matched == "(" || matched == "[" || matched == "{") depth++;
                else if (matched == ")" || matched == "]" || matched == "}") depth--;
                i += matched.size();
                line_toks++;
                continue;
            }
            throw PvError(std::string("unexpected character '") + c + "'", lineno);
        }
        if (line_toks && depth <= 0) toks.push_back({"NEWLINE", "\n", false, 0, 0, lineno});
    }
    while (stack.size() > 1) {
        stack.pop_back();
        toks.push_back({"DEDENT", "DEDENT", false, 0, 0, (int)lines.size() ? (int)lines.size() : 1});
    }
    toks.push_back({"EOF", "", false, 0, 0, lines.empty() ? 1 : (int)lines.size()});
    return toks;
}
