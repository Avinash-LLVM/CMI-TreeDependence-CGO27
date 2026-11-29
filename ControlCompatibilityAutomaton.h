#ifndef HELLO_MODULE_CONTROL_COMPATIBILITY_AUTOMATON_H
#define HELLO_MODULE_CONTROL_COMPATIBILITY_AUTOMATON_H

#include "PairHistoryEncoding.h"

namespace hello_module {

enum class InvocationRelation { Unresolved, SameDynamicInvocation, DifferentDynamicInvocations };
class DynamicInvocationContext {
public:
  DynamicInvocationContext() = default; // Unresolved, never silently Same.
  static DynamicInvocationContext sameInvocation(const llvm::Function &Entry, const std::string &Declaration);
  static DynamicInvocationContext differentInvocations(const std::string &Reason);
  InvocationRelation relation() const { return Relation; }
  const llvm::Function *entryFunction() const { return Entry; }
  const std::shared_ptr<const std::string> &occurrence() const { return Occurrence; }
  const std::string &description() const { return Description; }
private:
  InvocationRelation Relation = InvocationRelation::Unresolved;
  const llvm::Function *Entry = nullptr;
  // Opaque identity for one declared arbitrary but fixed occurrence, not a site ID.
  std::shared_ptr<const std::string> Occurrence;
  std::string Description;
};
enum class HStatus { SupportedPredicateAbstractModel, Unknown, Unsupported, InvalidInput, IncompatibleNamespace };
enum class HPhase { Shared, Split };
struct HStateTag;
using HStateID = automata::ID<HStateTag>;
struct HEdge {
  HStateID Target;
  const llvm::Function *LocalFunction;
  std::vector<LocalEdgeID> LocalWitness;
};
struct HState {
  HPhase Phase;
  // Separate original raw validator state IDs, never merged membership.
  RawHistoryStateID Left;
  RawHistoryStateID Right;
  std::map<PairSymbolID, HEdge> Transitions;
};
struct HGraph {
  HGraph(const RawHistoryGraph &Left, const RawHistoryGraph &Returning,
         const RawHistoryGraph &Right)
      : LeftPrefix(Left), LeftReturning(Returning), RightPrefix(Right) {}
  DynamicInvocationContext Context;
  std::shared_ptr<const PairEncodingNamespace> Encoding;
  RawHistoryGraph LeftPrefix;
  // Same state IDs as LeftPrefix, including residuals not reachable in Returning
  // mode from the outer entry. Only Split uses this graph.
  RawHistoryGraph LeftReturning;
  RawHistoryGraph RightPrefix;
  std::vector<HState> States;
  std::set<HStateID> Accepting;
  HStateID Initial = HStateID(0);
  bool accepts(const PairWord &Word) const;
};
class ControlCompatibilityAutomaton {
public:
  HStatus Status = HStatus::InvalidInput;
  std::vector<std::string> Reasons;
  std::unique_ptr<const HGraph> Graph;
};
// Standalone conditional strict ordering in the predicate-abstracted model.
// Neither SameRoot nor static incoming-site records imply this query context.
ControlCompatibilityAutomaton ConstructHDFA(
    const LocalSequencingResult &Local, const RecursiveControlAutomaton &Control,
    const AccessAutomaton &Left, const std::string &EntryLeft,
    std::shared_ptr<const RawCallSymbolNamespace> CallsLeft,
    const AccessAutomaton &Right, const std::string &EntryRight,
    std::shared_ptr<const RawCallSymbolNamespace> CallsRight,
    const DynamicInvocationContext &Context,
    std::shared_ptr<const PairEncodingNamespace> Encoding);

} // namespace hello_module
#endif
