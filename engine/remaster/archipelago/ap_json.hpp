// Minimal zero-dependency RFC 8259 JSON value, parser, and serializer.
// Used by the Archipelago client and data-driven APWorld mapping tables.
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace ntr::ap {

struct JsonValue {
    enum class Type : uint8_t { Null, Bool, Int, Double, String, Array, Object };

    Type type = Type::Null;
    bool bool_val = false;
    int64_t int_val = 0;
    double double_val = 0.0;
    std::string str_val;
    std::vector<JsonValue> arr_val;
    std::map<std::string, JsonValue> obj_val;

    static JsonValue make_null() { return {}; }
    static JsonValue make_bool(bool b);
    static JsonValue make_int(int64_t i);
    static JsonValue make_double(double d);
    static JsonValue make_string(std::string s);
    static JsonValue make_array(std::vector<JsonValue> a = {});
    static JsonValue make_object(std::map<std::string, JsonValue> o = {});

    bool is_null() const { return type == Type::Null; }
    bool is_bool() const { return type == Type::Bool; }
    bool is_int() const { return type == Type::Int; }
    bool is_number() const { return type == Type::Int || type == Type::Double; }
    bool is_string() const { return type == Type::String; }
    bool is_array() const { return type == Type::Array; }
    bool is_object() const { return type == Type::Object; }

    double as_double(double fallback = 0.0) const;
    int64_t as_int(int64_t fallback = 0) const;
    bool as_bool(bool fallback = false) const;
    const std::string& as_string() const;

    const JsonValue* find(const std::string& key) const;
    JsonValue& operator[](const std::string& key);
};

// Parses a JSON document. Returns true on success; sets err_out on failure.
bool json_parse(const std::string& input, JsonValue& out, std::string* err_out = nullptr);

// Serializes a JSON value to compact UTF-8 text.
std::string json_stringify(const JsonValue& value);

// Escapes a UTF-8 string as a JSON string literal (including quotes).
std::string json_quote_string(const std::string& s);

}  // namespace ntr::ap
