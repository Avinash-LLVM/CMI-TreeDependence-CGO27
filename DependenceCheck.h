#ifndef HELLO_MODULE_DEPENDENCE_CHECK_H
#define HELLO_MODULE_DEPENDENCE_CHECK_H
#include "DependenceAutomaton.h"
namespace hello_module {
enum class DependenceCheckStatus {
  CandidateFound, NoCandidate, Unknown, Unsupported, InvalidInput,
  IncompatibleNamespace, IncompatibleBindings, IncompatibleConfiguration,
  ContractConflict
};
struct CandidatePredecessor {
  DependenceStateID State;
  PairSymbolID Symbol;
};
struct AbstractCandidateCertificate {
  PairWord Encoding;
  DecodedHistoryPair Histories;
  std::vector<DependenceStateID> Path; // Includes initial and accepting states.
};
struct DependenceCheckResult {
  DependenceCheckStatus Status = DependenceCheckStatus::InvalidInput;
  std::vector<std::string> Reasons;
  // Present for BOTH successful outcomes. Retains exact references, entries,
  // occurrence, root/tree declarations, precision and all source provenance.
  std::unique_ptr<const DependenceGraph> Scope;
  std::set<DependenceStateID> Visited;
  std::map<DependenceStateID, CandidatePredecessor> Predecessors;
  std::unique_ptr<const AbstractCandidateCertificate> Certificate;
};
// Finite relation emptiness only. No write filtering or unconditional hazard
// labels. Referenced LLVM objects must remain alive and unchanged.
DependenceCheckResult CheckDependence(const DependenceAutomaton &D);
} // namespace hello_module
#endif
