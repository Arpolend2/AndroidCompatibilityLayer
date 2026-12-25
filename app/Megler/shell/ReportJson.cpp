#include "pch.h"

#include "shell/ReportJson.h"

#include <cstring>

namespace megler::app::reports {

namespace {

const Json& nullJson() {
    static const Json none;
    return none;
}

/// The code point at `s[i]` in UTF-8, `i` moved past it; U+FFFD for a byte that begins nothing valid (taken alone).
uint32_t nextCodePoint(std::string_view s, size_t& i) {
    const unsigned char c = (unsigned char)s[i];
    if (c < 0x80) {
        i++;
        return c;
    }
    int extra = c >= 0xF0 && c < 0xF8 ? 3 : c >= 0xE0 ? 2 : c >= 0xC2 && c < 0xE0 ? 1 : -1;
    if (extra < 0) {
        i++;
        return 0xFFFD;
    }
    uint32_t cp = c & (extra == 3 ? 0x07 : extra == 2 ? 0x0F : 0x1F);
    for (int k = 1; k <= extra; k++) {
        if (i + size_t(k) >= s.size()) {
            i++;
            return 0xFFFD;
        }
        const unsigned char d = (unsigned char)s[i + size_t(k)];
        if ((d & 0xC0) != 0x80) {
            i++;
            return 0xFFFD;
        }
        cp = (cp << 6) | (d & 0x3F);
    }
    // Overlong forms and surrogates are no characters.
    if ((extra == 2 && cp < 0x800) || (extra == 3 && (cp < 0x10000 || cp > 0x10FFFF)) || (cp >= 0xD800 && cp < 0xE000)) {
        i++;
        return 0xFFFD;
    }
    i += size_t(extra) + 1;
    return cp;
}

void appendUtf8(std::string& out, uint32_t cp) {
    if (cp < 0x80) {
        out += char(cp);
    } else if (cp < 0x800) {
        out += char(0xC0 | (cp >> 6));
        out += char(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        out += char(0xE0 | (cp >> 12));
        out += char(0x80 | ((cp >> 6) & 0x3F));
        out += char(0x80 | (cp & 0x3F));
    } else {
        out += char(0xF0 | (cp >> 18));
        out += char(0x80 | ((cp >> 12) & 0x3F));
        out += char(0x80 | ((cp >> 6) & 0x3F));
        out += char(0x80 | (cp & 0x3F));
    }
}

void appendU(std::string& out, unsigned v) {
    static const char hex[] = "0123456789abcdef";
    out += "\\u";
    out += hex[(v >> 12) & 15];
    out += hex[(v >> 8) & 15];
    out += hex[(v >> 4) & 15];
    out += hex[v & 15];
}

class Parser {
public:
    explicit Parser(std::string_view s) : s_(s) {}

    bool value(Json& out, int depth) {
        if (depth > 64) return fail("nested too deep");
        space();
        if (at_ >= s_.size()) return fail("the text ends where a value was expected");
        const char c = s_[at_];
        if (c == '{') return object(out, depth);
        if (c == '[') return array(out, depth);
        if (c == '"') {
            std::string text;
            if (!string(text)) return false;
            out = Json(std::move(text));
            return true;
        }
        if (literal("true")) return out = Json(true), true;
        if (literal("false")) return out = Json(false), true;
        if (literal("null")) return out = Json(), true;
        if (c == '-' || (c >= '0' && c <= '9')) return number(out);
        return fail(std::string("unexpected '") + c + "'");
    }

    bool end() {
        space();
        return at_ == s_.size() || fail("text after the value");
    }

    std::string error;

private:
    bool fail(const std::string& why) {
        if (error.empty()) error = why + " at byte " + std::to_string(at_);
        return false;
    }
    void space() {
        while (at_ < s_.size() && (s_[at_] == ' ' || s_[at_] == '\t' || s_[at_] == '\r' || s_[at_] == '\n')) at_++;
    }
    bool literal(const char* word) {
        const size_t n = strlen(word);
        if (s_.substr(at_, n) != word) return false;
        at_ += n;
        return true;
    }
    bool number(Json& out) {
        const size_t start = at_;
        bool negative = false;
        if (s_[at_] == '-') negative = true, at_++;
        if (at_ >= s_.size() || s_[at_] < '0' || s_[at_] > '9') return fail("a number without digits");
        uint64_t v = 0;
        while (at_ < s_.size() && s_[at_] >= '0' && s_[at_] <= '9') {
            if (v > (uint64_t(INT64_MAX) - 9) / 10) return fail("a number too large");
            v = v * 10 + uint64_t(s_[at_] - '0');
            at_++;
        }
        if (at_ < s_.size() && (s_[at_] == '.' || s_[at_] == 'e' || s_[at_] == 'E')) {
            at_ = start;
            return fail("a number that is not an integer");
        }
        out = Json((long long)(negative ? -int64_t(v) : int64_t(v)));
        return true;
    }
    bool hex4(unsigned& v) {
        if (at_ + 4 > s_.size()) return fail("a \\u escape cut short");
        v = 0;
        for (int k = 0; k < 4; k++) {
            const char c = s_[at_++];
            v <<= 4;
            if (c >= '0' && c <= '9') v |= unsigned(c - '0');
            else if (c >= 'a' && c <= 'f') v |= unsigned(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') v |= unsigned(c - 'A' + 10);
            else return fail("a \\u escape with a character that is no hex digit");
        }
        return true;
    }
    bool string(std::string& out) {
        at_++; // the quote
        while (at_ < s_.size()) {
            const char c = s_[at_];
            if (c == '"') {
                at_++;
                return true;
            }
            if ((unsigned char)c < 0x20) return fail("a control character in a string");
            if (c != '\\') {
                out += c;
                at_++;
                continue;
            }
            if (++at_ >= s_.size()) break;
            const char e = s_[at_++];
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
                unsigned v = 0;
                if (!hex4(v)) return false;
                uint32_t cp = v;
                if (v >= 0xD800 && v < 0xDC00 && at_ + 6 <= s_.size() && s_[at_] == '\\' && s_[at_ + 1] == 'u') {
                    const size_t back = at_;
                    at_ += 2;
                    unsigned low = 0;
                    if (!hex4(low)) return false;
                    if (low >= 0xDC00 && low < 0xE000)
                        cp = 0x10000 + ((v - 0xD800) << 10) + (low - 0xDC00);
                    else
                        at_ = back, cp = 0xFFFD;
                } else if (v >= 0xD800 && v < 0xE000) {
                    cp = 0xFFFD;
                }
                appendUtf8(out, cp);
                break;
            }
            default: return fail("an unknown escape");
            }
        }
        return fail("a string that does not end");
    }
    bool array(Json& out, int depth) {
        at_++;
        out = Json::array();
        space();
        if (at_ < s_.size() && s_[at_] == ']') return at_++, true;
        for (;;) {
            Json item;
            if (!value(item, depth + 1)) return false;
            out.push(std::move(item));
            space();
            if (at_ < s_.size() && s_[at_] == ',') {
                at_++;
                continue;
            }
            if (at_ < s_.size() && s_[at_] == ']') return at_++, true;
            return fail("an array without its ']'");
        }
    }
    bool object(Json& out, int depth) {
        at_++;
        out = Json::object();
        space();
        if (at_ < s_.size() && s_[at_] == '}') return at_++, true;
        for (;;) {
            space();
            if (at_ >= s_.size() || s_[at_] != '"') return fail("a member without its name");
            std::string key;
            if (!string(key)) return false;
            space();
            if (at_ >= s_.size() || s_[at_] != ':') return fail("a member without its ':'");
            at_++;
            Json item;
            if (!value(item, depth + 1)) return false;
            out[key] = std::move(item);
            space();
            if (at_ < s_.size() && s_[at_] == ',') {
                at_++;
                continue;
            }
            if (at_ < s_.size() && s_[at_] == '}') return at_++, true;
            return fail("an object without its '}'");
        }
    }

    std::string_view s_;
    size_t at_ = 0;
};

} // namespace

std::string jsonQuoted(std::string_view s, bool ascii) {
    std::string out = "\"";
    out.reserve(s.size() + 2);
    for (size_t i = 0; i < s.size();) {
        const unsigned char c = (unsigned char)s[i];
        if (c >= 0x20 && c < 0x80) {
            if (c == '"') out += "\\\"";
            else if (c == '\\') out += "\\\\";
            else if (c == 0x7F && ascii) appendU(out, c);
            else out += char(c);
            i++;
            continue;
        }
        if (c < 0x20) {
            i++;
            switch (c) {
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            default: appendU(out, c); break; // the other control characters
            }
            continue;
        }
        const uint32_t cp = nextCodePoint(s, i);
        if (!ascii) {
            appendUtf8(out, cp);
        } else if (cp >= 0x10000) {
            const uint32_t v = cp - 0x10000;
            appendU(out, 0xD800 + (v >> 10));
            appendU(out, 0xDC00 + (v & 0x3FF));
        } else {
            appendU(out, cp);
        }
    }
    return out + "\"";
}

bool Json::parse(std::string_view text, Json& out, std::string* error) {
    // (A byte order mark, as Notepad writes one, is no part of the value.)
    if (text.size() >= 3 && (unsigned char)text[0] == 0xEF && (unsigned char)text[1] == 0xBB && (unsigned char)text[2] == 0xBF) text.remove_prefix(3);
    Parser p(text);
    Json value;
    if (!p.value(value, 0) || !p.end()) {
        out = Json();
        if (error) *error = p.error;
        return false;
    }
    out = std::move(value);
    return true;
}

const std::string& Json::asString() const {
    static const std::string empty;
    return type_ == Type::string ? string_ : empty;
}

Json& Json::operator[](const std::string& key) {
    if (type_ == Type::null) type_ = Type::object;
    return object_[key];
}

const Json& Json::get(const std::string& key) const {
    if (type_ != Type::object) return nullJson();
    const auto it = object_.find(key);
    return it == object_.end() ? nullJson() : it->second;
}

bool Json::has(const std::string& key) const { return type_ == Type::object && object_.count(key); }

void Json::erase(const std::string& key) { object_.erase(key); }

void Json::push(Json value) {
    if (type_ == Type::null) type_ = Type::array;
    array_.push_back(std::move(value));
}

const Json& Json::at(size_t i) const { return type_ == Type::array && i < array_.size() ? array_[i] : nullJson(); }

void Json::write(std::string& out, int indent, int depth) const {
    const auto newline = [&](int d) {
        if (indent < 0) return;
        out += '\n';
        out.append(size_t(indent * d), ' ');
    };
    switch (type_) {
    case Type::null: out += "null"; break;
    case Type::boolean: out += bool_ ? "true" : "false"; break;
    case Type::number: out += std::to_string(number_); break;
    case Type::string: out += jsonQuoted(string_); break;
    case Type::array:
        out += '[';
        for (size_t i = 0; i < array_.size(); i++) {
            if (i) out += ',';
            newline(depth + 1);
            array_[i].write(out, indent, depth + 1);
        }
        if (!array_.empty()) newline(depth);
        out += ']';
        break;
    case Type::object: {
        out += '{';
        bool first = true;
        for (const auto& [key, value] : object_) {
            if (!first) out += ',';
            first = false;
            newline(depth + 1);
            out += jsonQuoted(key);
            out += indent < 0 ? ":" : ": ";
            value.write(out, indent, depth + 1);
        }
        if (!object_.empty()) newline(depth);
        out += '}';
        break;
    }
    }
}

std::string Json::dump() const {
    std::string out;
    write(out, -1, 0);
    return out;
}

std::string Json::pretty() const {
    std::string out;
    write(out, 2, 0);
    return out;
}

bool Json::operator==(const Json& o) const {
    if (type_ != o.type_) return false;
    switch (type_) {
    case Type::null: return true;
    case Type::boolean: return bool_ == o.bool_;
    case Type::number: return number_ == o.number_;
    case Type::string: return string_ == o.string_;
    case Type::array: return array_ == o.array_;
    case Type::object: return object_ == o.object_;
    }
    return false;
}

} // namespace megler::app::reports
