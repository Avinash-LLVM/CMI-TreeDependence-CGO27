#ifndef HELLO_MODULE_COMMON_LOCATION_AUTOMATON_H
#define HELLO_MODULE_COMMON_LOCATION_AUTOMATON_H

#include "StructuralAccessAutomaton.h"

namespace hello_module {

enum class RootRelationship { Unresolved, SameRoot };
struct RootComparisonContext {
  RootRelationship Relationship = RootRelationship::Unresolved;
  // Caller-supplied declaration, not a conclusion derived from static identities.
  std::string Declaration;
  // Explicitly scope the declared tree contract across BOTH selected entry
  // contexts. Stability separately within traversals does not exclude mutation
  // between them. This is a caller assumption, never inferred from SameRoot.
  bool TreeContractCoversBothContexts = false;
};

enum class CommonLocationStatus {
  SupportedUnderTreeContract, Unknown, Unsupported, InvalidInput,
  IncompatibleConfiguration, ContractConflict
};
enum class EmptyCommonLocationReason {
  None, DisjointByteIntervals, DisjointPathLanguages
};
enum class CommonLocationPrecision { PredicateAbstractedStructuralPaths };

struct CommonByteInterval {
  // Half-open [Begin, End), widened before arithmetic; separate from symbols.
  llvm::APInt Begin;
  llvm::APInt End;
};

struct CommonLocationGraph {
  // Owned snapshots retain both references, assumptions, invocation associations,
  // and independent provenance chains. LLVM objects must still outlive this.
  StructuralAccessGraph LeftSource;
  StructuralAccessGraph RightSource;
  RootComparisonContext Roots;
  CommonLocationPrecision Precision = CommonLocationPrecision::PredicateAbstractedStructuralPaths;
  llvm::Optional<CommonByteInterval> Overlap;
  std::unique_ptr<automata::ProductDFA> Paths;
  EmptyCommonLocationReason EmptyReason = EmptyCommonLocationReason::None;
  bool empty() const { return Paths->acceptingStates().empty(); }
  bool accepts(const automata::Word &Word) const { return Paths->accepts(Word); }
};

class CommonLocationAutomaton {
public:
  CommonLocationStatus Status = CommonLocationStatus::InvalidInput;
  RootComparisonContext Roots;
  std::vector<std::string> Reasons;
  // Present for every success (including empty), absent for every failure.
  std::unique_ptr<CommonLocationGraph> Graph;
};

// Standalone Algorithm-3 spatial candidates for predicate-abstracted structural
// paths under an explicitly declared common root and tree contract. No ordering,
// dynamic execution multiplicity, dependence classification, or pair selection.
CommonLocationAutomaton ConstructKDFA(
    const StructuralAccessResult &Left, const std::string &LeftEntry,
    const StructuralAccessResult &Right, const std::string &RightEntry,
    const RootComparisonContext &Roots);

} // namespace hello_module

#endif // HELLO_MODULE_COMMON_LOCATION_AUTOMATON_H
