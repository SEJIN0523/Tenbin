// Tenbin - minimal JSON value, writer and parser (no external dependencies).
// SPDX-License-Identifier: MIT
#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace tenbin::json {

class Value;
using Array = std::vector<Value>;

class Object;

class Value {
public:
    using Storage = std::variant<std::nullptr_t, bool, double, std::string,
                                 std::shared_ptr<Array>, std::shared_ptr<Object>>;

    Value() : v_(nullptr) {}
    // Copies are deep so that a stored value never changes behind your back.
    Value(const Value& o) : v_(clone(o.v_)) {}
    Value(Value&&) noexcept = default;
    Value& operator=(const Value& o) {
        if (this != &o) v_ = clone(o.v_);
        return *this;
    }
    Value& operator=(Value&&) noexcept = default;
    Value(std::nullptr_t) : v_(nullptr) {}
    Value(bool b) : v_(b) {}
    Value(int i) : v_(static_cast<double>(i)) {}
    Value(unsigned i) : v_(static_cast<double>(i)) {}
    Value(long i) : v_(static_cast<double>(i)) {}
    Value(unsigned long i) : v_(static_cast<double>(i)) {}
    Value(long long i) : v_(static_cast<double>(i)) {}
    Value(unsigned long long i) : v_(static_cast<double>(i)) {}
    Value(double d) : v_(d) {}
    Value(const char* s) : v_(std::string(s)) {}
    Value(std::string s) : v_(std::move(s)) {}
    Value(std::string_view s) : v_(std::string(s)) {}
    Value(Array a) : v_(std::make_shared<Array>(std::move(a))) {}
    Value(Object o);  // defined after Object
    template <typename T>
    Value(const std::optional<T>& o) : Value() {
        if (o) *this = Value(*o);
    }

    static Value array() { return Value(Array{}); }
    static Value object();

    bool is_null() const { return std::holds_alternative<std::nullptr_t>(v_); }
    bool is_bool() const { return std::holds_alternative<bool>(v_); }
    bool is_number() const { return std::holds_alternative<double>(v_); }
    bool is_string() const { return std::holds_alternative<std::string>(v_); }
    bool is_array() const { return std::holds_alternative<std::shared_ptr<Array>>(v_); }
    bool is_object() const { return std::holds_alternative<std::shared_ptr<Object>>(v_); }

    bool as_bool() const { return std::get<bool>(v_); }
    double as_number() const { return std::get<double>(v_); }
    const std::string& as_string() const { return std::get<std::string>(v_); }
    Array& as_array() { return *std::get<std::shared_ptr<Array>>(v_); }
    const Array& as_array() const { return *std::get<std::shared_ptr<Array>>(v_); }
    Object& as_object() { return *std::get<std::shared_ptr<Object>>(v_); }
    const Object& as_object() const { return *std::get<std::shared_ptr<Object>>(v_); }

    // Object convenience. operator[] turns a null value into an object.
    Value& operator[](const std::string& key);
    const Value* find(std::string_view key) const;
    // Path lookup such as "system.os.name"; returns nullptr if any part is missing.
    const Value* at_path(std::string_view dotted) const;

    // Array convenience. push_back turns a null value into an array.
    void push_back(Value v);

    std::optional<double> number_or_none() const {
        if (is_number()) return as_number();
        return std::nullopt;
    }
    std::string string_or(std::string fallback) const {
        return is_string() ? as_string() : std::move(fallback);
    }

    std::string dump(int indent = 2) const;

private:
    static Storage clone(const Storage& s);
    Storage v_;
};

// Objects keep insertion order so that result files read naturally.
class Object {
public:
    Value& operator[](const std::string& key);
    const Value* find(std::string_view key) const;
    Value* find(std::string_view key);
    bool contains(std::string_view key) const { return find(key) != nullptr; }
    std::size_t size() const { return items_.size(); }
    bool empty() const { return items_.empty(); }
    auto begin() const { return items_.begin(); }
    auto end() const { return items_.end(); }
    auto begin() { return items_.begin(); }
    auto end() { return items_.end(); }

private:
    std::vector<std::pair<std::string, Value>> items_;
};

inline Value::Value(Object o) : v_(std::make_shared<Object>(std::move(o))) {}
inline Value Value::object() { return Value(Object{}); }

struct ParseError {
    std::string message;
    std::size_t offset = 0;
};

// Returns the parsed value, or sets `error` and returns null.
Value parse(std::string_view text, ParseError* error = nullptr);

std::string escape(std::string_view s);

}  // namespace tenbin::json
