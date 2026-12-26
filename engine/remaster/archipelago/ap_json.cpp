#include "ap_json.hpp"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iomanip>
#include <sstream>

namespace ntr::ap {

namespace {

const std::string kEmptyString;

class Parser {
public:
    explicit Parser(const std::string& input) : s_(input) {}

    bool parse(JsonValue& out, std::string* err_out) {
        skip_ws();
        if (!parse_value(out, 0)) {
            if (err_out) *err_out = err_;
            return false;
        }
        skip_ws();
        if (pos_ != s_.size()) {
            return fail("unexpected trailing characters", err_out);
        }
        return true;
    }

private:
    static constexpr int kMaxDepth = 64;

    bool fail(const char* msg, std::string* err_out = nullptr) {
        err_ = std::string("JSON parse error at offset ") + std::to_string(pos_) + ": " + msg;
        if (err_out) *err_out = err_;
        return false;
    }

    void skip_ws() {
        while (pos_ < s_.size()) {
            char c = s_[pos_];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                ++pos_;
            } else {
                break;
            }
        }
    }

    bool parse_value(JsonValue& out, int depth) {
        if (depth > kMaxDepth) return fail("maximum nesting depth exceeded");
        skip_ws();
        if (pos_ >= s_.size()) return fail("unexpected end of input");
        char c = s_[pos_];
        if (c == 'n') return parse_literal("null", JsonValue::make_null(), out);
        if (c == 't') return parse_literal("true", JsonValue::make_bool(true), out);
        if (c == 'f') return parse_literal("false", JsonValue::make_bool(false), out);
        if (c == '"') {
            std::string str;
            if (!parse_string(str)) return false;
            out = JsonValue::make_string(std::move(str));
            return true;
        }
        if (c == '[') return parse_array(out, depth + 1);
        if (c == '{') return parse_object(out, depth + 1);
        if (c == '-' || (c >= '0' && c <= '9')) return parse_number(out);
        return fail("invalid value token");
    }

    bool parse_literal(const char* lit, JsonValue val, JsonValue& out) {
        for (const char* p = lit; *p; ++p) {
            if (pos_ >= s_.size() || s_[pos_] != *p) return fail("invalid literal");
            ++pos_;
        }
        out = std::move(val);
        return true;
    }

