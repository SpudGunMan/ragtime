// A small JSON reader and writer: enough of RFC 8259 for the plugins'
// JSON-RPC lines (docs/PLUGINS.md), with no dependencies.
#ifndef RAGTIME_JSON_JSON_H
#define RAGTIME_JSON_JSON_H

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace ragtime::json
{

struct Value
{
    enum class Type
    {
        Null,
        Bool,
        Number,
        String,
        Array,
        Object,
    } type = Type::Null;

    bool boolean = false;
    double number = 0.0;
    std::string string;
    std::vector<Value> items;       // an array's items, or an object's values
    std::vector<std::string> keys;  // an object's keys, in order

    // Makers, for building a value to write.
    static Value null() { return Value(); }
    static Value object();
    static Value array();
    static Value of(bool b);
    static Value of(double n);
    static Value of(int n) { return of(static_cast<double>(n)); }
    static Value of(int64_t n) { return of(static_cast<double>(n)); }
    static Value of(uint64_t n) { return of(static_cast<double>(n)); }
    static Value of(uint32_t n) { return of(static_cast<double>(n)); }
    static Value of(const std::string& s);
    static Value of(const char* s) { return of(std::string(s)); }

    bool isObject() const { return type == Type::Object; }
    bool isArray() const { return type == Type::Array; }
    bool isString() const { return type == Type::String; }
    bool isNumber() const { return type == Type::Number; }
    bool isBool() const { return type == Type::Bool; }
    bool isNull() const { return type == Type::Null; }

    // An object's member, or nullptr.
    const Value* member(const std::string& key) const;
    // An object's member set, replacing one of the same key; returns *this
    // so calls chain. Does nothing to a value that isn't an object.
    Value& set(const std::string& key, Value value);
    // An array's item added at the end; returns *this.
    Value& push(Value value);

    // A member of the type asked for, or nothing when it is missing or of
    // another type.
    const std::string* stringAt(const std::string& key) const;
    std::optional<double> numberAt(const std::string& key) const;
    std::optional<bool> boolAt(const std::string& key) const;
    const Value* objectAt(const std::string& key) const;
    const Value* arrayAt(const std::string& key) const;
};

// Parses a whole document. False, with a reason and byte offset in *error,
// on bad input.
bool parse(const std::string& text, Value& out, std::string* error);

// The value as compact JSON on one line: no spaces, every control
// character escaped (so never a raw newline), other UTF-8 as it is. A
// whole number up to 2^53 is written without a point; a number that
// isn't finite is written as null.
std::string write(const Value& value);

} // namespace ragtime::json

#endif
