#ifndef HELLO_MODULE_DEPENDENCE_AUTOMATON_H
#define HELLO_MODULE_DEPENDENCE_AUTOMATON_H

#include "LiftedCommonLocationAutomaton.h"

namespace hello_module {

enum class DependenceAutomatonStatus {
  SupportedAbstractCandidateRelation, Unknown, Unsupported, InvalidInput,
  IncompatibleNamespace, IncompatibleBindings, IncompatibleConfiguration,
  ContractConflict
};
enum class DependencePrecision { PredicateAbstractedOrderedCommonLocations };
struct DependenceStateTag;
using DependenceStateID = automata::ID<DependenceStateTag>;
struct DependenceState {
  HStateID H;
  LiftStateID Spatial;
  std::map<PairSymbolID, DependenceStateID> Transitions;
};
struct DependencePairQueryResult {
  PairWordStatus Status = PairWordStatus::InvalidInput;
  std::string Reason;
  llvm::Optional<bool> Accepted;
  // One common accepted serialization, never a concrete execution witness.
  std::unique_ptr<PairWord> Witness;
};
struct DependenceGraph {
  DependenceGraph(const HGraph &H, const LiftedCommonLocationGraph &K)
      : HSource(H), SpatialSource(K), Occurrence(H.Context), Encoding(H.Encoding) {}
  HGraph HSource;
  LiftedCommonLocationGraph SpatialSource;
  // H alone supplies occurrence scope. SameRoot, tree assumptions, byte overlap,
  // K precision and selected-entry metadata remain in SpatialSource unchanged.
  DynamicInvocationContext Occurrence;
  HStatus OrderingCoverage = HStatus::SupportedPredicateAbstractModel;
  LiftStatus SpatialCoverage = LiftStatus::SupportedUnderTreeContract;
  DependencePrecision Precision = DependencePrecision::PredicateAbstractedOrderedCommonLocations;
  std::shared_ptr<const PairEncodingNamespace> Encoding;
  std::vector<DependenceState> States;
  std::set<DependenceStateID> Accepting;
  DependenceStateID Initial = DependenceStateID(0);
  bool acceptsSerialization(const PairWord &) const;
  // Searches legal shuffles of exactly these finite histories in THIS product.
  // No recursion bound and no enumeration of unrelated histories.
  DependencePairQueryResult acceptsPair(const RawHistoryWord &Left,
                                      const RawHistoryWord &Right) const;
};
class DependenceAutomaton {
public:
  DependenceAutomatonStatus Status = DependenceAutomatonStatus::InvalidInput;
  std::vector<std::string> Reasons;
  std::unique_ptr<const DependenceGraph> Graph;
};

// Standalone abstract ordered common-location candidate relation. This does not
// classify dependence/independence and does not filter read/read or self pairs.
// Failed operands stay graphless even if the other operand has an empty language.
// LLVM objects referenced by source snapshots must remain alive and unchanged.
DependenceAutomaton ConstructDependenceDFA(
    const ControlCompatibilityAutomaton &H,
    const LiftedCommonLocationResult &Spatial);

} // namespace hello_module
#endif
