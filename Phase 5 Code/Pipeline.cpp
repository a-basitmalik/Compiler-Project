// =============================================================================
// Phase 5 Code/Pipeline.cpp
// =============================================================================
#include "Pipeline.hpp"

#include "../Phase 4 Code/AstOptimizer.hpp"
#include "../Phase 4 Code/OptimizingGenerator.hpp"
#include "../Phase 4 Code/Peephole.hpp"
#include "../Phase 4 Code/Verifier.hpp"
#include "OperandOrder.hpp"
#include "Optimizer1.hpp"
#include "Superinstructions.hpp"

namespace Citu {

IrResult CompileIr(const Json& Program, const std::vector<Symbol>& Symbols, int Level) {
    IrResult Result;
    int PlainStack = 0;
    InstructionList Plain = GenerateCode(Program, Symbols, PlainStack);
    Result.Stages.push_back({"Phase 4 part 1: plain code (-O0)", Plain});
    if (Level == 0) {
        Result.Code = Plain;
        Result.MaxStack = PlainStack;
        return Result;
    }

    InstructionList Code;
    Json Stats;
    int Ignored = 0;
    if (Level < 3) {
        Code = GenerateOptimized(Program, Symbols, Ignored, Stats);
    } else {
        Stats = Json::Object({{"folded", 0}, {"simplified", 0}, {"branches_removed", 0}, {"jumps_threaded", 0},
                              {"jumps_removed", 0}, {"unreachable_removed", 0}, {"unused_decl_removed", 0}});
        AstOptimizer TreeOptimizer;
        Json Tree = TreeOptimizer.OptimizeProgram(Program);
        for (const auto& Stat : TreeOptimizer.Stats.Fields()) Stats.Set(Stat.first, Stat.second);
        OperandOrder Order;
        Tree = Order.ReorderProgram(Tree);                       // Optimizer 2, before code generation
        OptimizingGenerator Generator;
        Generator.SymbolTypes = SymbolTypeMap(Symbols);
        Code = Generator.GenerateProgram(Tree);
        VerifyCode(Code);
        Code = Peephole(Code, Stats);
        Stats.Set("operands_reordered", Order.Swapped);
    }
    Result.Stages.push_back({"Phase 4 part 2: folding, condition jumps, peephole (-O1)", Code});

    Json Report = Json::Object({{"level", Level},
                                {"phase4", Stats},
                                {"sizes", Json::Object({{"plain", static_cast<int64_t>(Plain.size())},
                                                        {"phase4", static_cast<int64_t>(Code.size())}})},
                                {"max_stack", Json::Object({{"plain", PlainStack}})}});
    if (Level >= 2) {
        Json Optimizer1Stats = Json::MakeObject();
        Code = RunOptimizer1(Code, Optimizer1Stats);
        Report.Set("optimizer1", Optimizer1Stats);
        Report["sizes"].Set("optimizer1", static_cast<int64_t>(Code.size()));
        Result.Stages.push_back({"Optimizer 1: machine-independent (-O2)", Code});
    }
    if (Level >= 3) {
        Json Optimizer2Stats = Json::Object({{"operands_reordered", Stats["operands_reordered"]}});
        Stats.Erase("operands_reordered");
        Report["phase4"].Erase("operands_reordered");
        Code = RunOptimizer2(Code, Optimizer2Stats);
        Report.Set("optimizer2", Optimizer2Stats);
        Report["sizes"].Set("optimizer2", static_cast<int64_t>(Code.size()));
        Result.Stages.push_back({"Optimizer 2: machine-dependent, citu-vm-v2 (-O3)", Code});
    }
    int MaxStack = VerifyCode(Code);
    Report["max_stack"].Set("final", MaxStack);
    Report.Set("instructions_before", static_cast<int64_t>(Plain.size()));
    Report.Set("instructions_after", static_cast<int64_t>(Code.size()));
    Result.Code = Code;
    Result.MaxStack = MaxStack;
    Result.Report = Report;
    return Result;
}

}  // namespace Citu
