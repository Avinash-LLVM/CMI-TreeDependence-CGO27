#include "RecursiveControlAutomaton.h"

#include "llvm/IR/CFG.h"
#include "llvm/IR/Instructions.h"
#include "llvm/IR/IntrinsicInst.h"
#include "llvm/Support/raw_ostream.h"

#include <algorithm>
#include <cassert>
#include <limits>

namespace hello_module {

RecursiveControlAutomaton BuildRecursiveControlAutomaton(
    const RecursiveSCC &S, const InstructionIdentifiers &Identifiers,
    const NormalReturnSummary &ReturnSummary,
    const ExternalInvocations &Invocations) {
  RecursiveControlAutomaton Result;
  if (ReturnSummary.Completeness == ReturnSummaryCompleteness::Unsupported) {
    Result.Reasons = ReturnSummary.Reasons;
    return Result;
  }
  auto Graph = std::make_unique<AncestryGraph>();
  std::map<const llvm::Instruction *, automata::NFAStateID> Before;
  std::map<const llvm::Function *, automata::NFAStateID> Exits;
  std::map<const llvm::Function *, std::string> EntryNames;
  llvm::DenseSet<const llvm::Function *> Members;
  // First allocate every Before(I) in canonical SCC/module order, then exits.
  for (const auto *F : S.Functions) {
    Members.insert(F);
    for (const auto &BB : *F)
      for (const auto &I : BB) {
        auto ID = Identifiers.find(&I);
        assert(ID != Identifiers.end() && "Missing instruction identifier");
        auto State = Graph->NFA.addState();
        Before.emplace(&I, State);
        Graph->Points.push_back({&I, &BB, F, ID->second});
        Graph->NFA.setAccepting(State);
      }
  }
  for (const auto *F : S.Functions) {
    Exits.emplace(F, Graph->NFA.addState());
    Graph->Points.push_back({nullptr, nullptr, F, llvm::None});
    // Stable entry keys also support unnamed LLVM functions without collisions.
    std::string Name = "function." + std::to_string(Graph->Entries.size());
    Graph->Entries.push_back({F, Name});
    EntryNames.emplace(F, Name);
    Graph->NFA.addEntry(Name, Before.at(&F->getEntryBlock().front()));
  }

  for (const auto *F : S.Functions)
    for (const auto &BB : *F)
      for (const auto &I : BB) {
        auto From = Before.at(&I);
        if (const auto *Call = llvm::dyn_cast<llvm::CallBase>(&I)) {
          const auto *Callee = Call->getCalledFunction();
          // Completeness was established by the normal-return helper's shared
          // supported-subset rules; no new permissive call model is introduced.
          assert(Callee && llvm::isa<llvm::CallInst>(Call));
          bool NoReturn = Call->doesNotReturn() || Callee->doesNotReturn();
          if (Members.count(Callee)) {
            auto InstructionID = Identifiers.find(&I)->second;
            assert(InstructionID <= std::numeric_limits<std::size_t>::max());
            automata::SymbolID Symbol(static_cast<std::size_t>(InstructionID));
            Graph->NFA.addSymbol(Symbol);
            auto Continuation = Before.at(I.getNextNode());
            Graph->Calls.push_back({Call, Callee, Symbol, From, Continuation});
            Graph->NFA.addTransition(
                From, Symbol, Before.at(&Callee->getEntryBlock().front()));
            if (!NoReturn && ReturnSummary.MayReturn.count(Callee))
              Graph->NFA.addEpsilon(From, Continuation);
          } else if (llvm::isa<llvm::DbgInfoIntrinsic>(Call) && !NoReturn) {
            Graph->NFA.addEpsilon(From, Before.at(I.getNextNode()));
          } // Supported outside-SCC noreturn calls have no normal outgoing edge.
        } else if (llvm::isa<llvm::ReturnInst>(I)) {
          if (!F->doesNotReturn())
            Graph->NFA.addEpsilon(From, Exits.at(F));
        } else if (I.isTerminator()) {
          for (const auto *Successor : llvm::successors(&BB))
            Graph->NFA.addEpsilon(From, Before.at(&Successor->front()));
        } else {
          Graph->NFA.addEpsilon(From, Before.at(I.getNextNode()));
        }
      }

  Graph->DFA = automata::determinize(Graph->NFA);
  std::vector<const llvm::CallBase *> OrderedInvocations;
  for (const auto &Entry : Invocations)
    OrderedInvocations.push_back(Entry.first);
  std::sort(OrderedInvocations.begin(), OrderedInvocations.end(),
            [&](const llvm::CallBase *A, const llvm::CallBase *B) {
              return Invocations.find(A)->second.ID < Invocations.find(B)->second.ID;
            });
  for (const auto *Call : OrderedInvocations) {
    const auto &Invocation = Invocations.find(Call)->second;
    const auto &Name = EntryNames.at(Invocation.Callee);
    Graph->Invocations.push_back(
        {Call, Invocation, Name, Graph->DFA.entries().at(Name)});
  }
  Result.Status = ControlAutomatonStatus::SupportedAbstractModel;
  Result.Graph = std::move(Graph);
  return Result;
}

void PrintRecursiveControlAutomaton(const RecursiveControlAutomaton &Result,
                                   const InstructionIdentifiers &Identifiers,
                                   llvm::raw_ostream &Out) {
  if (Result.Status == ControlAutomatonStatus::Unsupported) {
    Out << "Unsupported (no graph)\n";
    for (const auto &Reason : Result.Reasons)
      Out << "  instruction " << Identifiers.lookup(Reason.Instruction)
          << ": " << Reason.Message << '\n';
    return;
  }
  const auto &G = *Result.Graph;
  Out << "SupportedAbstractModel NFA=" << G.NFA.states().size()
      << " DFA=" << G.DFA.states().size() << '\n';
  for (const auto &Entry : G.Entries) {
    Out << "  entry " << Entry.Name << " function ";
    Entry.Function->printAsOperand(Out, false);
    Out << " nfa=" << G.NFA.entries().at(Entry.Name).Value
        << " dfa=" << G.DFA.entries().at(Entry.Name).Value << '\n';
  }
  for (const auto &Entry : G.Invocations)
    Out << "  invocation " << Entry.Invocation.ID << " instruction "
        << Identifiers.lookup(Entry.Call) << " entry=" << Entry.EntryName
        << " dfa=" << Entry.Initial.Value << '\n';
  for (const auto &Call : G.Calls)
    Out << "  call symbol=" << Call.Symbol.Value << " before=" << Call.Before.Value
        << " continuation=" << Call.Continuation.Value << '\n';
  for (std::size_t Index = 0; Index < G.Points.size(); ++Index) {
    const auto &Point = G.Points[Index];
    Out << "  nfa " << Index << " function ";
    Point.Function->printAsOperand(Out, false);
    if (Point.Instruction) {
      Out << " block ";
      Point.Block->printAsOperand(Out, false);
      Out << " Before instruction " << *Point.Identifier;
    } else {
      Out << " synthetic exit";
    }
    Out << " accepting=" << G.NFA.acceptingStates().count(automata::NFAStateID(Index))
        << '\n';
    for (auto Target : G.NFA.states()[Index].Epsilon)
      Out << "    epsilon -> " << Target.Value << '\n';
    for (const auto &Edge : G.NFA.states()[Index].Transitions)
      for (auto Target : Edge.second)
        Out << "    symbol " << Edge.first.Value << " -> " << Target.Value << '\n';
  }
  for (std::size_t Index = 0; Index < G.DFA.states().size(); ++Index) {
    Out << "  dfa " << Index << " accepting="
        << G.DFA.acceptingStates().count(automata::DFAStateID(Index)) << " members";
    for (auto Member : G.DFA.states()[Index].Members)
      Out << ' ' << Member.Value;
    Out << '\n';
    for (const auto &Edge : G.DFA.states()[Index].Transitions)
      Out << "    symbol " << Edge.first.Value << " -> " << Edge.second.Value << '\n';
  }
}

} // namespace hello_module
