#include "DependenceAutomaton.h"
#include "DependenceValidation.h"
#include "PairWordSearch.h"

#include "llvm/IR/Function.h"

namespace hello_module {

DependenceAutomaton ConstructDependenceDFA(
    const ControlCompatibilityAutomaton &H,
    const LiftedCommonLocationResult &Spatial) {
  DependenceAutomaton R;
  R.Status = detail::ValidateDependenceSources(H, Spatial, R.Reasons);
  if (R.Status != DependenceAutomatonStatus::SupportedAbstractCandidateRelation)
    return R;

  auto G = std::make_unique<DependenceGraph>(*H.Graph, *Spatial.Graph);
  using Key = std::pair<HStateID, LiftStateID>;
  std::map<Key, DependenceStateID> Known;
  auto Intern = [&](HStateID Left, LiftStateID Right) {
    auto Found = Known.find({Left, Right});
    if (Found != Known.end()) return Found->second;
    DependenceStateID ID(G->States.size());
    Known.emplace(Key(Left, Right), ID);
    G->States.push_back({Left, Right, {}});
    if (G->HSource.Accepting.count(Left) && G->SpatialSource.Accepting.count(Right))
      G->Accepting.insert(ID);
    return ID;
  };
  G->Initial = Intern(G->HSource.Initial, G->SpatialSource.Initial);
  // Reachable BFS, stable ordered pair-symbol traversal. Component IDs remain
  // separate; original NFA memberships are reached through their own snapshots.
  for (std::size_t I = 0; I < G->States.size(); ++I) {
    const auto S = G->States[I];
    const auto &HEdges = G->HSource.States[S.H.Value].Transitions;
    const auto &KEdges = G->SpatialSource.States[S.Spatial.Value].Transitions;
    for (const auto &E : HEdges) {
      auto Other = KEdges.find(E.first);
      if (Other == KEdges.end()) continue;
      auto Target = Intern(E.second.Target, Other->second);
      G->States[I].Transitions.emplace(E.first, Target);
    }
  }
  R.Graph = std::move(G);
  return R;
}

bool DependenceGraph::acceptsSerialization(const PairWord &Word) const {
  if (!Encoding || !Word.Namespace ||
      !Encoding->identity().compatible(Word.Namespace->identity())) return false;
  auto State = Initial;
  for (auto Symbol : Word.Symbols) {
    if (State.Value >= States.size()) return false;
    auto E = States[State.Value].Transitions.find(Symbol);
    if (E == States[State.Value].Transitions.end()) return false;
    State = E->second;
  }
  return State.Value < States.size() && Accepting.count(State);
}

DependencePairQueryResult DependenceGraph::acceptsPair(
    const RawHistoryWord &Left, const RawHistoryWord &Right) const {
  return detail::SearchPairSerializations<DependencePairQueryResult>(
      Encoding, Left, Right, Initial,
      [&](DependenceStateID State, PairSymbolID Symbol) -> llvm::Optional<DependenceStateID> {
        if (State.Value >= States.size()) return llvm::None;
        auto E = States[State.Value].Transitions.find(Symbol);
        return E == States[State.Value].Transitions.end() ? llvm::None :
            llvm::Optional<DependenceStateID>(E->second);
      }, [&](DependenceStateID State) { return Accepting.count(State) != 0; });
}

} // namespace hello_module
