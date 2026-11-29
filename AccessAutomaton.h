#ifndef HELLO_MODULE_ACCESS_AUTOMATON_H
#define HELLO_MODULE_ACCESS_AUTOMATON_H

#include "RecursiveControlAutomaton.h"
#include "DFAIntersection.h"

namespace hello_module {

enum class AccessAutomatonStatus { SupportedAbstractModel, Unsupported, InvalidInput };

struct AccessGraph {
  automata::DFA DFA;
  std::vector<ControlPoint> Points;
  std::vector<ControlEntry> Entries;
  std::vector<InvocationEntry> Invocations;
  const llvm::Instruction *Reference;
  automata::NFAStateID Before;
};

class AccessAutomaton {
public:
  AccessAutomatonStatus Status = AccessAutomatonStatus::InvalidInput;
  const llvm::Instruction *Reference = nullptr;
  std::string Message;
  std::vector<ReturnSummaryReason> Reasons;
  // Only a supported, valid input provides a graph. An empty accepting set in
  // that graph is a valid empty language, distinct from these failure statuses.
  std::unique_ptr<AccessGraph> Graph;
};

// R must be a load/store recorded by Control. Provenance pointers are non-owning
// and remain valid only while the underlying LLVM module remains unchanged.
// Recognizes potential ancestry reaching Before(R), not addresses or equality.
AccessAutomaton BuildAccessAutomaton(const RecursiveControlAutomaton &Control,
                                    const llvm::Instruction &R);
void PrintAccessAutomaton(const AccessAutomaton &Result, llvm::raw_ostream &Out);

// Checked, non-owning adapter for standalone language operations. The caller
// explicitly supplies the interpretation token; this asserts no memory equality.
automata::DFAOperand MakeAccessDFAOperand(
    const AccessAutomaton &Result, const automata::AlphabetNamespace &Namespace);

} // namespace hello_module

#endif // HELLO_MODULE_ACCESS_AUTOMATON_H
