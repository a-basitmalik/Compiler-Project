// =============================================================================
// Phase 6 Code/Assembler.cpp
// =============================================================================
#include "Assembler.hpp"

#include <cctype>
#include <climits>

#include "../Phase 1 Code/Shared/CituError.hpp"
#include "../Phase 1 Code/Shared/TextUtils.hpp"
#include "Cvm.hpp"

namespace Citu {

// ---- small text helpers ---------------------------------------------------------------------
static bool IsSpace(char C) { return C == ' ' || C == '\t' || C == '\r' || C == '\n' || C == '\f' || C == '\v'; }
static bool IsNameStart(unsigned char C) { return std::isalpha(C) || C == '_' || C == '.' || C == '$' || C >= 0x80; }
static bool IsNameChar(unsigned char C) { return IsNameStart(C) || std::isdigit(C); }

// Length of the NAME ([A-Za-z_.$][\w.$]*) starting at Text[At], or 0.
static size_t NameLength(const std::string& Text, size_t At) {
    if (At >= Text.size() || !IsNameStart(static_cast<unsigned char>(Text[At]))) return 0;
    size_t End = At + 1;
    while (End < Text.size() && IsNameChar(static_cast<unsigned char>(Text[End]))) End++;
    return End - At;
}
static bool IsWholeName(const std::string& Text) { return !Text.empty() && NameLength(Text, 0) == Text.size(); }

static int EscapeValue(char C) {
    switch (C) {
        case 'n': return 10;
        case 't': return 9;
        case '"': return 34;
        case '\\': return 92;
        case '0': return 0;
        case '\'': return 39;
        default: return -1;
    }
}

// Python int(text, 0) for  -?(0x[0-9A-Fa-f]+|\d+)  ; false when the text is not a number.
static bool ParseNumber(const std::string& Text, int64_t& Value, bool& TooBig) {
    TooBig = false;
    size_t At = 0;
    bool Negative = false;
    if (At < Text.size() && Text[At] == '-') { Negative = true; At++; }
    int Base = 10;
    if (Text.compare(At, 2, "0x") == 0) { Base = 16; At += 2; }
    if (At >= Text.size()) return false;
    if (Base == 10 && Text[At] == '0' && At + 1 < Text.size()) return false;      // int("007", 0) is an error
    __int128 Result = 0;
    for (; At < Text.size(); ++At) {
        char C = Text[At];
        int Digit = std::isdigit(static_cast<unsigned char>(C)) ? C - '0'
                    : (Base == 16 && std::isxdigit(static_cast<unsigned char>(C))) ? std::tolower(C) - 'a' + 10 : -1;
        if (Digit < 0) return false;
        Result = Result * Base + Digit;
        if (Result > static_cast<__int128>(INT64_MAX)) TooBig = true;
    }
    Value = static_cast<int64_t>(Negative ? -Result : Result);
    return true;
}

std::string StripAsmComment(const std::string& Line) {
    bool Quote = false;
    for (size_t Index = 0; Index < Line.size();) {
        char C = Line[Index];
        if (C == '\\' && Quote) { Index += 2; continue; }
        if (C == '"') Quote = !Quote;
        else if (C == ';' && !Quote) return Line.substr(0, Index);
        Index++;
    }
    return Line;
}

std::vector<std::string> SplitAsmOperands(const std::string& Text) {
    std::vector<std::string> Parts;
    std::string Current;
    bool Quote = false;
    for (size_t Index = 0; Index < Text.size();) {
        char C = Text[Index];
        if (C == '\\' && Quote) {
            Current += Text.substr(Index, 2);
            Index += 2;
            continue;
        }
        if (C == '"') Quote = !Quote;
        if (C == ',' && !Quote) {
            Parts.push_back(Strip(Current));
            Current.clear();
        } else {
            Current += C;
        }
        Index++;
    }
    if (!Strip(Current).empty()) Parts.push_back(Strip(Current));
    return Parts;
}

Bytes ParseAsmString(const std::string& Text, int Line) {
    if (Text.size() < 2 || Text.front() != '"' || Text.back() != '"')
        throw AssemblerError("expected a quoted string, got " + Text, Line);
    std::string Body = Text.substr(1, Text.size() - 2);
    Bytes Out;
    for (size_t Index = 0; Index < Body.size();) {
        char C = Body[Index];
        if (C != '\\') {
            Out.push_back(static_cast<uint8_t>(C));
            Index++;
            continue;
        }
        std::string Next = Body.substr(Index + 1, 1);
        if (Next == "x") {
            std::string Digits = Body.substr(Index + 2, 2);
            if (Digits.size() != 2 || !std::isxdigit(static_cast<unsigned char>(Digits[0])) ||
                !std::isxdigit(static_cast<unsigned char>(Digits[1])))
                throw AssemblerError("bad \\x escape", Line);
            Out.push_back(static_cast<uint8_t>(std::stoi(Digits, nullptr, 16)));
            Index += 4;
            continue;
        }
        if (Next.empty() || EscapeValue(Next[0]) < 0) throw AssemblerError("unknown escape \\" + Next, Line);
        Out.push_back(static_cast<uint8_t>(EscapeValue(Next[0])));
        Index += 2;
    }
    return Out;
}

// ---- statements ---------------------------------------------------------------------------
std::vector<Assembler::Statement> Assembler::SplitStatements(const std::string& Source) const {
    std::vector<Statement> Out;
    int Number = 0;
    for (const std::string& Raw : SplitLines(Source)) {
        Statement Entry;
        Entry.Line = ++Number;
        std::string Text = RightStrip(StripAsmComment(Raw));
        while (true) {                                          // labels:  \s*NAME\s*:
            size_t At = 0;
            while (At < Text.size() && IsSpace(Text[At])) At++;
            size_t Length = NameLength(Text, At);
            if (!Length) break;
            size_t After = At + Length;
            while (After < Text.size() && IsSpace(Text[After])) After++;
            if (After >= Text.size() || Text[After] != ':') break;
            Entry.Labels.push_back(Text.substr(At, Length));
            Text = Text.substr(After + 1);
        }
        Text = Strip(Text);
        if (!Text.empty()) {
            size_t End = 0;
            while (End < Text.size() && !IsSpace(Text[End])) End++;
            Entry.Op = Text.substr(0, End);
            Entry.Rest = Strip(Text.substr(End));
        }
        Out.push_back(Entry);
    }
    return Out;
}

ObjectSymbol& Assembler::SymbolNamed(const std::string& Name) {
    auto Found = SymbolIndex.find(Name);
    if (Found == SymbolIndex.end()) {
        Found = SymbolIndex.emplace(Name, Object.Symbols.size()).first;
        ObjectSymbol Symbol;
        Symbol.Name = Name;
        Object.Symbols.push_back(Symbol);
    }
    return Object.Symbols[Found->second];
}

Assembler::Operand Assembler::ParseOperand(const std::string& Raw, int Line) const {
    std::string Text = Strip(Raw);
    auto Bad = [&]() { return AssemblerError("bad operand '" + Raw + "'", Line); };
    Operand Out;
    bool TooBig = false;
    if (!Text.empty() && (Text[0] == '-' || std::isdigit(static_cast<unsigned char>(Text[0])))) {
        if (!ParseNumber(Text, Out.Value, TooBig)) throw Bad();
        if (TooBig) throw AssemblerError("constant " + Text + " does not fit in 32 bits (CVM ints are 32-bit)", Line);
        return Out;
    }
    if (Text.size() >= 3 && Text.front() == '\'' && Text.back() == '\'') {      // 'A' or '\n'
        std::u32string Inner = DecodeUtf8(Text.substr(1, Text.size() - 2));
        if (Inner.size() == 1 && Inner[0] != '\n') { Out.Value = Inner[0]; return Out; }
        if (Inner.size() == 2 && Inner[0] == '\\' && Inner[1] < 128 && EscapeValue(static_cast<char>(Inner[1])) >= 0) {
            Out.Value = EscapeValue(static_cast<char>(Inner[1]));
            return Out;
        }
        throw Bad();
    }
    size_t Length = NameLength(Text, 0);
    if (!Length) throw Bad();
    Out.Symbol = Text.substr(0, Length);
    size_t At = Length;
    while (At < Text.size() && IsSpace(Text[At])) At++;
    if (At == Text.size()) return Out;
    char Sign = Text[At];
    if (Sign != '+' && Sign != '-') throw Bad();
    At++;
    while (At < Text.size() && IsSpace(Text[At])) At++;
    std::string Offset = Text.substr(At);
    if (Offset.empty() || Offset[0] == '-' || !ParseNumber(Offset, Out.Value, TooBig)) throw Bad();
    if (TooBig) throw AssemblerError("constant " + Offset + " does not fit in 32 bits (CVM ints are 32-bit)", Line);
    if (Sign == '-') Out.Value = -Out.Value;
    return Out;
}

static int SectionOf(const std::string& Op) {
    if (Op == ".text") return SectionText;
    if (Op == ".rodata") return SectionRodata;
    if (Op == ".bss") return SectionBss;
    return 0;
}

static int64_t PythonModulo(int64_t Value, int64_t Divisor) {
    int64_t Result = Value % Divisor;
    if (Result != 0 && ((Result < 0) != (Divisor < 0))) Result += Divisor;
    return Result;
}

int64_t Assembler::StatementSize(const std::string& Op, const std::string& Rest, int Section, int64_t At, int Line) {
    if (!Op.empty() && Op[0] == '.') {
        std::vector<std::string> Arguments = SplitAsmOperands(Rest);
        if (Op == ".asciz") return static_cast<int64_t>(ParseAsmString(Rest, Line).size()) + 1;
        if (Op == ".byte") return static_cast<int64_t>(Arguments.size());
        if (Op == ".word") return 4 * static_cast<int64_t>(Arguments.size());
        if (Op == ".space") return ParseOperand(Rest, Line).Value;
        if (Op == ".align") {
            int64_t N = ParseOperand(Rest, Line).Value;
            if (N == 0) throw AssemblerError(".align 0", Line);
            return PythonModulo(-At, N);
        }
        if (Op == ".global" || Op == ".extern") return 0;
        throw AssemblerError("unknown directive " + Op, Line);
    }
    const OpcodeInfo* Info = FindOpcode(Upper(Op));
    if (!Info) throw AssemblerError("unknown instruction '" + Op + "'", Line);
    if (Section != SectionText) throw AssemblerError("instruction " + Op + " outside .text", Line);
    return InstructionSize(Info->OperandKinds);
}

ObjectFile Assembler::Assemble(const std::string& Source) {
    std::vector<Statement> Statements = SplitStatements(Source);
    std::map<int, int64_t> Sizes = {{SectionText, 0}, {SectionRodata, 0}, {SectionBss, 0}};

    // pass 1: label positions
    int Section = SectionText;
    for (const Statement& Entry : Statements) {
        for (const std::string& Label : Entry.Labels) {
            ObjectSymbol& Symbol = SymbolNamed(Label);
            if (Symbol.IsDefined()) throw AssemblerError("label '" + Label + "' defined twice", Entry.Line);
            Symbol.Section = static_cast<uint8_t>(Section);
            Symbol.Value = static_cast<uint32_t>(Sizes[Section]);
        }
        if (SectionOf(Entry.Op)) Section = SectionOf(Entry.Op);
        else if (!Entry.Op.empty()) Sizes[Section] += StatementSize(Entry.Op, Entry.Rest, Section, Sizes[Section], Entry.Line);
    }

    // pass 2: bytes and relocations
    Section = SectionText;
    std::map<int, int64_t> Position = {{SectionText, 0}, {SectionRodata, 0}, {SectionBss, 0}};
    std::vector<std::pair<std::string, int>> Exported;
    for (const Statement& Entry : Statements) {
        if (Entry.Op.empty()) continue;
        if (SectionOf(Entry.Op)) {
            Section = SectionOf(Entry.Op);
        } else if (Entry.Op == ".global" || Entry.Op == ".extern") {
            for (const std::string& Name : SplitAsmOperands(Entry.Rest)) {
                if (!IsWholeName(Name)) throw AssemblerError("bad symbol name '" + Name + "'", Entry.Line);
                SymbolNamed(Name).Bind = BindingGlobal;
                if (Entry.Op == ".global") {
                    bool Seen = false;
                    for (const auto& Item : Exported) Seen = Seen || Item.first == Name;
                    if (!Seen) Exported.push_back({Name, Entry.Line});
                }
            }
        } else {
            Position[Section] += EmitStatement(Entry.Op, Entry.Rest, Section, Position[Section], Entry.Line);
        }
    }
    for (const auto& Item : Exported)
        if (!SymbolNamed(Item.first).IsDefined())
            throw AssemblerError(".global '" + Item.first + "' is never defined", Item.second);
    for (ObjectSymbol& Symbol : Object.Symbols)
        if (!Symbol.IsDefined()) Symbol.Bind = BindingGlobal;      // used but not defined here: extern
    Object.BssSize = static_cast<uint32_t>(Position[SectionBss]);
    return Object;
}

int64_t Assembler::EmitStatement(const std::string& Op, const std::string& Rest, int Section, int64_t At, int Line) {
    if (Op[0] == '.') return EmitDirective(Op, Rest, Section, At, Line);
    const OpcodeInfo* Info = FindOpcode(Upper(Op));
    std::vector<std::string> Arguments = SplitAsmOperands(Rest);
    if (Arguments.size() != Info->OperandKinds.size())
        throw AssemblerError(Info->Name + " takes " + std::to_string(Info->OperandKinds.size()) + " operand(s), got " +
                                 std::to_string(Arguments.size()),
                             Line);
    Bytes Out = {Info->Code};
    for (size_t Index = 0; Index < Arguments.size(); ++Index) {
        char Kind = Info->OperandKinds[Index];
        Operand Value = ParseOperand(Arguments[Index], Line);
        if (!Value.Symbol.empty()) {
            if (Kind == 'b') throw AssemblerError(Info->Name + " needs a number, not a symbol", Line);
            AddRelocation(SectionText, At + static_cast<int64_t>(Out.size()), Value.Symbol, Value.Value);
            Value.Value = 0;
        }
        PutBytes(Out, Pack(Kind, Value.Value, Line));
    }
    PutBytes(Object.Text, Out);
    return static_cast<int64_t>(Out.size());
}

int64_t Assembler::EmitDirective(const std::string& Op, const std::string& Rest, int Section, int64_t At, int Line) {
    std::vector<std::string> Arguments = SplitAsmOperands(Rest);
    if (Op == ".space") {
        int64_t N = ParseOperand(Rest, Line).Value;
        if (Section == SectionRodata) Object.Rodata.insert(Object.Rodata.end(), static_cast<size_t>(std::max<int64_t>(N, 0)), 0);
        else if (Section == SectionText) throw AssemblerError(".space is not allowed in .text", Line);
        return N;
    }
    if (Op == ".align") {
        int64_t N = PythonModulo(-At, ParseOperand(Rest, Line).Value);
        if (Section == SectionRodata) Object.Rodata.insert(Object.Rodata.end(), static_cast<size_t>(N), 0);
        else if (Section == SectionText) Object.Text.insert(Object.Text.end(), static_cast<size_t>(N), 0);
        return N;
    }
    if (Section != SectionRodata) throw AssemblerError(Op + " data must be in .rodata", Line);
    Bytes Data;
    if (Op == ".asciz") {
        Data = ParseAsmString(Rest, Line);
        Data.push_back(0);
    } else if (Op == ".byte") {
        for (const std::string& Argument : Arguments) Data.push_back(static_cast<uint8_t>(ParseOperand(Argument, Line).Value & 0xFF));
    } else {                                                       // .word
        for (const std::string& Argument : Arguments) {
            Operand Value = ParseOperand(Argument, Line);
            if (!Value.Symbol.empty()) {
                AddRelocation(SectionRodata, At + static_cast<int64_t>(Data.size()), Value.Symbol, Value.Value);
                Value.Value = 0;
            }
            PutBytes(Data, Pack('i', Value.Value, Line));
        }
    }
    PutBytes(Object.Rodata, Data);
    return static_cast<int64_t>(Data.size());
}

void Assembler::AddRelocation(int Section, int64_t Offset, const std::string& Name, int64_t Addend) {
    SymbolNamed(Name);
    Relocation Fix;
    Fix.Section = static_cast<uint8_t>(Section);
    Fix.Offset = static_cast<uint32_t>(Offset);
    Fix.Symbol = static_cast<uint16_t>(SymbolIndex[Name]);
    Fix.Addend = static_cast<int32_t>(Addend);
    Object.Relocations.push_back(Fix);
}

Bytes Assembler::Pack(char Kind, int64_t Value, int Line) {
    Bytes Out;
    if (Kind == 'b') {
        if (Value < 0 || Value > 255) throw AssemblerError("operand " + std::to_string(Value) + " does not fit in a byte", Line);
        PutU8(Out, static_cast<uint32_t>(Value));
        return Out;
    }
    int64_t Low = Kind == 'i' ? -(int64_t(1) << 31) : 0;
    int64_t High = Kind == 'i' ? (int64_t(1) << 31) : (int64_t(1) << 32);
    if (Value < Low || Value >= High)
        throw AssemblerError("constant " + std::to_string(Value) + " does not fit in 32 bits (CVM ints are 32-bit)", Line);
    PutU32(Out, static_cast<uint32_t>(Value & 0xFFFFFFFF));
    return Out;
}

ObjectFile AssembleText(const std::string& Source, const std::string& ModuleName) {
    return Assembler(ModuleName).Assemble(Source);
}

}  // namespace Citu
