// A small JSON value for the compatibility reports (shell/Report.h): report.json, the public header, the queue's state.
// Written in protocol v1's canonical form (RFC 8785, JCS, for what a report holds: strings, integers, booleans, nulls,
// arrays, objects with ASCII keys): keys sorted, no space anywhere, strings in UTF-8 as they are but for '"', '\' and the
// control characters (\b \t \n \f \r, the others \u00xx), a byte that begins no valid UTF-8 character written as U+FFFD --
// what Python's json.dumps(value, sort_keys=True, separators=(",", ":"), ensure_ascii=False) writes, so that the summary
// Megler signs is byte for byte the one the worker checks (megler-reports/inbox's worker/canonical.py). Numbers are
// integers alone: a report has no other kind, and a float's text is where two languages part.
#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace megler::app::reports {

class Json {
public:
    enum class Type { null, boolean, number, string, array, object };

    Json() = default;
    Json(std::nullptr_t) {}
    Json(bool b) : type_(Type::boolean), bool_(b) {}
    Json(int n) : type_(Type::number), number_(n) {}
    Json(long n) : type_(Type::number), number_(n) {}
    Json(long long n) : type_(Type::number), number_(n) {}
    Json(unsigned n) : type_(Type::number), number_(int64_t(n)) {}
    Json(unsigned long n) : type_(Type::number), number_(int64_t(n)) {}
    Json(unsigned long long n) : type_(Type::number), number_(int64_t(n)) {}
    Json(const char* s) : type_(Type::string), string_(s ? s : "") {}
    Json(std::string s) : type_(Type::string), string_(std::move(s)) {}
    Json(std::string_view s) : type_(Type::string), string_(s) {}

    static Json array() {
        Json j;
        j.type_ = Type::array;
        return j;
    }
    static Json object() {
        Json j;
        j.type_ = Type::object;
        return j;
    }
    /// `text` read; false (and `out` null) where it is no JSON, or has a number that is not an integer.
    static bool parse(std::string_view text, Json& out, std::string* error = nullptr);

    Type type() const { return type_; }
    bool isNull() const { return type_ == Type::null; }
    bool isObject() const { return type_ == Type::object; }
    bool isArray() const { return type_ == Type::array; }
    bool isString() const { return type_ == Type::string; }
    bool isNumber() const { return type_ == Type::number; }
    bool isBool() const { return type_ == Type::boolean; }

    bool asBool(bool fallback = false) const { return type_ == Type::boolean ? bool_ : fallback; }
    int64_t asInt(int64_t fallback = 0) const { return type_ == Type::number ? number_ : fallback; }
    const std::string& asString() const;

    // Objects
    /// The member, made (null) when it is not there; the value made an object first if it is null.
    Json& operator[](const std::string& key);
    /// The member, or a null one.
    const Json& get(const std::string& key) const;
    bool has(const std::string& key) const;
    void erase(const std::string& key);
    const std::map<std::string, Json>& members() const { return object_; }

    // Arrays
    void push(Json value);
    size_t size() const { return type_ == Type::array ? array_.size() : type_ == Type::object ? object_.size() : 0; }
    const Json& at(size_t i) const;
    const std::vector<Json>& items() const { return array_; }

    /// The canonical form (above).
    std::string dump() const;
    /// The same with two spaces of indent and a line a member, for a person to read (the form's "what will be sent").
    std::string pretty() const;

    bool operator==(const Json& other) const;
    bool operator!=(const Json& other) const { return !(*this == other); }

private:
    void write(std::string& out, int indent, int depth) const;

    Type type_ = Type::null;
    bool bool_ = false;
    int64_t number_ = 0;
    std::string string_;
    std::vector<Json> array_;
    std::map<std::string, Json> object_;
};

/// A string in JSON's quotes, escaped as dump() escapes it; `ascii`: every character above ASCII (and DEL) as \uXXXX too,
/// surrogate pairs above the BMP, as json.dumps' ensure_ascii writes it.
std::string jsonQuoted(std::string_view utf8, bool ascii = false);

} // namespace megler::app::reports
