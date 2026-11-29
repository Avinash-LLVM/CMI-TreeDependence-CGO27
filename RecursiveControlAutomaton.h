#ifndef HELLO_MODULE_RECURSIVE_CONTROL_AUTOMATON_H
#define HELLO_MODULE_RECURSIVE_CONTROL_AUTOMATON_H

#include "FiniteAutomaton.h"
#include "NormalReturnSummary.h"
#include "llvm/ADT/Optional.h"

#include <memory>

namespace llvm {
class BasicBlock;
class raw_ostream;
} // namespace llvm

namespace hello_module {

enum class ControlAutomatonStatus { SupportedAbstractModel, Unsupported };

struct ControlPoint {
  // A null Instruction denotes a synthetic exit; Block/Identifier are absent.
  const llvm::Instruction *Instruction;
  const llvm::BasicBlock *Block;
  const llvm::Function *Function;
  llvm::Optional<InstructionIdentifier> Identifier;
};

struct ControlEntry {
  const llvm::Function *Function;
  std::string Name;
};

struct RecursiveCallPoint {
  const llvm::CallBase *Call;
  const llvm::Function *Callee;
  automata::SymbolID Symbol;
  automata::NFAStateID Before;
  automata::NFAStateID Continuation;
};

struct InvocationEntry {
  const llvm::CallBase *Call;
  ExternalInvocation Invocation;
  std::string EntryName;
  automata::DFAStateID Initial;
};

struct AncestryGraph {
  automata::NFA NFA;
  automata::DFA DFA;
  // Indexed by original NFA state ID, including unreachable instruction points.
  std::vector<ControlPoint> Points;
  std::vector<ControlEntry> Entries;
  std::vector<RecursiveCallPoint> Calls;
  std::vector<InvocationEntry> Invocations;
};

class RecursiveControlAutomaton {
public:
  ControlAutomatonStatus Status = ControlAutomatonStatus::Unsupported;
  std::vector<ReturnSummaryReason> Reasons;
  // Null for Unsupported: consumers cannot use a partial graph as complete.
  std::unique_ptr<AncestryGraph> Graph;
};

// Inputs must describe the same unchanged module/SCC. ReturnSummary must come
// from ComputeNormalReturnSummary(S); identifiers cover every SCC instruction.
// Only ancestry in the supported predicate-abstracted model is recognized.
RecursiveControlAutomaton BuildRecursiveControlAutomaton(
    const RecursiveSCC &S, const InstructionIdentifiers &Identifiers,
    const NormalReturnSummary &ReturnSummary,
    const ExternalInvocations &Invocations);

void PrintRecursiveControlAutomaton(const RecursiveControlAutomaton &Result,
                                   const InstructionIdentifiers &Identifiers,
                                   llvm::raw_ostream &Out);

} // namespace hello_module

#endif // HELLO_MODULE_RECURSIVE_CONTROL_AUTOMATON_H
