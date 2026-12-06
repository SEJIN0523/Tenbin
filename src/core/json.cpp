// SPDX-License-Identifier: MIT
#include "json.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace tenbin::json {

// ---------------------------------------------------------------- Object
Value& Object::operator[](const std::string& key) {
    for (auto& kv : items_)
        if (kv.first == key) return kv.second;
    items_.emplace_back(key, Value());
    return items_.back().second;
}

const Value* Object::find(std::string_view key) const {
    for (const auto& kv : items_)
        if (kv.first == key) return &kv.second;
    return nullptr;
}

Value* Object::find(std::string_view key) {
    for (auto& kv : items_)
        if (kv.first == key) return &kv.second;
    return nullptr;
}

// ---------------------------------------------------------------- Value
Value::Storage Value::clone(const Storage& s) {
    if (auto a = std::get_if<std::shared_ptr<Array>>(&s)) return std::make_shared<Array>(**a);
    if (auto o = std::get_if<std::shared_ptr<Object>>(&s)) return std::make_shared<Object>(**o);
    return s;
}

Value& Value::operator[](const std::string& key) {
    if (is_null()) *this = object();
    return as_object()[key];
}

const Value* Value::find(std::string_view key) const {
    if (!is_object()) return nullptr;
    return as_object().find(key);
}

const Value* Value::at_path(std::string_view dotted) const {
    const Value* cur = this;
    while (cur && !dotted.empty()) {
        auto dot = dotted.find('.');
        auto part = dotted.substr(0, dot);
        cur = cur->find(part);
        if (dot == std::string_view::npos) break;
        dotted.remove_prefix(dot + 1);
    }
    return cur;
}

void Value::push_back(Value v) {
    if (is_null()) *this = array();
    as_array().push_back(std::move(v));
}

std::string escape(std::string_view s) {
    std::string out;
    out.reserve(s.size() + 2);
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof buf, "\\u%04x", c);
                    out += buf;
                } else {
                    out += static_cast<char>(c);  // UTF-8 passes through
                }
        }
    }
    return out;
}

static std::string format_number(double d) {
    if (!std::isfinite(d)) return "null";
    if (d == std::floor(d) && std::fabs(d) < 1e15) {
        char buf[32];
        std::snprintf(buf, sizeof buf, "%.0f", d);
        return buf;
    }
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.6g", d);
    // Make sure the locale never sneaks in a comma.
    for (char* p = buf; *p; ++p)
        if (*p == ',') *p = '.';
    return buf;
}

static bool is_scalar_array(const Array& a) {
    for (const auto& v : a)
        if (v.is_array() || v.is_object()) return false;
    return true;
}

static void dump_impl(const Value& v, std::string& out, int indent, int depth) {
    auto newline = [&](int d) {
        if (indent <= 0) return;
        out += '\n';
        out.append(static_cast<std::size_t>(d * indent), ' ');
    };
    if (v.is_null()) {
        out += "null";
    } else if (v.is_bool()) {
        out += v.as_bool() ? "true" : "false";
    } else if (v.is_number()) {
        out += format_number(v.as_number());
    } else if (v.is_string()) {
        out += '"';
        out += escape(v.as_string());
        out += '"';
    } else if (v.is_array()) {
        const auto& a = v.as_array();
        if (a.empty()) {
            out += "[]";
            return;
        }
        // Keep long numeric sample arrays on one line: much easier to read.
        const bool compact = is_scalar_array(a);
        out += '[';
        for (std::size_t i = 0; i < a.size(); ++i) {
            if (i) out += compact && indent > 0 ? ", " : ",";
            if (!compact) newline(depth + 1);
            dump_impl(a[i], out, indent, depth + 1);
        }
        if (!compact) newline(depth);
        out += ']';
    } else {
        const auto& o = v.as_object();
        if (o.empty()) {
            out += "{}";
            return;
        }
        out += '{';
        bool first = true;
        for (const auto& [k, val] : o) {
            if (!first) out += ',';
            first = false;
            newline(depth + 1);
            out += '"';
            out += escape(k);
            out += indent > 0 ? "\": " : "\":";
            dump_impl(val, out, indent, depth + 1);
        }
        newline(depth);
        out += '}';
    }
}

std::string Value::dump(int indent) const {
    std::string out;
    dump_impl(*this, out, indent, 0);
    if (indent > 0) out += '\n';
    return out;
}

// ---------------------------------------------------------------- Parser
namespace {

class Parser {
public:
    explicit Parser(std::string_view t) : t_(t) {}

    Value run(ParseError* err) {
        Value v;
        try {
            skip_ws();
            v = parse_value(0);
            skip_ws();
            if (pos_ != t_.size()) fail("trailing characters");
        } catch (const ParseError& e) {
            if (err) *err = e;
            return Value();
        }
        return v;
    }

private:
    std::string_view t_;
    std::size_t pos_ = 0;

    [[noreturn]] void fail(const std::string& msg) { throw ParseError{msg, pos_}; }