    static void append_utf8(std::string& dst, uint32_t cp) {
        if (cp <= 0x7F) {
            dst.push_back(static_cast<char>(cp));
        } else if (cp <= 0x7FF) {
            dst.push_back(static_cast<char>(0xC0 | (cp >> 6)));
            dst.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp <= 0xFFFF) {
            dst.push_back(static_cast<char>(0xE0 | (cp >> 12)));
            dst.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            dst.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else {
            dst.push_back(static_cast<char>(0xF0 | (cp >> 18)));
            dst.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
            dst.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            dst.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
    }

    bool parse_hex4(uint32_t& out) {
        if (pos_ + 4 > s_.size()) return fail("truncated unicode escape");
        out = 0;
        for (int i = 0; i < 4; ++i) {
            char c = s_[pos_++];
            out <<= 4;
            if (c >= '0' && c <= '9') out |= static_cast<uint32_t>(c - '0');
            else if (c >= 'a' && c <= 'f') out |= static_cast<uint32_t>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') out |= static_cast<uint32_t>(c - 'A' + 10);
            else return fail("invalid hex digit in unicode escape");
        }
        return true;
    }

    bool parse_string(std::string& out) {
        if (pos_ >= s_.size() || s_[pos_] != '"') return fail("expected '\"'");
        ++pos_;
        out.clear();
        while (pos_ < s_.size()) {
            unsigned char ch = static_cast<unsigned char>(s_[pos_++]);
            if (ch == '"') return true;
            if (ch < 0x20) return fail("unescaped control character in string");
            if (ch == '\\') {
                if (pos_ >= s_.size()) return fail("truncated escape sequence");
                char esc = s_[pos_++];
                switch (esc) {
                    case '"':  out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/':  out.push_back('/'); break;
                    case 'b':  out.push_back('\b'); break;
                    case 'f':  out.push_back('\f'); break;
                    case 'n':  out.push_back('\n'); break;
                    case 'r':  out.push_back('\r'); break;
                    case 't':  out.push_back('\t'); break;
                    case 'u': {
                        uint32_t cp = 0;
                        if (!parse_hex4(cp)) return false;
                        if (cp >= 0xD800 && cp <= 0xDBFF) {
                            if (pos_ + 2 > s_.size() || s_[pos_] != '\\' || s_[pos_ + 1] != 'u') {
                                return fail("missing low surrogate");
                            }
                            pos_ += 2;
                            uint32_t low = 0;
                            if (!parse_hex4(low)) return false;
                            if (low < 0xDC00 || low > 0xDFFF) return fail("invalid low surrogate");
                            cp = 0x10000 + (((cp - 0xD800) << 10) | (low - 0xDC00));
                        }
                        append_utf8(out, cp);
                        break;
                    }
                    default:
                        return fail("invalid escape character");
                }
            } else {
                out.push_back(static_cast<char>(ch));
            }
        }
        return fail("unterminated string");
    }

    bool parse_number(JsonValue& out) {
        size_t start = pos_;
        bool is_float = false;
        if (s_[pos_] == '-') ++pos_;
        if (pos_ >= s_.size()) return fail("invalid number");
        if (s_[pos_] == '0') {
            ++pos_;
        } else if (s_[pos_] >= '1' && s_[pos_] <= '9') {
            while (pos_ < s_.size() && s_[pos_] >= '0' && s_[pos_] <= '9') ++pos_;
        } else {
            return fail("invalid number");
        }
        if (pos_ < s_.size() && s_[pos_] == '.') {
            is_float = true;
            ++pos_;
            if (pos_ >= s_.size() || s_[pos_] < '0' || s_[pos_] > '9') return fail("invalid fractional part");
            while (pos_ < s_.size() && s_[pos_] >= '0' && s_[pos_] <= '9') ++pos_;
        }
        if (pos_ < s_.size() && (s_[pos_] == 'e' || s_[pos_] == 'E')) {
            is_float = true;
            ++pos_;
            if (pos_ < s_.size() && (s_[pos_] == '+' || s_[pos_] == '-')) ++pos_;
            if (pos_ >= s_.size() || s_[pos_] < '0' || s_[pos_] > '9') return fail("invalid exponent");
            while (pos_ < s_.size() && s_[pos_] >= '0' && s_[pos_] <= '9') ++pos_;
        }
        std::string token = s_.substr(start, pos_ - start);
        if (!is_float) {
            char* endp = nullptr;
            long long v = std::strtoll(token.c_str(), &endp, 10);
            if (endp == token.c_str() + token.size()) {
                out = JsonValue::make_int(static_cast<int64_t>(v));
                return true;
            }
        }
        char* endp = nullptr;
        double d = std::strtod(token.c_str(), &endp);
        if (endp != token.c_str() + token.size()) return fail("number out of range");
        out = JsonValue::make_double(d);
        return true;
    }

    bool parse_array(JsonValue& out, int depth) {
        ++pos_;  // '['
        std::vector<JsonValue> arr;
        skip_ws();
        if (pos_ < s_.size() && s_[pos_] == ']') {
            ++pos_;
            out = JsonValue::make_array(std::move(arr));
            return true;
        }
        while (true) {
            JsonValue elem;
            if (!parse_value(elem, depth)) return false;
            arr.push_back(std::move(elem));
            skip_ws();
            if (pos_ >= s_.size()) return fail("unterminated array");
            if (s_[pos_] == ']') {
                ++pos_;
                out = JsonValue::make_array(std::move(arr));
                return true;
            }
            if (s_[pos_] != ',') return fail("expected ',' or ']' in array");
            ++pos_;
        }
    }

    bool parse_object(JsonValue& out, int depth) {
        ++pos_;  // '{'
        std::map<std::string, JsonValue> obj;
        skip_ws();
        if (pos_ < s_.size() && s_[pos_] == '}') {
            ++pos_;
            out = JsonValue::make_object(std::move(obj));
            return true;
        }
        while (true) {
            skip_ws();
            std::string key;
            if (!parse_string(key)) return false;
            skip_ws();
            if (pos_ >= s_.size() || s_[pos_] != ':') return fail("expected ':' after object key");
            ++pos_;
            JsonValue val;
            if (!parse_value(val, depth)) return false;
            obj[std::move(key)] = std::move(val);
            skip_ws();
            if (pos_ >= s_.size()) return fail("unterminated object");
            if (s_[pos_] == '}') {
                ++pos_;
                out = JsonValue::make_object(std::move(obj));
                return true;
            }
            if (s_[pos_] != ',') return fail("expected ',' or '}' in object");
            ++pos_;
        }
    }

    const std::string& s_;
    size_t pos_ = 0;
    std::string err_;
};

void write_json(const JsonValue& v, std::string& out) {
    switch (v.type) {
        case JsonValue::Type::Null:
            out += "null";
            break;
        case JsonValue::Type::Bool:
            out += v.bool_val ? "true" : "false";
            break;
        case JsonValue::Type::Int:
            out += std::to_string(v.int_val);
            break;
        case JsonValue::Type::Double: {
            if (!std::isfinite(v.double_val)) {
                out += "null";
            } else {
                std::ostringstream oss;
                oss << std::setprecision(15) << v.double_val;
                out += oss.str();
            }
            break;
        }
        case JsonValue::Type::String:
            out += json_quote_string(v.str_val);
            break;
        case JsonValue::Type::Array:
            out.push_back('[');
            for (size_t i = 0; i < v.arr_val.size(); ++i) {
                if (i > 0) out.push_back(',');
                write_json(v.arr_val[i], out);
            }
            out.push_back(']');
            break;
        case JsonValue::Type::Object: {
            out.push_back('{');
            bool first = true;
            for (const auto& [k, val] : v.obj_val) {
                if (!first) out.push_back(',');
                first = false;
                out += json_quote_string(k);
                out.push_back(':');
                write_json(val, out);
            }
            out.push_back('}');
            break;
        }
    }
}

}  // namespace

JsonValue JsonValue::make_bool(bool b) {
    JsonValue v;
    v.type = Type::Bool;
    v.bool_val = b;
    return v;
}

JsonValue JsonValue::make_int(int64_t i) {
    JsonValue v;
    v.type = Type::Int;
    v.int_val = i;
    return v;
}

JsonValue JsonValue::make_double(double d) {
    JsonValue v;
    v.type = Type::Double;
    v.double_val = d;
    return v;
}

JsonValue JsonValue::make_string(std::string s) {
    JsonValue v;
    v.type = Type::String;
    v.str_val = std::move(s);
    return v;
}

JsonValue JsonValue::make_array(std::vector<JsonValue> a) {
    JsonValue v;
    v.type = Type::Array;
    v.arr_val = std::move(a);
    return v;
}

JsonValue JsonValue::make_object(std::map<std::string, JsonValue> o) {
    JsonValue v;
    v.type = Type::Object;
    v.obj_val = std::move(o);
    return v;
}

double JsonValue::as_double(double fallback) const {
    if (type == Type::Double) return double_val;
    if (type == Type::Int) return static_cast<double>(int_val);
    return fallback;
}

int64_t JsonValue::as_int(int64_t fallback) const {
    if (type == Type::Int) return int_val;
    if (type == Type::Double) return static_cast<int64_t>(double_val);
    return fallback;
}

bool JsonValue::as_bool(bool fallback) const {
    if (type == Type::Bool) return bool_val;
    return fallback;
}

const std::string& JsonValue::as_string() const {
    if (type == Type::String) return str_val;
    return kEmptyString;
}

const JsonValue* JsonValue::find(const std::string& key) const {
    if (type != Type::Object) return nullptr;
    auto it = obj_val.find(key);
    return it == obj_val.end() ? nullptr : &it->second;
}

JsonValue& JsonValue::operator[](const std::string& key) {
    if (type != Type::Object) {
        type = Type::Object;
        obj_val.clear();
    }
    return obj_val[key];
}

bool json_parse(const std::string& input, JsonValue& out, std::string* err_out) {
    Parser p(input);
    return p.parse(out, err_out);
}

std::string json_stringify(const JsonValue& value) {
    std::string out;
    write_json(value, out);
    return out;
}

std::string json_quote_string(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 2);
    out.push_back('"');
    for (unsigned char c : s) {
        switch (c) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                } else {
                    out.push_back(static_cast<char>(c));
                }
                break;
        }
    }
    out.push_back('"');
    return out;
}

}  // namespace ntr::ap
