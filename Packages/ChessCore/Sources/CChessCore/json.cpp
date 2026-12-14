#include "json.h"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace chessassist {

namespace {

const Json& nullJson() {
    static const Json n;
    return n;
}

const std::string& emptyString() {
    static const std::string s;
    return s;
}

class Parser {
public:
    Parser(const std::string& t) : s_(t) {}

    bool parse(Json& out, std::string& error) {
        if (!value(out, 0)) {
            error = error_.empty() ? "invalid JSON" : error_;
            return false;
        }
        skip();
        if (i_ != s_.size()) {
            error = "trailing characters after JSON value at offset " + std::to_string(i_);
            return false;
        }
        return true;
    }

private:
    void skip() {
        while (i_ < s_.size() && (s_[i_] == ' ' || s_[i_] == '\n' || s_[i_] == '\r' || s_[i_] == '\t')) ++i_;
    }
    bool fail(const char* msg) {
        if (error_.empty()) error_ = std::string(msg) + " at offset " + std::to_string(i_);
        return false;
    }
    bool literal(const char* word) {
        size_t n = std::char_traits<char>::length(word);
        if (s_.compare(i_, n, word) != 0) return fail("unexpected token");
        i_ += n;
        return true;
    }
    bool value(Json& out, int depth) {
        if (depth > 64) return fail("nesting too deep");
        skip();
        if (i_ >= s_.size()) return fail("unexpected end");
        char c = s_[i_];
        if (c == '{') return object(out, depth);
        if (c == '[') return array(out, depth);
        if (c == '"') {
            std::string str;
            if (!string(str)) return false;
            out = Json(std::move(str));
            return true;
        }
        if (c == 't') { if (!literal("true")) return false; out = Json(true); return true; }
        if (c == 'f') { if (!literal("false")) return false; out = Json(false); return true; }
        if (c == 'n') { if (!literal("null")) return false; out = Json(); return true; }
        return number(out);
    }
    bool number(Json& out) {
        size_t start = i_;
        if (i_ < s_.size() && (s_[i_] == '-' || s_[i_] == '+')) ++i_;
        while (i_ < s_.size() && (std::isdigit(static_cast<unsigned char>(s_[i_])) || s_[i_] == '.' || s_[i_] == 'e' ||
                                  s_[i_] == 'E' || s_[i_] == '-' || s_[i_] == '+'))
            ++i_;
        if (start == i_) return fail("expected a value");
        std::string text = s_.substr(start, i_ - start);
        char* end = nullptr;
        double v = std::strtod(text.c_str(), &end);
        if (end == nullptr || *end != '\0' || !std::isfinite(v)) return fail("invalid number");
        out = Json(v);
        return true;
    }
    bool hex4(unsigned& v) {
        if (i_ + 4 > s_.size()) return fail("bad unicode escape");
        v = 0;
        for (int k = 0; k < 4; ++k) {
            char h = s_[i_++];
            v <<= 4;
            if (h >= '0' && h <= '9') v |= h - '0';
            else if (h >= 'a' && h <= 'f') v |= h - 'a' + 10;
            else if (h >= 'A' && h <= 'F') v |= h - 'A' + 10;
            else return fail("bad unicode escape");
        }
        return true;
    }
    void utf8(std::string& out, unsigned cp) {
        if (cp < 0x80) out += static_cast<char>(cp);
        else if (cp < 0x800) { out += static_cast<char>(0xC0 | (cp >> 6)); out += static_cast<char>(0x80 | (cp & 0x3F)); }
        else if (cp < 0x10000) {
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
    bool string(std::string& out) {
        ++i_;  // opening quote
        while (i_ < s_.size()) {
            char c = s_[i_++];
            if (c == '"') return true;
            if (static_cast<unsigned char>(c) < 0x20) return fail("control character in string");
            if (c != '\\') { out += c; continue; }
            if (i_ >= s_.size()) return fail("bad escape");
            char e = s_[i_++];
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
                    unsigned cp = 0;
                    if (!hex4(cp)) return false;
                    if (cp >= 0xD800 && cp <= 0xDBFF && i_ + 6 <= s_.size() && s_[i_] == '\\' && s_[i_ + 1] == 'u') {
                        i_ += 2;
                        unsigned low = 0;
                        if (!hex4(low)) return false;
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                    }
                    utf8(out, cp);
                    break;
                }
                default: return fail("bad escape");
            }
        }
        return fail("unterminated string");
    }
    bool array(Json& out, int depth) {
        ++i_;
        out = Json::array();
        skip();
        if (i_ < s_.size() && s_[i_] == ']') { ++i_; return true; }
        while (true) {
            Json v;
            if (!value(v, depth + 1)) return false;
            out.push(std::move(v));
            skip();
            if (i_ < s_.size() && s_[i_] == ',') { ++i_; continue; }
            if (i_ < s_.size() && s_[i_] == ']') { ++i_; return true; }
            return fail("expected , or ]");
        }
    }
    bool object(Json& out, int depth) {
        ++i_;
        out = Json::object();
        skip();
        if (i_ < s_.size() && s_[i_] == '}') { ++i_; return true; }
        while (true) {
            skip();
            if (i_ >= s_.size() || s_[i_] != '"') return fail("expected key");
            std::string key;
            if (!string(key)) return false;
            skip();
            if (i_ >= s_.size() || s_[i_] != ':') return fail("expected :");
            ++i_;
            Json v;
            if (!value(v, depth + 1)) return false;
            out[key] = std::move(v);
            skip();
            if (i_ < s_.size() && s_[i_] == ',') { ++i_; continue; }
            if (i_ < s_.size() && s_[i_] == '}') { ++i_; return true; }
            return fail("expected , or }");
        }
    }

