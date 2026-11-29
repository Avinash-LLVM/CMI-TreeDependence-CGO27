#ifndef HELLO_MODULE_CONDITIONAL_HAZARDS_H
#define HELLO_MODULE_CONDITIONAL_HAZARDS_H
#include "DependenceCheck.h"
namespace hello_module {
struct CoverageGap {
  const llvm::Instruction *Instruction;
  std::string Reason;
};
struct HazardDirection { const llvm::Instruction *Before; const llvm::Instruction *After; };
struct PlannedHazardPair {
  const llvm::Instruction *First;
  const llvm::Instruction *Second;
  std::vector<HazardDirection> Directions;
};
struct HazardPairPlan {
  RecursiveSCC SCC;
  InstructionIdentifiers IDs; // Complete module provenance, not execution order.
  MemoryReferences References;
  std::vector<PlannedHazardPair> Pairs;
  std::vector<CoverageGap> Gaps;
};
struct HazardPlanResult {
  std::vector<std::string> Reasons;
  std::unique_ptr<const HazardPairPlan> Plan; // Null means invalid input.
};
HazardPlanResult PlanHazardPairs(const RecursiveSCC &, const InstructionIdentifiers &);

// One explicit intended scope shared by ALL directional results. Pair namespaces
// differ with endpoint roles; the original raw and structural namespaces do not.
struct HazardQueryScope {
  std::string Entry;
  DynamicInvocationContext Occurrence;
  RootComparisonContext Roots;
  TreeModelConfig Tree;
  std::shared_ptr<const RawCallSymbolNamespace> Calls;
};
struct DirectionalCheck {
  HazardDirection Direction;
  std::shared_ptr<const DependenceCheckResult> Result;
};
enum class PotentialConflictKind { RAW, WAR, WAW };
enum class ConditionalHazardStatus { PotentialConflict, NoCandidateUnderModel, Unknown, ReadOnlyNoWrites };
struct CandidateDirection {
  HazardDirection Direction;
  PotentialConflictKind Kind;
  std::shared_ptr<const DependenceCheckResult> Checked; // Exact abstract certificate/scope.
};
struct ConditionalPairReport {
  PlannedHazardPair Pair;
  ConditionalHazardStatus Status = ConditionalHazardStatus::Unknown;
  std::vector<CandidateDirection> Candidates;
  std::vector<DirectionalCheck> Inputs; // Retain explicit upstream statuses/reasons.
  std::vector<std::string> Reasons;
};
struct ConditionalHazardReport {
  ConditionalHazardStatus Status = ConditionalHazardStatus::Unknown;
  HazardQueryScope Scope;
  DependencePrecision Precision = DependencePrecision::PredicateAbstractedOrderedCommonLocations;
  std::unique_ptr<const HazardPairPlan> Plan;
  std::vector<ConditionalPairReport> Pairs;
  std::vector<std::string> Reasons;
  bool CoverageComplete = false;
};
// Read-only aggregation, never constructs missing directional analyses. Canonical
// checks reject stale/forged success. Inputs' LLVM objects must outlive results.
ConditionalHazardReport ReportConditionalHazards(const HazardPlanResult &,
    const HazardQueryScope &, const std::vector<DirectionalCheck> &);
} // namespace hello_module
#endif
