#include "AccessAutomaton.h"

#include "llvm/IR/Instructions.h"
#include "llvm/Support/raw_ostream.h"

#include <algorithm>

namespace hello_module {

automata::DFAOperand MakeAccessDFAOperand(
    const AccessAutomaton &Result, const automata::AlphabetNamespace &Namespace) {
  if (Result.Status == AccessAutomatonStatus::Unsupported) {
    std::string Reason = Result.Message;
    for (const auto &Entry : Result.Reasons)
      Reason += "; " + Entry.Message;
    return automata::DFAOperand::unsupported(Reason);
  }
  if (Result.Status != AccessAutomatonStatus::SupportedAbstractModel || !Result.Graph)
    return automata::DFAOperand::invalid(Result.Message.empty()
        ? "invalid/missing access graph" : Result.Message);
  return automata::DFAOperand::fromDFA(Result.Graph->DFA, Namespace);
}

AccessAutomaton BuildAccessAutomaton(const RecursiveControlAutomaton &Control,
                                    const llvm::Instruction &R) {
  AccessAutomaton Result;
  Result.Reference = &R;
  if (Control.Status == ControlAutomatonStatus::Unsupported) {
    Result.Status = AccessAutomatonStatus::Unsupported;
    Result.Message = "control input is Unsupported; no access graph";
    Result.Reasons = Control.Reasons;
    return Result;
  }
  if (!Control.Graph) {
    Result.Message = "supported control input has no graph";
    return Result;
  }
  if (!llvm::isa<llvm::LoadInst>(R) && !llvm::isa<llvm::StoreInst>(R)) {
    Result.Message = "reference must be LoadInst or StoreInst";
    return Result;
  }
  const auto &C = *Control.Graph;
  llvm::Optional<automata::NFAStateID> Before;
  for (std::size_t Index = 0; Index < C.Points.size(); ++Index) {
    const auto &Point = C.Points[Index];
    if (Point.Instruction != &R)
      continue;
    if (Before || Point.Block != R.getParent() ||
        Point.Function != R.getFunction() || !Point.Identifier ||
        std::none_of(C.Entries.begin(), C.Entries.end(), [&](const ControlEntry &E) {
          return E.Function == R.getFunction();
        })) {
      Result.Message = "reference has inconsistent or duplicate control provenance";
      return Result;
    }
    Before = automata::NFAStateID(Index);
  }
  if (!Before) {
    Result.Message = "reference is outside recorded control instruction provenance";
    return Result;
  }
  std::set<automata::DFAStateID> Accepting;
  for (std::size_t Index = 0; Index < C.DFA.states().size(); ++Index)
    if (C.DFA.states()[Index].Members.count(*Before))
      Accepting.insert(automata::DFAStateID(Index));
  Result.Graph.reset(new AccessGraph{C.DFA.withAcceptingStates(Accepting),
      C.Points, C.Entries, C.Invocations, &R, *Before});
  Result.Status = AccessAutomatonStatus::SupportedAbstractModel;
  Result.Message = "potential ancestry reaching this instruction; not memory addresses";
  return Result;
}

void PrintAccessAutomaton(const AccessAutomaton &Result, llvm::raw_ostream &Out) {
  if (!Result.Graph) {
    Out << (Result.Status == AccessAutomatonStatus::Unsupported ? "Unsupported" : "InvalidInput")
        << " (no graph): " << Result.Message << '\n';
    for (const auto &Reason : Result.Reasons) {
      Out << "  reason: " << Reason.Message << " at ";
      Reason.Instruction->print(Out);
      Out << '\n';
    }
    return;
  }
  const auto &G = *Result.Graph;
  Out << "SupportedAbstractModel Before=" << G.Before.Value
      << " DFA=" << G.DFA.states().size() << " accepting";
  for (auto State : G.DFA.acceptingStates())
    Out << ' ' << State.Value;
  if (G.DFA.acceptingStates().empty())
    Out << " (empty reachability language in supported abstract model)";
  Out << '\n';
  Out << "  symbols";
  for (auto Symbol : G.DFA.symbols())
    Out << ' ' << Symbol.Value;
  Out << '\n';
  for (const auto &Entry : G.Entries) {
    Out << "  entry " << Entry.Name << " function ";
    Entry.Function->printAsOperand(Out, false);
    Out << " dfa=" << G.DFA.entries().at(Entry.Name).Value << '\n';
  }
  for (const auto &Invocation : G.Invocations)
    Out << "  invocation " << Invocation.Invocation.ID
        << " entry=" << Invocation.EntryName << " dfa=" << Invocation.Initial.Value << '\n';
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