    const std::string& s_;
    size_t i_ = 0;
    std::string error_;
};

void escape(std::string& out, const std::string& s) {
    out += '"';
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof buf, "\\u%04x", c);
                    out += buf;
                } else {
                    out += static_cast<char>(c);
                }
        }
    }
    out += '"';
}

}  // namespace

Json& Json::operator[](const std::string& key) {
    if (type_ != Type::Object) {
        *this = object();
    }
    return object_[key];
}

const Json& Json::get(const std::string& key) const {
    if (type_ != Type::Object) return nullJson();
    auto it = object_.find(key);
    return it == object_.end() ? nullJson() : it->second;
}

bool Json::has(const std::string& key) const { return type_ == Type::Object && object_.count(key) > 0; }

void Json::push(Json v) {
    if (type_ != Type::Array) *this = array();
    array_.push_back(std::move(v));
}

const Json& Json::at(size_t i) const { return (type_ == Type::Array && i < array_.size()) ? array_[i] : nullJson(); }

const std::string& Json::string() const { return type_ == Type::String ? string_ : emptyString(); }

void Json::dumpTo(std::string& out) const {
    switch (type_) {
        case Type::Null: out += "null"; break;
        case Type::Bool: out += bool_ ? "true" : "false"; break;
        case Type::Number: {
            if (!std::isfinite(number_)) { out += "null"; break; }
            char buf[32];
            if (number_ == std::floor(number_) && std::fabs(number_) < 1e15) std::snprintf(buf, sizeof buf, "%.0f", number_);
            else std::snprintf(buf, sizeof buf, "%.9g", number_);
            out += buf;
            break;
        }
        case Type::String: escape(out, string_); break;
        case Type::Array:
            out += '[';
            for (size_t i = 0; i < array_.size(); ++i) {
                if (i) out += ',';
                array_[i].dumpTo(out);
            }
            out += ']';
            break;
        case Type::Object: {
            out += '{';
            bool first = true;
            for (const auto& m : object_) {
                if (!first) out += ',';
                first = false;
                escape(out, m.first);
                out += ':';
                m.second.dumpTo(out);
            }
            out += '}';
            break;
        }
    }
}

std::string Json::dump() const {
    std::string out;
    dumpTo(out);
    return out;
}

bool Json::parse(const std::string& text, Json& out, std::string& error) { return Parser(text).parse(out, error); }

}  // namespace chessassist
