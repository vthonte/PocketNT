// GLSL's preprocessor: macros and conditions. What it leaves has the same lines, and no directives.
// (Direct3D's own, which did this before, loses macros with empty brackets and some that contain others.)
#include "glsl.hpp"

#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <map>
#include <memory>

namespace glsl {
namespace {

using std::string;
using std::vector;

struct Token {
    enum Kind : unsigned char { Name, Number, Other, Line } kind = Other;
    bool space = false;  // before it
    int hide = 0;        // which macros it came from, an index into `hidden_`: those are not expanded in it again
    string s;
};
struct Macro {
    bool brackets = false;
    vector<string> parameters;
    vector<Token> body;
};
struct Wrong { string what; };

bool starts(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }
bool digit(char c) { return c >= '0' && c <= '9'; }
bool goes(char c) { return starts(c) || digit(c); }

vector<Token> tokens(const char* p, const char* end) {
    vector<Token> all;
    bool space = false;
    while (p < end) {
        if (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\f' || *p == '\v') { ++p, space = true; continue; }
        Token t;
        t.space = space, space = false;
        const char* from = p;
        if (starts(*p)) {
            t.kind = Token::Name;
            while (p < end && goes(*p)) ++p;
        } else if (digit(*p) || (*p == '.' && p + 1 < end && digit(p[1]))) {
            t.kind = Token::Number;
            const bool hex = *p == '0' && p + 1 < end && (p[1] == 'x' || p[1] == 'X');
            while (p < end && (goes(*p) || *p == '.' || (!hex && (*p == '+' || *p == '-') && (p[-1] == 'e' || p[-1] == 'E')))) ++p;
        } else {
            static const char* const long_ones[] = {"<<=", ">>=", "##", "&&", "||", "^^", "==", "!=", "<=", ">=", "<<", ">>", "++", "--", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^="};
            size_t n = 1;
            for (const char* l : long_ones)
                if (const size_t k = strlen(l); size_t(end - p) >= k && !memcmp(p, l, k)) { n = k; break; }
            p += n;
        }
        t.s.assign(from, p);
        all.push_back(std::move(t));
    }
    return all;
}

class Preprocessor {
public:
    string run(const string& text, const vector<std::pair<string, string>>& given) {
        hidden_.push_back({});
        for (auto& [name, value] : given) macros_[name].body = tokens(value.data(), value.data() + value.size());
        const string t = without_comments(text);
        for (size_t at = 0; at < t.size();) {
            // A line, with those that it goes on in.
            string line;
            int lines = 1;
            for (;; ++lines) {
                size_t end = t.find('\n', at);
                if (end == string::npos) end = t.size();
                size_t last = end;
                while (last > at && t[last - 1] == '\r') --last;
                const bool more = last > at && t[last - 1] == '\\' && end < t.size();
                line.append(t, at, last - at - more);
                at = end + 1;
                if (!more) break;
            }
            line_ += lines;
            const size_t first = line.find_first_not_of(" \t\v\f");
            if (first != string::npos && line[first] == '#') {
                flush();
                directive(tokens(line.data() + first + 1, line.data() + line.size()));
            } else if (active()) {
                for (Token& k : tokens(line.data(), line.data() + line.size())) {
                    if (k.s == "__LINE__") k.s = std::to_string(line_ - lines + 1), k.kind = Token::Number;
                    waiting_.push_back(std::move(k));
                }
            }
            for (int i = 0; i < lines; ++i) waiting_.push_back({Token::Line, false, 0, "\n"});
        }
        flush();
        if (!conditions_.empty()) throw Wrong{"#if without #endif"};
        return std::move(out_);
    }
    int line() const { return line_; }

private:
    struct Condition { bool outside, on, had; };
    static string without_comments(const string& s) {
        string t;
        t.reserve(s.size());
        for (size_t i = 0; i < s.size();) {
            if (s[i] == '/' && i + 1 < s.size() && s[i + 1] == '/') {
                while (i < s.size() && s[i] != '\n') i += s[i] == '\\' && i + 1 < s.size() && s[i + 1] == '\n' ? (t += "\\\n", 2) : 1;
            } else if (s[i] == '/' && i + 1 < s.size() && s[i + 1] == '*') {
                // The lines stay; within a directive they go on.
                const bool within = [&] {
                    const size_t from = t.rfind('\n'), w = t.find_first_not_of(" \t", from == string::npos ? 0 : from + 1);
                    return w != string::npos && t[w] == '#';
                }();
                t += ' ';
                for (i += 2; i < s.size() && !(s[i] == '*' && i + 1 < s.size() && s[i + 1] == '/'); ++i) if (s[i] == '\n') t += within ? "\\\n" : "\n";
                i += 2;
            } else t += s[i++];
        }
        return t;
    }
    bool active() const { return conditions_.empty() || conditions_.back().on; }

    void directive(vector<Token> t) {
        if (t.empty()) return;
        const string what = t[0].s;
        auto name = [&]() -> const string& {
            if (t.size() < 2 || t[1].kind != Token::Name) throw Wrong{"#" + what + " without a name"};
            return t[1].s;
        };
        if (what == "if" || what == "ifdef" || what == "ifndef") {
            const bool outside = active();
            const bool on = outside && (what == "if" ? value(t) : (macros_.count(name()) != 0) == (what == "ifdef"));
            conditions_.push_back({outside, on, on});
        } else if (what == "elif" || what == "else") {
            if (conditions_.empty()) throw Wrong{"#" + what + " without #if"};
            Condition& c = conditions_.back();
            c.on = c.outside && !c.had && (what == "else" || value(t));
            c.had = c.had || c.on;
        } else if (what == "endif") {
            if (conditions_.empty()) throw Wrong{"#endif without #if"};
            conditions_.pop_back();
        } else if (!active()) {
        } else if (what == "define") {
            Macro m;
            size_t i = 2;
            const string n = name();
            if (i < t.size() && t[i].s == "(" && !t[i].space) {
                m.brackets = true;
                for (++i; i < t.size() && t[i].s != ")"; ++i) if (t[i].kind == Token::Name) m.parameters.push_back(t[i].s);
                ++i;
            }
            for (; i < t.size(); ++i) m.body.push_back(t[i]);
            if (!m.body.empty()) m.body[0].space = false;
            macros_[n] = std::move(m);
        } else if (what == "undef") macros_.erase(name());
        else if (what == "error") {
            string s = "#error";
            for (size_t i = 1; i < t.size(); ++i) s += (t[i].space ? " " : "") + t[i].s;
            throw Wrong{s};
        }
        // #version, #extension, #pragma and #line change nothing here.
    }

    // ---- conditions ----

    bool value(const vector<Token>& t) {
        vector<Token> e;
        for (size_t i = 1; i < t.size(); ++i) {
            if (t[i].s != "defined") { e.push_back(t[i]); continue; }
            const bool b = i + 1 < t.size() && t[i + 1].s == "(";
            const size_t n = i + 1 + b;
            if (n >= t.size()) throw Wrong{"defined without a name"};
            e.push_back({Token::Number, true, 0, macros_.count(t[n].s) ? "1" : "0"});
            i = n + b;
        }
        list_ = expand(std::move(e)), at_ = 0;
        const long long v = binary(0);
        return v != 0;
    }
    const string& next() const {
        static const string none;
        return at_ < list_.size() ? list_[at_].s : none;
    }
    long long unary() {
        if (at_ >= list_.size()) throw Wrong{"the condition has no end"};
        const Token t = list_[at_++];
        if (t.s == "!") return !unary();
        if (t.s == "-") return -unary();
        if (t.s == "+") return unary();
        if (t.s == "~") return ~unary();
        if (t.s == "(") {
            const long long v = binary(0);
            if (next() != ")") throw Wrong{"a bracket is missing in a condition"};
            return ++at_, v;
        }
        if (t.kind == Token::Number) return static_cast<long long>(strtoull(t.s.c_str(), nullptr, 0));
        if (t.kind == Token::Name) return t.s == "true";  // what is not defined is 0
        throw Wrong{"'" + t.s + "' in a condition"};
    }
    long long binary(int least) {
        static const std::map<string, int> order = {{"||", 1}, {"^^", 2}, {"&&", 3}, {"|", 4}, {"^", 5}, {"&", 6}, {"==", 7}, {"!=", 7}, {"<", 8}, {">", 8}, {"<=", 8}, {">=", 8},
                                                    {"<<", 9}, {">>", 9}, {"+", 10}, {"-", 10}, {"*", 11}, {"/", 11}, {"%", 11}};
        long long a = unary();
        for (;;) {
            const auto o = order.find(next());
            if (o == order.end() || o->second <= least) return a;
            ++at_;
            const long long b = binary(o->second);
            const string& s = o->first;
            if (s == "||") a = a || b;
            else if (s == "^^") a = !a != !b;
            else if (s == "&&") a = a && b;
            else if (s == "|") a |= b;
            else if (s == "^") a ^= b;
            else if (s == "&") a &= b;
            else if (s == "==") a = a == b;
            else if (s == "!=") a = a != b;
            else if (s == "<") a = a < b;
            else if (s == ">") a = a > b;
            else if (s == "<=") a = a <= b;
            else if (s == ">=") a = a >= b;
            else if (s == "<<") a = static_cast<long long>(static_cast<unsigned long long>(a) << (b & 63));
            else if (s == ">>") a >>= b & 63;
            else if (s == "+") a += b;
            else if (s == "-") a -= b;
            else if (s == "*") a *= b;
            else if (!b) a = 0;
            else if (s == "/") a /= b;
            else a %= b;
        }
    }

    // ---- macros ----

    int hide(int set, int more) {  // both together
        if (!more || set == more) return set;
        if (!set) return more;
        auto [i, fresh] = both_.try_emplace({set, more}, 0);
        if (fresh) {
            vector<const Macro*> a = hidden_[set];
            for (const Macro* m : hidden_[more]) if (std::find(a.begin(), a.end(), m) == a.end()) a.push_back(m);
            hidden_.push_back(std::move(a)), i->second = int(hidden_.size()) - 1;
        }
        return i->second;
    }
    int only(const Macro* m) {
        auto [i, fresh] = ones_.try_emplace(m, 0);
        if (fresh) hidden_.push_back({m}), i->second = int(hidden_.size()) - 1;
        return i->second;
    }
    vector<Token> expand(vector<Token> in) {
        vector<Token> out;
        std::reverse(in.begin(), in.end());  // taken from the end
        while (!in.empty()) {
            Token t = std::move(in.back());
            in.pop_back();
            const auto f = t.kind == Token::Name ? macros_.find(t.s) : macros_.end();
            if (f == macros_.end()) { out.push_back(std::move(t)); continue; }
            const Macro& m = f->second;
            if (t.hide && std::find(hidden_[t.hide].begin(), hidden_[t.hide].end(), &m) != hidden_[t.hide].end()) { out.push_back(std::move(t)); continue; }
            vector<vector<Token>> arguments;
            int lines = 0;
            if (m.brackets) {
                size_t i = in.size();
                while (i && in[i - 1].kind == Token::Line) --i;
                if (!i || in[i - 1].s != "(") { out.push_back(std::move(t)); continue; }
                int deep = 0;
                arguments.emplace_back();
                for (;;) {
                    if (in.empty()) throw Wrong{"the brackets of the macro " + t.s + " are not closed"};
                    Token a = std::move(in.back());
                    in.pop_back();
                    if (a.kind == Token::Line) { ++lines; if (!arguments.back().empty()) arguments.back().push_back({Token::Other, true, 0, ""}); continue; }
                    if (a.s == "(" && !deep++) continue;
                    if (a.s == ")" && !--deep) break;
                    if (a.s == "," && deep == 1) { arguments.emplace_back(); continue; }
                    if (!arguments.back().empty() && arguments.back().back().s.empty()) arguments.back().pop_back(), a.space = true;
                    arguments.back().push_back(std::move(a));
                }
                arguments.resize(std::max(arguments.size(), m.parameters.size()));
            }
            for (; lines; --lines) out.push_back({Token::Line, false, 0, "\n"});
            vector<Token> body = put_in(m, arguments);
            const int hidden = hide(t.hide, only(&m));
            for (size_t k = body.size(); k--;) {
                body[k].hide = hide(body[k].hide, hidden);
                if (!k) body[k].space = true;
                in.push_back(std::move(body[k]));
            }
        }
        return out;
    }
    vector<Token> put_in(const Macro& m, const vector<vector<Token>>& arguments) {
        vector<Token> r;
        vector<std::unique_ptr<vector<Token>>> expanded(arguments.size());
        auto parameter = [&](const Token& t) {
            if (t.kind == Token::Name) for (size_t i = 0; i < m.parameters.size(); ++i) if (m.parameters[i] == t.s) return int(i);
            return -1;
        };
        bool glue = false;
        for (size_t i = 0; i < m.body.size(); ++i) {
            const Token& b = m.body[i];
            if (b.s == "##" && !r.empty()) { glue = true; continue; }
            const int p = parameter(b);
            vector<Token> part;
            if (p < 0) part.push_back(b);
            else if (glue || (i + 1 < m.body.size() && m.body[i + 1].s == "##")) {
                part = arguments[p];
                if (part.empty()) part.push_back({Token::Other, b.space, 0, ""});  // so that something is there to be joined with
            } else {
                if (!expanded[p]) expanded[p] = std::make_unique<vector<Token>>(expand(arguments[p]));
                part = *expanded[p];
            }
            if (!part.empty()) part[0].space = b.space;
            if (glue && !part.empty()) {
                Token& l = r.back();
                l.s += part[0].s;
                l.kind = l.s.empty() ? Token::Other : starts(l.s[0]) ? Token::Name : digit(l.s[0]) ? Token::Number : Token::Other;
                part.erase(part.begin());
            }
            glue = false;
            for (Token& t : part) r.push_back(std::move(t));
        }
        std::erase_if(r, [](const Token& t) { return t.s.empty(); });
        return r;
    }

    void flush() {
        if (waiting_.empty()) return;
        for (const Token& t : expand(std::move(waiting_))) {
            if (t.kind != Token::Line && !out_.empty()) {
                const char a = out_.back(), b = t.s.empty() ? ' ' : t.s[0];
                static const char kSigns[] = "+-<>=&|^*/%!";
                if (t.space || (goes(a) && (goes(b) || b == '.')) || (a == '.' && goes(b) && digit(b)) || (strchr(kSigns, a) && a && strchr(kSigns, b) && b)) out_ += ' ';
            }
            out_ += t.s;
        }
        waiting_.clear();
    }

    std::map<string, Macro> macros_;
    vector<Condition> conditions_;
    vector<Token> waiting_, list_;
    size_t at_ = 0;
    vector<vector<const Macro*>> hidden_;
    std::map<std::pair<int, int>, int> both_;
    std::map<const Macro*, int> ones_;
    string out_;
    int line_ = 0;
};

}  // namespace

bool preprocess(const string& text, const vector<std::pair<string, string>>& macros, string* to, string* log) {
    Preprocessor p;
    try {
        *to = p.run(text, macros);
    } catch (const Wrong& w) {
        return *log = "ERROR: 0:" + std::to_string(p.line()) + ": " + w.what + "\n", false;
    }
    return true;
}

}  // namespace glsl
