// =============================================================================
// Phase 1 Code/Shared/Json.cpp  -  building, comparing, writing and reading JSON values
// =============================================================================
#include "Json.hpp"

#include <cstdio>
#include <stdexcept>

namespace Citu {

// ---- construction -------------------------------------------------------------
Json Json::MakeArray() { Json Result; Result.KindValue = Kind::Array; return Result; }
Json Json::MakeObject() { Json Result; Result.KindValue = Kind::Object; return Result; }

Json Json::Object(std::vector<Field> Items) {
    Json Result = MakeObject();
    for (auto& Item : Items) Result.Set(Item.first, std::move(Item.second));
    return Result;
}

Json Json::Array(std::vector<Json> Items) {
    Json Result = MakeArray();
    Result.ArrayValue = std::move(Items);
    return Result;
}

// ---- values ---------------------------------------------------------------------
bool Json::AsBool() const {
    switch (KindValue) {
        case Kind::Bool: return BoolValue;
        case Kind::Int: return IntValue != 0;
        case Kind::String: return !StringValue.empty();
        case Kind::Array: return !ArrayValue.empty();
        case Kind::Object: return !ObjectValue.empty();
        default: return false;
    }
}

int64_t Json::AsInt() const {
    if (KindValue == Kind::Bool) return BoolValue ? 1 : 0;
    if (KindValue == Kind::Int) return IntValue;
    throw std::runtime_error("json: not a number");
}

const std::string& Json::AsString() const {
    if (KindValue != Kind::String) throw std::runtime_error("json: not a string");
    return StringValue;
}

// ---- arrays ---------------------------------------------------------------------
size_t Json::Size() const {
    if (KindValue == Kind::Array) return ArrayValue.size();
    if (KindValue == Kind::Object) return ObjectValue.size();
    return 0;
}

Json& Json::operator[](size_t Index) { return ArrayValue.at(Index); }
const Json& Json::operator[](size_t Index) const { return ArrayValue.at(Index); }

void Json::Push(Json Value) {
    if (KindValue == Kind::Null) KindValue = Kind::Array;
    ArrayValue.push_back(std::move(Value));
}

std::vector<Json>& Json::Items() { return ArrayValue; }
const std::vector<Json>& Json::Items() const { return ArrayValue; }

// ---- objects --------------------------------------------------------------------
bool Json::Has(const std::string& Key) const { return Find(Key) != nullptr; }

const Json* Json::Find(const std::string& Key) const {
    for (const auto& Item : ObjectValue)
        if (Item.first == Key) return &Item.second;
    return nullptr;
}

Json& Json::operator[](const std::string& Key) {
    if (KindValue == Kind::Null) KindValue = Kind::Object;
    for (auto& Item : ObjectValue)
        if (Item.first == Key) return Item.second;
    ObjectValue.emplace_back(Key, Json());
    return ObjectValue.back().second;
}

const Json& Json::operator[](const std::string& Key) const {
    const Json* Found = Find(Key);
    if (!Found) throw std::runtime_error("json: missing key '" + Key + "'");
    return *Found;
}

void Json::Set(const std::string& Key, Json Value) { (*this)[Key] = std::move(Value); }

void Json::Erase(const std::string& Key) {
    for (auto It = ObjectValue.begin(); It != ObjectValue.end(); ++It)
        if (It->first == Key) { ObjectValue.erase(It); return; }
}

std::vector<Json::Field>& Json::Fields() { return ObjectValue; }
const std::vector<Json::Field>& Json::Fields() const { return ObjectValue; }

// ---- comparison (Python semantics) ------------------------------------------------
bool operator==(const Json& Left, const Json& Right) {
    bool LeftNumber = Left.KindValue == Json::Kind::Bool || Left.KindValue == Json::Kind::Int;
    bool RightNumber = Right.KindValue == Json::Kind::Bool || Right.KindValue == Json::Kind::Int;
    if (LeftNumber && RightNumber) return Left.AsInt() == Right.AsInt();
    if (Left.KindValue != Right.KindValue) return false;
    switch (Left.KindValue) {
        case Json::Kind::Null: return true;
        case Json::Kind::String: return Left.StringValue == Right.StringValue;
        case Json::Kind::Array: return Left.ArrayValue == Right.ArrayValue;
        case Json::Kind::Object: {
            if (Left.ObjectValue.size() != Right.ObjectValue.size()) return false;
            for (const auto& Item : Left.ObjectValue) {
                const Json* Other = Right.Find(Item.first);
                if (!Other || !(Item.second == *Other)) return false;
            }
            return true;
        }
        default: return false;
    }
}

// ---- writing ----------------------------------------------------------------------
std::string JsonQuote(const std::string& Text) {
    std::string Out = "\"";
    for (unsigned char Char : Text) {
        switch (Char) {
            case '"': Out += "\\\""; break;
            case '\\': Out += "\\\\"; break;
            case '\n': Out += "\\n"; break;
            case '\r': Out += "\\r"; break;
            case '\t': Out += "\\t"; break;
            case '\b': Out += "\\b"; break;
            case '\f': Out += "\\f"; break;
            default:
                if (Char < 0x20) {
                    char Buffer[8];
                    std::snprintf(Buffer, sizeof Buffer, "\\u%04x", Char);
                    Out += Buffer;
                } else {
                    Out += static_cast<char>(Char);   // UTF-8 passes through (ensure_ascii=False)
                }
        }
    }
    return Out + "\"";
}

std::string Json::Dump(int Indent) const {
    std::string Out;
    DumpTo(Out, Indent, 0);
    return Out;
}

void Json::DumpTo(std::string& Out, int Indent, int Level) const {
    auto NewLine = [&](int Depth) {
        if (Indent < 0) return;
        Out += "\n";
        Out.append(static_cast<size_t>(Indent * Depth), ' ');
    };
    switch (KindValue) {
        case Kind::Null: Out += "null"; return;
        case Kind::Bool: Out += BoolValue ? "true" : "false"; return;
        case Kind::Int: Out += std::to_string(IntValue); return;
        case Kind::String: Out += JsonQuote(StringValue); return;
        case Kind::Array:
            if (ArrayValue.empty()) { Out += "[]"; return; }
            Out += "[";
            for (size_t Index = 0; Index < ArrayValue.size(); ++Index) {
                if (Index) Out += ",";
                NewLine(Level + 1);
                ArrayValue[Index].DumpTo(Out, Indent, Level + 1);
            }
            NewLine(Level);
            Out += "]";
            return;
        case Kind::Object:
            if (ObjectValue.empty()) { Out += "{}"; return; }
            Out += "{";
            for (size_t Index = 0; Index < ObjectValue.size(); ++Index) {
                if (Index) Out += ",";
                NewLine(Level + 1);
                Out += JsonQuote(ObjectValue[Index].first);
                Out += Indent >= 0 ? ": " : ":";
                ObjectValue[Index].second.DumpTo(Out, Indent, Level + 1);
            }
            NewLine(Level);
            Out += "}";
            return;
    }
}

// ---- reading (used by the IDE for request bodies) ------------------------------------
namespace {

class JsonReader {
public:
    explicit JsonReader(const std::string& Text) : Text(Text) {}

