// =============================================================================
// Phase 1 Code/Shared/Json.hpp  -  an ordered JSON value used by every phase
// =============================================================================
// The Python compiler keeps its AST, instructions and reports in plain
// dictionaries, and Python dictionaries remember the order keys were added.
// This class does the same, so every file the C++ compiler writes
// (tokens.json, ast.json, symbols.json, ir.json, diagnostics.json) has the
// same keys in the same order, byte for byte.
//
// Naming convention for the whole C++ project: types, functions, methods,
// variables and constants are all written in PascalCase (HelloWorld).
// =============================================================================
#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace Citu {

class Json {
public:
    enum class Kind { Null, Bool, Int, String, Array, Object };
    using Field = std::pair<std::string, Json>;

    // ---- construction -------------------------------------------------------
    Json() = default;
    Json(std::nullptr_t) {}
    Json(bool Value) : KindValue(Kind::Bool), BoolValue(Value) {}
    Json(int Value) : KindValue(Kind::Int), IntValue(Value) {}
    Json(long Value) : KindValue(Kind::Int), IntValue(Value) {}
    Json(long long Value) : KindValue(Kind::Int), IntValue(Value) {}
    Json(unsigned Value) : KindValue(Kind::Int), IntValue(Value) {}
    Json(unsigned long Value) : KindValue(Kind::Int), IntValue(static_cast<int64_t>(Value)) {}
    Json(const char* Value) : KindValue(Kind::String), StringValue(Value) {}
    Json(std::string Value) : KindValue(Kind::String), StringValue(std::move(Value)) {}

    static Json MakeArray();
    static Json MakeObject();
    // An object from (key, value) pairs, in order:  Json::Object({{"kind", "Block"}, {"line", 1}})
    static Json Object(std::vector<Field> Items);
    static Json Array(std::vector<Json> Items);

    // ---- type tests and values ----------------------------------------------
    Kind GetKind() const { return KindValue; }
    bool IsNull() const { return KindValue == Kind::Null; }
    bool IsBool() const { return KindValue == Kind::Bool; }
    bool IsInt() const { return KindValue == Kind::Int; }
    bool IsString() const { return KindValue == Kind::String; }
    bool IsArray() const { return KindValue == Kind::Array; }
    bool IsObject() const { return KindValue == Kind::Object; }

    bool AsBool() const;               // Python truth value
    int64_t AsInt() const;             // a bool counts as 0 / 1, like Python
    const std::string& AsString() const;

    // ---- arrays ---------------------------------------------------------------
    size_t Size() const;
    Json& operator[](size_t Index);
    const Json& operator[](size_t Index) const;
    void Push(Json Value);
    std::vector<Json>& Items();
    const std::vector<Json>& Items() const;

    // ---- objects (keys keep their insertion order) -----------------------------
    bool Has(const std::string& Key) const;
    Json& operator[](const std::string& Key);              // adds the key (null) when missing
    const Json& operator[](const std::string& Key) const;  // throws when missing
    const Json* Find(const std::string& Key) const;
    void Set(const std::string& Key, Json Value);          // replace in place, or append at the end
    void Erase(const std::string& Key);
    std::vector<Field>& Fields();
    const std::vector<Field>& Fields() const;

    // Python ==: True == 1 and False == 0; containers compare item by item.
    friend bool operator==(const Json& Left, const Json& Right);
    friend bool operator!=(const Json& Left, const Json& Right) { return !(Left == Right); }

    // Text exactly as Python's json.dump(data, indent=2, ensure_ascii=False) writes it.
    std::string Dump(int Indent = 2) const;
    static Json Parse(const std::string& Text);

private:
    void DumpTo(std::string& Out, int Indent, int Level) const;

    Kind KindValue = Kind::Null;
    bool BoolValue = false;
    int64_t IntValue = 0;
    std::string StringValue;
    std::vector<Json> ArrayValue;
    std::vector<Field> ObjectValue;
};

// A JSON string literal with Python's escaping rules.
std::string JsonQuote(const std::string& Text);

}  // namespace Citu