    void skip_ws() {
        while (pos_ < t_.size() &&
               (t_[pos_] == ' ' || t_[pos_] == '\n' || t_[pos_] == '\r' || t_[pos_] == '\t'))
            ++pos_;
    }

    char peek() const { return pos_ < t_.size() ? t_[pos_] : '\0'; }

    void expect(char c) {
        if (peek() != c) fail(std::string("expected '") + c + "'");
        ++pos_;
    }

    bool consume_word(std::string_view w) {
        if (t_.substr(pos_, w.size()) == w) {
            pos_ += w.size();
            return true;
        }
        return false;
    }

    Value parse_value(int depth) {
        if (depth > 200) fail("nesting too deep");
        char c = peek();
        if (c == '{') return parse_object(depth);
        if (c == '[') return parse_array(depth);
        if (c == '"') return Value(parse_string());
        if (consume_word("true")) return Value(true);
        if (consume_word("false")) return Value(false);
        if (consume_word("null")) return Value();
        if (c == '-' || (c >= '0' && c <= '9')) return parse_number();
        fail("unexpected character");
    }

    Value parse_object(int depth) {
        expect('{');
        Value v = Value::object();
        skip_ws();
        if (peek() == '}') {
            ++pos_;
            return v;
        }
        for (;;) {
            skip_ws();
            if (peek() != '"') fail("expected object key");
            std::string key = parse_string();
            skip_ws();
            expect(':');
            skip_ws();
            v.as_object()[key] = parse_value(depth + 1);
            skip_ws();
            if (peek() == ',') {
                ++pos_;
                continue;
            }
            expect('}');
            return v;
        }
    }

    Value parse_array(int depth) {
        expect('[');
        Value v = Value::array();
        skip_ws();
        if (peek() == ']') {
            ++pos_;
            return v;
        }
        for (;;) {
            skip_ws();
            v.as_array().push_back(parse_value(depth + 1));
            skip_ws();
            if (peek() == ',') {
                ++pos_;
                continue;
            }
            expect(']');
            return v;
        }
    }

    static void append_utf8(std::string& out, std::uint32_t cp) {
        if (cp < 0x80) {
            out += static_cast<char>(cp);
        } else if (cp < 0x800) {
            out += static_cast<char>(0xC0 | (cp >> 6));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        } else if (cp < 0x10000) {
            out += static_cast<char>(0xE0 | (cp >> 12));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        } else {
            out += static_cast<char>(0xF0 | (cp >> 18));
            out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        }
    }

    std::uint32_t parse_hex4() {
        if (pos_ + 4 > t_.size()) fail("short \\u escape");
        std::uint32_t v = 0;
        for (int i = 0; i < 4; ++i) {
            char c = t_[pos_++];
            v <<= 4;
            if (c >= '0' && c <= '9') v |= static_cast<std::uint32_t>(c - '0');
            else if (c >= 'a' && c <= 'f') v |= static_cast<std::uint32_t>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') v |= static_cast<std::uint32_t>(c - 'A' + 10);
            else fail("bad \\u escape");
        }
        return v;
    }

    std::string parse_string() {
        expect('"');
        std::string out;
        for (;;) {
            if (pos_ >= t_.size()) fail("unterminated string");
            char c = t_[pos_++];
            if (c == '"') return out;
            if (static_cast<unsigned char>(c) < 0x20) fail("control character in string");
            if (c != '\\') {
                out += c;
                continue;
            }
            if (pos_ >= t_.size()) fail("unterminated escape");
            char e = t_[pos_++];
            switch (e) {
                case '"': out += '"'; break;
                case '\\': out += '\\'; break;
                case '/': out += '/'; break;
                case 'b': out += '\b'; break;
                case 'f': out += '\f'; break;
                case 'n': out += '\n'; break;
                case 'r': out += '\r'; break;
                case 't': out += '\t'; break;
                case 'u': {
                    std::uint32_t cp = parse_hex4();
                    if (cp >= 0xD800 && cp <= 0xDBFF) {
                        if (!consume_word("\\u")) fail("lone high surrogate");
                        std::uint32_t lo = parse_hex4();
                        if (lo < 0xDC00 || lo > 0xDFFF) fail("bad low surrogate");
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                    }
                    append_utf8(out, cp);
                    break;
                }
                default: fail("bad escape");
            }
        }
    }

    Value parse_number() {
        std::size_t start = pos_;
        if (peek() == '-') ++pos_;
        while (pos_ < t_.size() && std::strchr("0123456789.eE+-", t_[pos_])) ++pos_;
        std::string s(t_.substr(start, pos_ - start));
        char* end = nullptr;
        double d = std::strtod(s.c_str(), &end);
        if (end == s.c_str() || *end != '\0') fail("bad number");
        return Value(d);
    }
};

}  // namespace

Value parse(std::string_view text, ParseError* error) {
    return Parser(text).run(error);
}

}  // namespace tenbin::json