    Json ReadDocument() {
        Json Value = ReadValue();
        SkipSpace();
        if (Position != Text.size()) Fail("trailing characters");
        return Value;
    }

private:
    const std::string& Text;
    size_t Position = 0;

    [[noreturn]] void Fail(const char* What) {
        throw std::runtime_error(std::string("json: ") + What + " at offset " + std::to_string(Position));
    }
    void SkipSpace() {
        while (Position < Text.size() && std::string(" \n\r\t").find(Text[Position]) != std::string::npos) ++Position;
    }
    bool Accept(char Wanted) {
        SkipSpace();
        if (Position < Text.size() && Text[Position] == Wanted) { ++Position; return true; }
        return false;
    }
    void Expect(char Wanted) { if (!Accept(Wanted)) Fail("unexpected character"); }

    static void AppendUtf8(std::string& Out, uint32_t CodePoint) {
        if (CodePoint < 0x80) { Out += static_cast<char>(CodePoint); return; }
        if (CodePoint < 0x800) {
            Out += static_cast<char>(0xC0 | (CodePoint >> 6));
        } else if (CodePoint < 0x10000) {
            Out += static_cast<char>(0xE0 | (CodePoint >> 12));
            Out += static_cast<char>(0x80 | ((CodePoint >> 6) & 0x3F));
        } else {
            Out += static_cast<char>(0xF0 | (CodePoint >> 18));
            Out += static_cast<char>(0x80 | ((CodePoint >> 12) & 0x3F));
            Out += static_cast<char>(0x80 | ((CodePoint >> 6) & 0x3F));
        }
        Out += static_cast<char>(0x80 | (CodePoint & 0x3F));
    }
    uint32_t ReadHex4() {
        if (Position + 4 > Text.size()) Fail("short \\u escape");
        uint32_t Value = static_cast<uint32_t>(std::stoul(Text.substr(Position, 4), nullptr, 16));
        Position += 4;
        return Value;
    }
    std::string ReadString() {
        Expect('"');
        std::string Out;
        while (true) {
            if (Position >= Text.size()) Fail("unterminated string");
            char Char = Text[Position++];
            if (Char == '"') return Out;
            if (Char != '\\') { Out += Char; continue; }
            if (Position >= Text.size()) Fail("bad escape");
            char Escape = Text[Position++];
            switch (Escape) {
                case 'n': Out += '\n'; break;
                case 't': Out += '\t'; break;
                case 'r': Out += '\r'; break;
                case 'b': Out += '\b'; break;
                case 'f': Out += '\f'; break;
                case '/': case '\\': case '"': Out += Escape; break;
                case 'u': {
                    uint32_t CodePoint = ReadHex4();
                    if (CodePoint >= 0xD800 && CodePoint < 0xDC00 && Position + 6 <= Text.size() &&
                        Text[Position] == '\\' && Text[Position + 1] == 'u') {
                        Position += 2;
                        CodePoint = 0x10000 + ((CodePoint - 0xD800) << 10) + (ReadHex4() - 0xDC00);
                    }
                    AppendUtf8(Out, CodePoint);
                    break;
                }
                default: Fail("bad escape");
            }
        }
    }
    Json ReadValue() {
        SkipSpace();
        if (Position >= Text.size()) Fail("unexpected end");
        char Char = Text[Position];
        if (Char == '{') {
            ++Position;
            Json Result = Json::MakeObject();
            if (Accept('}')) return Result;
            do {
                SkipSpace();
                std::string Key = ReadString();
                Expect(':');
                Result.Set(Key, ReadValue());
            } while (Accept(','));
            Expect('}');
            return Result;
        }
        if (Char == '[') {
            ++Position;
            Json Result = Json::MakeArray();
            if (Accept(']')) return Result;
            do { Result.Push(ReadValue()); } while (Accept(','));
            Expect(']');
            return Result;
        }
        if (Char == '"') return Json(ReadString());
        if (Text.compare(Position, 4, "true") == 0) { Position += 4; return Json(true); }
        if (Text.compare(Position, 5, "false") == 0) { Position += 5; return Json(false); }
        if (Text.compare(Position, 4, "null") == 0) { Position += 4; return Json(); }
        size_t Start = Position;
        if (Text[Position] == '-') ++Position;
        while (Position < Text.size() && isdigit(static_cast<unsigned char>(Text[Position]))) ++Position;
        if (Position == Start) Fail("unexpected character");
        return Json(std::stoll(Text.substr(Start, Position - Start)));
    }
};

}  // namespace

Json Json::Parse(const std::string& Text) { return JsonReader(Text).ReadDocument(); }

}  // namespace Citu
