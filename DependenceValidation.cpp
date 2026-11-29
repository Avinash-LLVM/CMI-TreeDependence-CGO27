#include "DependenceValidation.h"

#include "llvm/IR/Function.h"

#include <algorithm>

namespace hello_module {
namespace detail {
namespace {

template <class T, class Equal>
bool sameVector(const std::vector<T> &A, const std::vector<T> &B, Equal Eq) {
  return A.size() == B.size() && std::equal(A.begin(), A.end(), B.begin(), Eq);
}
bool samePoint(const ControlPoint &A, const ControlPoint &B) {
  return A.Instruction == B.Instruction && A.Block == B.Block &&
      A.Function == B.Function && A.Identifier == B.Identifier;
}
bool sameEntry(const ControlEntry &A, const ControlEntry &B) {
  return A.Function == B.Function && A.Name == B.Name;
}
bool sameInvocation(const InvocationEntry &A, const InvocationEntry &B) {
  return A.Call == B.Call && A.Invocation.Caller == B.Invocation.Caller &&
      A.Invocation.Callee == B.Invocation.Callee && A.Invocation.ID == B.Invocation.ID &&
      A.EntryName == B.EntryName && A.Initial == B.Initial;
}
bool sameDFA(const automata::DFA &A, const automata::DFA &B) {
  return A.symbols() == B.symbols() && A.entries() == B.entries() &&
      A.acceptingStates() == B.acceptingStates() &&
      sameVector(A.states(), B.states(), [](const automata::DFA::State &X,
                                           const automata::DFA::State &Y) {
        return X.Members == Y.Members && X.Transitions == Y.Transitions;
      });
}
bool sameControl(const AncestryGraph &A, const AncestryGraph &B) {
  return sameDFA(A.DFA, B.DFA) && sameVector(A.Points, B.Points, samePoint) &&
      sameVector(A.Entries, B.Entries, sameEntry) &&
      sameVector(A.Invocations, B.Invocations, sameInvocation) &&
      A.NFA.symbols() == B.NFA.symbols() && A.NFA.entries() == B.NFA.entries() &&
      A.NFA.acceptingStates() == B.NFA.acceptingStates() &&
      sameVector(A.NFA.states(), B.NFA.states(), [](const automata::NFA::State &X,
                                                  const automata::NFA::State &Y) {
        return X.Epsilon == Y.Epsilon && X.Transitions == Y.Transitions;
      }) && sameVector(A.Calls, B.Calls, [](const RecursiveCallPoint &X,
                                          const RecursiveCallPoint &Y) {
        return X.Call == Y.Call && X.Callee == Y.Callee && X.Symbol == Y.Symbol &&
            X.Before == Y.Before && X.Continuation == Y.Continuation;
      });
}
bool sameAccess(const AccessGraph &A, const AccessGraph &B) {
  return A.Reference == B.Reference && A.Before == B.Before && sameDFA(A.DFA, B.DFA) &&
      sameVector(A.Points, B.Points, samePoint) && sameVector(A.Entries, B.Entries, sameEntry) &&
      sameVector(A.Invocations, B.Invocations, sameInvocation);
}
bool sameLocal(const LocalSequencingGraph &A, const LocalSequencingGraph &B) {
  if (A.Returns.Completeness != B.Returns.Completeness ||
      A.Returns.MayReturn.size() != B.Returns.MayReturn.size() ||
      !sameVector(A.Returns.Reasons, B.Returns.Reasons,
          [](const ReturnSummaryReason &X, const ReturnSummaryReason &Y) {
            return X.Instruction == Y.Instruction && X.Message == Y.Message;
          })) return false;
  for (const auto *F : A.Returns.MayReturn)
    if (!B.Returns.MayReturn.count(F)) return false;
  return sameVector(A.Functions, B.Functions, [](const LocalFunctionGraph &X,
                                               const LocalFunctionGraph &Y) {
    if (X.Function != Y.Function || X.Entry != Y.Entry || X.Exit != Y.Exit ||
        X.Instructions.size() != Y.Instructions.size()) return false;
    for (const auto &I : X.Instructions) {
      auto J = Y.Instructions.find(I.first);
      if (J == Y.Instructions.end() || I.second.Before != J->second.Before ||
          I.second.Executed != J->second.Executed || I.second.After != J->second.After)
        return false;
    }
    return sameVector(X.Points, Y.Points, [](const LocalPoint &P, const LocalPoint &Q) {
      return P.Kind == Q.Kind && P.Function == Q.Function && P.Block == Q.Block &&
          P.Instruction == Q.Instruction && P.Identifier == Q.Identifier && P.Outgoing == Q.Outgoing;
    }) && sameVector(X.Edges, Y.Edges, [](const LocalEdge &P, const LocalEdge &Q) {
      return P.From == Q.From && P.To == Q.To && P.Kind == Q.Kind &&
          P.Instruction == Q.Instruction && P.Call == Q.Call && P.Callee == Q.Callee &&
          P.SuccessorIndex == Q.SuccessorIndex;
    }) && sameVector(X.Calls, Y.Calls, [](const LocalCallContinuation &P,
                                        const LocalCallContinuation &Q) {
      return P.Call == Q.Call && P.Callee == Q.Callee && P.After == Q.After &&
          P.Continuation == Q.Continuation && P.MayCompleteNormally == Q.MayCompleteNormally;
    });
  });
}
bool sameRaw(const RawHistoryGraph &A, const RawHistoryGraph &B) {
  return A.Mode == B.Mode && A.EntryName == B.EntryName && A.EntryFunction == B.EntryFunction &&
      A.Reference == B.Reference && A.BeforeReference == B.BeforeReference &&
      A.Initial == B.Initial && A.Accepting == B.Accepting && A.Namespace && B.Namespace &&
      A.Namespace->identity().compatible(B.Namespace->identity()) &&
      sameLocal(A.SourceLocal, B.SourceLocal) && sameControl(A.SourceControl, B.SourceControl) &&
      sameAccess(A.SourceAccess, B.SourceAccess) &&
      sameVector(A.States, B.States, [](const RawHistoryState &X, const RawHistoryState &Y) {
        if (X.Function != Y.Function || X.SourceState != Y.SourceState || X.Ended != Y.Ended ||
            X.Calls.size() != Y.Calls.size() || bool(X.End) != bool(Y.End)) return false;
        for (const auto &E : X.Calls) {
          auto F = Y.Calls.find(E.first);
          if (F == Y.Calls.end() || E.second.Target != F->second.Target ||
              E.second.Call != F->second.Call || E.second.OriginalSymbol != F->second.OriginalSymbol ||
              E.second.LocalWitness != F->second.LocalWitness) return false;
        }
        return !X.End || (X.End->Target == Y.End->Target && X.End->LocalWitness == Y.End->LocalWitness);
      });
}
bool sameItem(const PairItem &A, const PairItem &B) {
  return A.Kind == B.Kind && A.Call == B.Call;
}
bool sameEncoding(const std::shared_ptr<const PairEncodingNamespace> &A,
                  const std::shared_ptr<const PairEncodingNamespace> &B) {
  return A && B && A->identity().valid() && A->identity().compatible(B->identity()) &&
      A->rawNamespace() && B->rawNamespace() &&
      A->rawNamespace()->identity().compatible(B->rawNamespace()->identity()) &&
      A->leftReference() == B->leftReference() && A->rightReference() == B->rightReference() &&
      A->leftBefore() == B->leftBefore() && A->rightBefore() == B->rightBefore() &&
      sameVector(A->tokens(), B->tokens(), [](const PairToken &X, const PairToken &Y) {
        return X.Kind == Y.Kind && sameItem(X.Left, Y.Left) && sameItem(X.Right, Y.Right);
      });
}
bool sameContext(const DynamicInvocationContext &A, const DynamicInvocationContext &B) {
  return A.relation() == B.relation() && A.entryFunction() == B.entryFunction() &&
      A.occurrence() == B.occurrence() && A.description() == B.description();
}
bool sameH(const HGraph &A, const HGraph &B) {
  return sameContext(A.Context, B.Context) && sameEncoding(A.Encoding, B.Encoding) &&
      sameRaw(A.LeftPrefix, B.LeftPrefix) && sameRaw(A.LeftReturning, B.LeftReturning) &&
      sameRaw(A.RightPrefix, B.RightPrefix) && A.Initial == B.Initial && A.Accepting == B.Accepting &&
      sameVector(A.States, B.States, [](const HState &X, const HState &Y) {
        if (X.Phase != Y.Phase || X.Left != Y.Left || X.Right != Y.Right ||
            X.Transitions.size() != Y.Transitions.size()) return false;
        for (const auto &E : X.Transitions) {
          auto F = Y.Transitions.find(E.first);
          if (F == Y.Transitions.end() || E.second.Target != F->second.Target ||
              E.second.LocalFunction != F->second.LocalFunction ||
              E.second.LocalWitness != F->second.LocalWitness) return false;
        }
        return true;
      });
}
bool sameLiftStates(const LiftedCommonLocationGraph &A, const LiftedCommonLocationGraph &B) {
  // All structural/K/precision/overlap metadata was checked by the existing lift
  // constructor during reconstruction. Compare the derived states and full raw
  // snapshots here, including residual function/source-state provenance.
  return sameEncoding(A.Encoding, B.Encoding) && sameRaw(A.LeftRaw, B.LeftRaw) &&
      sameRaw(A.RightRaw, B.RightRaw) && A.Initial == B.Initial && A.Accepting == B.Accepting &&
      sameVector(A.States, B.States, [](const LiftState &X, const LiftState &Y) {
        return X.Phase == Y.Phase && X.Left == Y.Left && X.Right == Y.Right && X.K == Y.K &&
            X.Pending.Side == Y.Pending.Side && X.Pending.Symbol == Y.Pending.Symbol &&
            X.Transitions == Y.Transitions;
      });
}
DependenceAutomatonStatus propagate(HStatus S) {
  switch (S) {
  case HStatus::SupportedPredicateAbstractModel:
    return DependenceAutomatonStatus::SupportedAbstractCandidateRelation;
  case HStatus::Unknown: return DependenceAutomatonStatus::Unknown;
  case HStatus::Unsupported: return DependenceAutomatonStatus::Unsupported;
  case HStatus::IncompatibleNamespace: return DependenceAutomatonStatus::IncompatibleNamespace;
  case HStatus::InvalidInput: return DependenceAutomatonStatus::InvalidInput;
  }
  return DependenceAutomatonStatus::InvalidInput;
}
DependenceAutomatonStatus propagate(LiftStatus S) {
  switch (S) {
  case LiftStatus::SupportedUnderTreeContract:
    return DependenceAutomatonStatus::SupportedAbstractCandidateRelation;
  case LiftStatus::Unknown: return DependenceAutomatonStatus::Unknown;
  case LiftStatus::Unsupported: return DependenceAutomatonStatus::Unsupported;
  case LiftStatus::InvalidInput: return DependenceAutomatonStatus::InvalidInput;
  case LiftStatus::IncompatibleNamespace: return DependenceAutomatonStatus::IncompatibleNamespace;
  case LiftStatus::IncompatibleConfiguration: return DependenceAutomatonStatus::IncompatibleConfiguration;
  case LiftStatus::ContractConflict: return DependenceAutomatonStatus::ContractConflict;
  }
  return DependenceAutomatonStatus::InvalidInput;
}

ControlCompatibilityAutomaton canonicalH(const HGraph &G) {
  LocalSequencingResult Local;
  Local.Status = LocalSequencingStatus::SupportedAbstractModel;
  Local.Graph = std::make_unique<LocalSequencingGraph>(G.LeftPrefix.SourceLocal);
  RecursiveControlAutomaton Control;
  Control.Status = ControlAutomatonStatus::SupportedAbstractModel;
  Control.Graph = std::make_unique<AncestryGraph>(G.LeftPrefix.SourceControl);
  AccessAutomaton Left, Right;
  Left.Status = Right.Status = AccessAutomatonStatus::SupportedAbstractModel;
  Left.Reference = G.LeftPrefix.Reference;
  Right.Reference = G.RightPrefix.Reference;
  Left.Graph = std::make_unique<AccessGraph>(G.LeftPrefix.SourceAccess);
  Right.Graph = std::make_unique<AccessGraph>(G.RightPrefix.SourceAccess);
  return ConstructHDFA(Local, Control, Left, G.LeftPrefix.EntryName, G.LeftPrefix.Namespace,
      Right, G.RightPrefix.EntryName, G.RightPrefix.Namespace, G.Context, G.Encoding);
}
LiftedCommonLocationResult canonicalLift(const LiftedCommonLocationGraph &G) {
  CommonLocationAutomaton K;
  K.Status = CommonLocationStatus::SupportedUnderTreeContract;
  K.Roots = G.Roots;
  K.Graph = std::make_unique<CommonLocationGraph>();
  K.Graph->LeftSource = G.LeftStructural;
  K.Graph->RightSource = G.RightStructural;
  K.Graph->Roots = G.Roots;
  K.Graph->Precision = G.Precision;
  K.Graph->Overlap = G.Overlap;
  K.Graph->Paths = std::make_unique<automata::ProductDFA>(G.OriginalK);
  K.Graph->EmptyReason = G.EmptyReason;
  RawHistoryResult Left, Right;
  Left.Status = Right.Status = RawHistoryStatus::SupportedAbstractModel;
  Left.Graph = std::make_unique<RawHistoryGraph>(G.LeftRaw);
  Right.Graph = std::make_unique<RawHistoryGraph>(G.RightRaw);
  // No H ordering or return condition is supplied to this spatial validation.
  return LiftCommonLocationToPairEncoding(K, Left, Right, G.Encoding);
}

} // namespace

DependenceAutomatonStatus ValidateDependenceSources(
    const ControlCompatibilityAutomaton &H, const LiftedCommonLocationResult &Lift,
    std::vector<std::string> &Reasons) {
  const auto Success = DependenceAutomatonStatus::SupportedAbstractCandidateRelation;
  auto Fail = [&](DependenceAutomatonStatus Status, const std::string &Why) {
    Reasons.push_back(Why);
    return Status;
  };
  // Collect both upstream failures before looking at accepting sets. Neither an
  // empty language nor a usable opposite operand can repair failed coverage.
  auto HInputStatus = propagate(H.Status), SpatialStatus = propagate(Lift.Status);
  if (HInputStatus != Success) {
    Reasons.push_back("H input has no successful complete ordering relation");
    Reasons.insert(Reasons.end(), H.Reasons.begin(), H.Reasons.end());
  }
  if (SpatialStatus != Success) {
    Reasons.push_back("lifted K input has no successful complete spatial relation");
    Reasons.insert(Reasons.end(), Lift.Reasons.begin(), Lift.Reasons.end());
  }
  if (HInputStatus != Success) return HInputStatus;
  if (SpatialStatus != Success) return SpatialStatus;
  if (!H.Graph || !Lift.Graph)
    return Fail(DependenceAutomatonStatus::InvalidInput,
                "nominally successful H/lift input is missing its usable graph");
  const auto &HG = *H.Graph;
  const auto &LG = *Lift.Graph;
  if (!sameEncoding(HG.Encoding, LG.Encoding))
    return Fail(DependenceAutomatonStatus::IncompatibleNamespace,
                "H and lifted K require the exact same typed pair namespace and token interpretation");
  if (HG.Context.relation() != InvocationRelation::SameDynamicInvocation ||
      !HG.Context.occurrence() || !HG.Context.entryFunction())
    return Fail(DependenceAutomatonStatus::Unknown,
                "H has no explicit arbitrary but fixed SameDynamicInvocation scope");
  if (HG.LeftPrefix.EntryFunction != HG.RightPrefix.EntryFunction ||
      HG.LeftPrefix.EntryFunction != HG.Context.entryFunction())
    return Fail(DependenceAutomatonStatus::IncompatibleBindings,
                "H selected entries do not bind the declared occurrence's same entry function");
  if (LG.BindingContext && !sameContext(HG.Context, *LG.BindingContext))
    return Fail(DependenceAutomatonStatus::IncompatibleBindings,
                "optional lifted binding context identifies a different occurrence declaration");
  if (!sameRaw(HG.LeftPrefix, LG.LeftRaw) || !sameRaw(HG.RightPrefix, LG.RightRaw))
    return Fail(DependenceAutomatonStatus::IncompatibleBindings,
                "H and lifted K differ in exact references, selected entries or original raw/source bindings");
  // The primary spatial API may have no occurrence context. H alone supplies
  // that scope; SameRoot and the joint tree assumptions remain independent.
  auto ExpectedLift = canonicalLift(LG);
  if (ExpectedLift.Status != LiftStatus::SupportedUnderTreeContract || !ExpectedLift.Graph) {
    Reasons.insert(Reasons.end(), ExpectedLift.Reasons.begin(), ExpectedLift.Reasons.end());
    return Fail(ExpectedLift.Status == LiftStatus::SupportedUnderTreeContract ?
                    DependenceAutomatonStatus::Unknown : propagate(ExpectedLift.Status),
                "lifted K source reconstruction failed");
  }
  if (!sameLiftStates(LG, *ExpectedLift.Graph))
    return Fail(DependenceAutomatonStatus::InvalidInput,
                "lifted K states/edges/acceptance differ from the checked spatial construction");
  auto ExpectedH = canonicalH(HG);
  if (ExpectedH.Status != HStatus::SupportedPredicateAbstractModel || !ExpectedH.Graph) {
    Reasons.insert(Reasons.end(), ExpectedH.Reasons.begin(), ExpectedH.Reasons.end());
    return Fail(ExpectedH.Status == HStatus::SupportedPredicateAbstractModel ?
                    DependenceAutomatonStatus::Unknown : propagate(ExpectedH.Status),
                "H source reconstruction failed");
  }
  if (!sameH(HG, *ExpectedH.Graph))
    return Fail(DependenceAutomatonStatus::InvalidInput,
                "H states/edges/acceptance, local witnesses or Returning provenance differ from checked construction");
  return Success;
}

} // namespace detail
} // namespace hello_module
