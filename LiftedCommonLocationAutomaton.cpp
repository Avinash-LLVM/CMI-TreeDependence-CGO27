#include "LiftedCommonLocationAutomaton.h"
#include "LiftValidation.h"
#include "PairWordSearch.h"

#include "llvm/IR/Function.h"

#include <algorithm>
#include <tuple>

namespace hello_module {
namespace {
llvm::Optional<RawHistoryStateID> rawStep(const RawHistoryGraph &G,
    RawHistoryStateID At, PairItem Item, PairSide Side) {
  const auto &S = G.States[At.Value];
  if (S.Ended) return llvm::None;
  if (Item.Kind == PairItemKind::Call) {
    auto Edge = S.Calls.find(Item.Call);
    return Edge == S.Calls.end() ? llvm::None : llvm::Optional<RawHistoryStateID>(Edge->second.Target);
  }
  auto End = Side == PairSide::Left ? PairItemKind::EndLeft : PairItemKind::EndRight;
  if (Item.Kind != End || !S.End) return llvm::None;
  return S.End->Target;
}
using Mapping = std::map<automata::SymbolID, llvm::Optional<automata::SymbolID>>;
llvm::Optional<automata::SymbolID> contribution(PairItem I, const Mapping &M) {
  return I.Kind == PairItemKind::Call ? M.at(I.Call) : llvm::None;
}
bool advance(const automata::ProductDFA &K, automata::ProductStateID &State,
             automata::SymbolID Symbol) {
  const auto &Edges = K.states()[State.Value].Transitions;
  auto E = Edges.find(Symbol);
  if (E == Edges.end()) return false;
  State = E->second;
  return true;
}
bool consumeChild(const automata::ProductDFA &K, automata::ProductStateID &State,
    PendingChild &Pending, PendingSide Side, llvm::Optional<automata::SymbolID> Child) {
  if (!Child) return true; // Real raw forwarding/end token, structurally epsilon.
  if (Pending.Side == PendingSide::None) {
    Pending = {Side, *Child};
    return true;
  }
  if (Pending.Side == Side || Pending.Symbol != *Child) return false;
  if (!advance(K, State, *Child)) return false;
  Pending = PendingChild();
  return true;
}

LiftedCommonLocationResult buildLift(const CommonLocationAutomaton &K,
    const RawHistoryResult &Left, const RawHistoryResult &Right,
    std::shared_ptr<const PairEncodingNamespace> Encoding,
    llvm::Optional<DynamicInvocationContext> Context) {
  LiftedCommonLocationResult R;
  auto Checked = detail::ValidateLiftSources(K, Left, Right, Encoding);
  if (Checked.Status != LiftStatus::SupportedUnderTreeContract || !Checked.Left || !Checked.Right) {
    R.Status = Checked.Status == LiftStatus::SupportedUnderTreeContract ? LiftStatus::Unknown : Checked.Status;
    R.Reasons = std::move(Checked.Reasons);
    if (R.Reasons.empty()) R.Reasons.push_back("missing complete source bindings");
    return R;
  }
  Mapping LMap, RMap;
  for (const auto &M : K.Graph->LeftSource.Mappings) LMap.emplace(M.SourceSymbol, M.StructuralSymbol);
  for (const auto &M : K.Graph->RightSource.Mappings) RMap.emplace(M.SourceSymbol, M.StructuralSymbol);
  // Conservative first-lift rule: every original SCC symbol, even currently
  // unreachable calls, must have the same projection on the two shared tracks.
  // This gate precedes all empty-language shortcuts and does not alter K.
  for (auto C : Encoding->rawNamespace()->source().NFA.symbols()) {
    auto L = LMap.find(C), W = RMap.find(C);
    if (L == LMap.end() || W == RMap.end() || L->second != W->second) {
      R.Status = LiftStatus::Unknown;
      R.Reasons.push_back("first lift requires equal structural mappings for every shared raw call; symbol " +
                          std::to_string(C.Value) + " is missing or differs");
      return R;
    }
  }
  auto G = std::make_unique<LiftedCommonLocationGraph>(*K.Graph, *Checked.Left, *Checked.Right);
  G->Encoding = std::move(Encoding);
  G->BindingContext = std::move(Context);
  using Key = std::tuple<LiftPhase, RawHistoryStateID, RawHistoryStateID,
      automata::ProductStateID, PendingSide, automata::SymbolID>;
  std::map<Key, LiftStateID> Known;
  auto Intern = [&](LiftPhase Phase, RawHistoryStateID L, RawHistoryStateID W,
                    automata::ProductStateID Q, PendingChild P) {
    Key K(Phase, L, W, Q, P.Side, P.Symbol);
    auto Found = Known.find(K);
    if (Found != Known.end()) return Found->second;
    LiftStateID ID(G->States.size());
    Known.emplace(K, ID);
    G->States.push_back({Phase, L, W, Q, P, {}});
    if (Phase == LiftPhase::Split && G->LeftRaw.States[L.Value].Ended &&
        G->RightRaw.States[W.Value].Ended && P.Side == PendingSide::None &&
        G->OriginalK.acceptingStates().count(Q)) G->Accepting.insert(ID);
    return ID;
  };
  G->Initial = Intern(LiftPhase::Shared, G->LeftRaw.Initial, G->RightRaw.Initial,
      G->OriginalK.initialState(), PendingChild());
  // Deterministic reachable-state construction over exactly H's table. No H
  // transition, accepting state, Through query or Returning condition is used.
  for (std::size_t I = 0; I < G->States.size(); ++I) {
    const auto S = G->States[I]; // Intern may reallocate States.
    for (std::size_t T = 0; T < G->Encoding->tokens().size(); ++T) {
      const auto &Token = G->Encoding->tokens()[T];
      auto L = S.Left, W = S.Right;
      auto Q = S.K;
      auto P = S.Pending;
      auto Phase = S.Phase;
      if (Phase == LiftPhase::Shared) {
        if (Token.Kind != PairTokenKind::Sync && Token.Kind != PairTokenKind::Fork) continue;
        auto LS = rawStep(G->LeftRaw, L, Token.Left, PairSide::Left);
        auto RS = rawStep(G->RightRaw, W, Token.Right, PairSide::Right);
        if (!LS || !RS) continue;
        L = *LS; W = *RS;
        auto LC = contribution(Token.Left, LMap), RC = contribution(Token.Right, RMap);
        if (Token.Kind == PairTokenKind::Sync) {
          // Equality was established for the entire shared alphabet above.
          if (LC && !advance(G->OriginalK, Q, *LC)) continue;
        } else {
          Phase = LiftPhase::Split;
          if (LC && RC) {
            if (*LC != *RC || !advance(G->OriginalK, Q, *LC)) continue;
          } else if (LC) P = {PendingSide::Left, *LC};
          else if (RC) P = {PendingSide::Right, *RC};
        }
      } else if (Token.Kind == PairTokenKind::Left) {
        auto Next = rawStep(G->LeftRaw, L, Token.Left, PairSide::Left);
        if (!Next || !consumeChild(G->OriginalK, Q, P, PendingSide::Left, contribution(Token.Left, LMap))) continue;
        L = *Next;
      } else if (Token.Kind == PairTokenKind::Right) {
        auto Next = rawStep(G->RightRaw, W, Token.Right, PairSide::Right);
        if (!Next || !consumeChild(G->OriginalK, Q, P, PendingSide::Right, contribution(Token.Right, RMap))) continue;
        W = *Next;
      } else continue;
      auto Target = Intern(Phase, L, W, Q, P);
      G->States[I].Transitions.emplace(PairSymbolID(T), Target);
    }
  }
  R.Status = LiftStatus::SupportedUnderTreeContract;
  R.Graph = std::move(G);
  return R;
}
} // namespace

LiftedCommonLocationResult LiftCommonLocationToPairEncoding(const CommonLocationAutomaton &K,
    const RawHistoryResult &Left, const RawHistoryResult &Right,
    std::shared_ptr<const PairEncodingNamespace> Encoding) {
  return buildLift(K, Left, Right, std::move(Encoding), llvm::None);
}
LiftedCommonLocationResult LiftCommonLocationToPairEncoding(
    const CommonLocationAutomaton &K, const ControlCompatibilityAutomaton &Bindings) {
  LiftedCommonLocationResult R;
  if (Bindings.Status != HStatus::SupportedPredicateAbstractModel || !Bindings.Graph) {
    switch (Bindings.Status) {
    case HStatus::Unknown: R.Status = LiftStatus::Unknown; break;
    case HStatus::Unsupported: R.Status = LiftStatus::Unsupported; break;
    case HStatus::IncompatibleNamespace: R.Status = LiftStatus::IncompatibleNamespace; break;
    case HStatus::InvalidInput: R.Status = LiftStatus::InvalidInput; break;
    case HStatus::SupportedPredicateAbstractModel: R.Status = LiftStatus::Unknown; break;
    }
    R.Reasons = Bindings.Reasons;
    R.Reasons.push_back("H binding carrier has no successful complete source bindings");
    return R;
  }
  RawHistoryResult L, W;
  L.Status = W.Status = RawHistoryStatus::SupportedAbstractModel;
  L.Graph = std::make_unique<RawHistoryGraph>(Bindings.Graph->LeftPrefix);
  W.Graph = std::make_unique<RawHistoryGraph>(Bindings.Graph->RightPrefix);
  return buildLift(K, L, W, Bindings.Graph->Encoding, Bindings.Graph->Context);
}

bool LiftedCommonLocationGraph::acceptsSerialization(const PairWord &Word) const {
  if (!Encoding || !Word.Namespace || !Encoding->identity().compatible(Word.Namespace->identity())) return false;
  auto Current = Initial;
  for (auto S : Word.Symbols) {
    if (Current.Value >= States.size()) return false;
    auto Edge = States[Current.Value].Transitions.find(S);
    if (Edge == States[Current.Value].Transitions.end()) return false;
    Current = Edge->second;
  }
  return Current.Value < States.size() && Accepting.count(Current);
}

LiftPairQueryResult LiftedCommonLocationGraph::acceptsPair(
    const RawHistoryWord &Left, const RawHistoryWord &Right) const {
  return detail::SearchPairSerializations<LiftPairQueryResult>(
      Encoding, Left, Right, Initial,
      [&](LiftStateID State, PairSymbolID Symbol) -> llvm::Optional<LiftStateID> {
        if (State.Value >= States.size()) return llvm::None;
        auto E = States[State.Value].Transitions.find(Symbol);
        return E == States[State.Value].Transitions.end() ? llvm::None :
            llvm::Optional<LiftStateID>(E->second);
      }, [&](LiftStateID State) { return Accepting.count(State) != 0; });
}

} // namespace hello_module
