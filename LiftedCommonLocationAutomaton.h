#ifndef HELLO_MODULE_LIFTED_COMMON_LOCATION_AUTOMATON_H
#define HELLO_MODULE_LIFTED_COMMON_LOCATION_AUTOMATON_H

#include "CommonLocationAutomaton.h"
#include "ControlCompatibilityAutomaton.h"

namespace hello_module {

enum class LiftStatus {
  SupportedUnderTreeContract, Unknown, Unsupported, InvalidInput,
  IncompatibleNamespace, IncompatibleConfiguration, ContractConflict
};
enum class LiftPhase { Shared, Split };
enum class PendingSide { None, Left, Right };
struct PendingChild {
  PendingSide Side = PendingSide::None;
  automata::SymbolID Symbol = automata::SymbolID(0); // Canonical child, not raw/pair.
};
struct LiftStateTag;
using LiftStateID = automata::ID<LiftStateTag>;
struct LiftState {
  LiftPhase Phase;
  RawHistoryStateID Left;
  RawHistoryStateID Right;
  automata::ProductStateID K;
  PendingChild Pending;
  std::map<PairSymbolID, LiftStateID> Transitions;
};
struct LiftPairQueryResult {
  PairWordStatus Status = PairWordStatus::InvalidInput;
  std::string Reason;
  llvm::Optional<bool> Accepted; // Only a valid query supplies a Boolean.
  std::unique_ptr<PairWord> Witness; // One accepted serialization, when present.
};
struct LiftedCommonLocationGraph {
  LiftedCommonLocationGraph(const CommonLocationGraph &K,
      const RawHistoryGraph &Left, const RawHistoryGraph &Right)
      : LeftStructural(K.LeftSource), RightStructural(K.RightSource), Roots(K.Roots),
        Precision(K.Precision), Overlap(K.Overlap), OriginalK(*K.Paths),
        EmptyReason(K.EmptyReason), LeftRaw(Left), RightRaw(Right) {}
  StructuralAccessGraph LeftStructural;
  StructuralAccessGraph RightStructural;
  RootComparisonContext Roots;
  CommonLocationPrecision Precision;
  llvm::Optional<CommonByteInterval> Overlap;
  automata::ProductDFA OriginalK; // Retains selected entries and separate components.
  EmptyCommonLocationReason EmptyReason;
  RawHistoryGraph LeftRaw;  // Prefix/domain only; no H ordering or Returning.
  RawHistoryGraph RightRaw;
  std::shared_ptr<const PairEncodingNamespace> Encoding;
  // Binding provenance only, not an extra spatial equality/order conclusion.
  llvm::Optional<DynamicInvocationContext> BindingContext;
  std::vector<LiftState> States;
  std::set<LiftStateID> Accepting;
  LiftStateID Initial = LiftStateID(0);
  // A false result rejects THIS serialization, not necessarily the decoded pair.
  bool acceptsSerialization(const PairWord &) const;
  // Exact search over legal shuffles of these supplied finite words. No depth
  // bound or enumeration of other histories. Failure of an arbitrary schedule
  // is never substituted for this existential pair query.
  LiftPairQueryResult acceptsPair(const RawHistoryWord &Left,
                                 const RawHistoryWord &Right) const;
};
struct LiftedCommonLocationResult {
  LiftStatus Status = LiftStatus::InvalidInput;
  std::vector<std::string> Reasons;
  std::unique_ptr<const LiftedCommonLocationGraph> Graph;
};

// Primary spatial API: the exact Prefix bindings and pair namespace used by H.
// No dynamic-invocation declaration or H order is required for spatial equality.
LiftedCommonLocationResult LiftCommonLocationToPairEncoding(
    const CommonLocationAutomaton &K, const RawHistoryResult &LeftPrefix,
    const RawHistoryResult &RightPrefix,
    std::shared_ptr<const PairEncodingNamespace> Encoding);

// Convenience overload: H is ONLY the exact namespace/source-binding carrier.
// Its accepting set, ordering transitions and LeftReturning graph never prune
// this spatial relation. A successful empty H may have a nonempty spatial lift.
// K and H must refer to valid unchanged LLVM objects that outlive the result.
LiftedCommonLocationResult LiftCommonLocationToPairEncoding(
    const CommonLocationAutomaton &K, const ControlCompatibilityAutomaton &Bindings);

} // namespace hello_module
#endif
