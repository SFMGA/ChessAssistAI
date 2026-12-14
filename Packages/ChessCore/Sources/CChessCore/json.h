// Minimal JSON value, parser and writer for the C API boundary (Swift side uses Codable).
#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace chessassist {

class Json {
public:
    enum class Type { Null, Bool, Number, String, Array, Object };

    Json() = default;
    Json(std::nullptr_t) {}
    Json(bool b) : type_(Type::Bool), bool_(b) {}
    Json(int v) : type_(Type::Number), number_(v) {}
    Json(int64_t v) : type_(Type::Number), number_(static_cast<double>(v)) {}
    Json(uint64_t v) : type_(Type::Number), number_(static_cast<double>(v)) {}
    Json(double v) : type_(Type::Number), number_(v) {}
    Json(const char* s) : type_(Type::String), string_(s) {}
    Json(std::string s) : type_(Type::String), string_(std::move(s)) {}

    static Json array() { Json j; j.type_ = Type::Array; return j; }
    static Json object() { Json j; j.type_ = Type::Object; return j; }

    Type type() const { return type_; }
    bool isNull() const { return type_ == Type::Null; }
    bool isObject() const { return type_ == Type::Object; }
    bool isArray() const { return type_ == Type::Array; }

    // Object access (creates members when writing).
    Json& operator[](const std::string& key);
    const Json& get(const std::string& key) const;  // Null when missing
    bool has(const std::string& key) const;
    const std::map<std::string, Json>& members() const { return object_; }

    void push(Json v);
    size_t size() const { return type_ == Type::Array ? array_.size() : object_.size(); }
    const Json& at(size_t i) const;
    const std::vector<Json>& items() const { return array_; }

    double number(double fallback = 0) const { return type_ == Type::Number ? number_ : fallback; }
    int integer(int fallback = 0) const { return type_ == Type::Number ? static_cast<int>(number_) : fallback; }
    bool boolean(bool fallback = false) const { return type_ == Type::Bool ? bool_ : fallback; }
    const std::string& string() const;

    std::string dump() const;
    static bool parse(const std::string& text, Json& out, std::string& error);

private:
    void dumpTo(std::string& out) const;
    Type type_ = Type::Null;
    bool bool_ = false;
    double number_ = 0;
    std::string string_;
    std::vector<Json> array_;
    std::map<std::string, Json> object_;
};

}  // namespace chessassist
