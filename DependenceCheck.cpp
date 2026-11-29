#include "DependenceCheck.h"
#include "llvm/IR/Function.h"
#include <algorithm>

namespace hello_module {
namespace {
DependenceCheckStatus failureStatus(DependenceAutomatonStatus S) {
  switch (S) {
  case DependenceAutomatonStatus::Unknown: return DependenceCheckStatus::Unknown;
  case DependenceAutomatonStatus::Unsupported: return DependenceCheckStatus::Unsupported;
  case DependenceAutomatonStatus::IncompatibleNamespace: return DependenceCheckStatus::IncompatibleNamespace;
  case DependenceAutomatonStatus::IncompatibleBindings: return DependenceCheckStatus::IncompatibleBindings;
  case DependenceAutomatonStatus::IncompatibleConfiguration: return DependenceCheckStatus::IncompatibleConfiguration;
  case DependenceAutomatonStatus::ContractConflict: return DependenceCheckStatus::ContractConflict;
  case DependenceAutomatonStatus::InvalidInput:
  case DependenceAutomatonStatus::SupportedAbstractCandidateRelation:
    return DependenceCheckStatus::InvalidInput;
  }
  return DependenceCheckStatus::InvalidInput;
}
bool sameProduct(const DependenceGraph &A, const DependenceGraph &B) {
  if (!A.Encoding || !B.Encoding || !A.Encoding->identity().compatible(B.Encoding->identity()) ||
      A.Occurrence.relation()!=B.Occurrence.relation() ||
      A.Occurrence.entryFunction()!=B.Occurrence.entryFunction() ||
      A.Occurrence.occurrence()!=B.Occurrence.occurrence() ||
      A.Occurrence.description()!=B.Occurrence.description() ||
      A.OrderingCoverage!=B.OrderingCoverage || A.SpatialCoverage!=B.SpatialCoverage ||
      A.Precision!=B.Precision || A.Initial!=B.Initial || A.Accepting!=B.Accepting ||
      A.States.size()!=B.States.size()) return false;
  for (std::size_t I=0; I<A.States.size(); ++I) {
    const auto &X=A.States[I], &Y=B.States[I];
    if (X.H!=Y.H || X.Spatial!=Y.Spatial || X.Transitions!=Y.Transitions) return false;
  }
  return true;
}
} // namespace

DependenceCheckResult CheckDependence(const DependenceAutomaton &D) {
  DependenceCheckResult R;
  if (D.Status!=DependenceAutomatonStatus::SupportedAbstractCandidateRelation || !D.Graph) {
    R.Status=failureStatus(D.Status);
    R.Reasons=D.Reasons;
    R.Reasons.push_back("D has no successful complete candidate relation graph");
    return R;
  }
  // Reuse D's full canonical H/lift validation before inspecting emptiness.
  // Then require the complete canonical product, not a pruned/partial copy.
  ControlCompatibilityAutomaton H;
  H.Status=D.Graph->OrderingCoverage;
  H.Graph=std::make_unique<HGraph>(D.Graph->HSource);
  LiftedCommonLocationResult K;
  K.Status=D.Graph->SpatialCoverage;
  K.Graph=std::make_unique<LiftedCommonLocationGraph>(D.Graph->SpatialSource);
  auto Canonical=ConstructDependenceDFA(H,K);
  if (!Canonical.Graph || Canonical.Status!=DependenceAutomatonStatus::SupportedAbstractCandidateRelation) {
    R.Status=failureStatus(Canonical.Status);
    R.Reasons=std::move(Canonical.Reasons);
    R.Reasons.push_back("D source revalidation failed");
    return R;
  }
  if (!sameProduct(*D.Graph,*Canonical.Graph)) {
    R.Reasons.push_back("D scope, precision, initial state, components, transitions or acceptance differ from the complete canonical product");
    return R;
  }
  R.Scope=std::make_unique<DependenceGraph>(*D.Graph);
  const auto &G=*R.Scope;
  std::vector<DependenceStateID> Work{G.Initial};
  R.Visited.insert(G.Initial);
  for (std::size_t I=0; I<Work.size(); ++I) {
    auto At=Work[I];
    if (G.Accepting.count(At)) {
      auto C=std::make_unique<AbstractCandidateCertificate>();
      C->Encoding.Namespace=G.Encoding;
      for (auto S=At;;) {
        C->Path.push_back(S);
        auto P=R.Predecessors.find(S);
        if (P==R.Predecessors.end()) break;
        C->Encoding.Symbols.push_back(P->second.Symbol);
        S=P->second.State;
      }
      std::reverse(C->Path.begin(),C->Path.end());
      std::reverse(C->Encoding.Symbols.begin(),C->Encoding.Symbols.end());
      auto Decoded=DecodePairWord(C->Encoding);
      if (!Decoded.Histories || Decoded.Status!=PairWordStatus::Success) {
        // This cannot occur for a checked product. Still never emit a false
        // empty answer if a future encoding implementation violates its contract.
        DependenceCheckResult Invalid;
        Invalid.Reasons.push_back("accepting path failed pair decoding: "+Decoded.Reason);
        return Invalid;
      }
      C->Histories=std::move(*Decoded.Histories);
      R.Certificate=std::move(C);
      R.Status=DependenceCheckStatus::CandidateFound;
      return R;
    }
    for (const auto &E:G.States[At.Value].Transitions) {
      if (R.Visited.insert(E.second).second) {
        R.Predecessors.emplace(E.second,CandidatePredecessor{At,E.first});
        Work.push_back(E.second);
      }
    }
  }
  R.Status=DependenceCheckStatus::NoCandidate;
  return R;
}
} // namespace hello_module
