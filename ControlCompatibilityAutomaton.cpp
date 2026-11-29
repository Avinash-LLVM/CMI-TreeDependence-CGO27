#include "ControlCompatibilityAutomaton.h"

#include "llvm/IR/Instructions.h"

#include <tuple>

namespace hello_module {
namespace {

HStatus status(RawHistoryStatus S) {
  switch (S) {
  case RawHistoryStatus::SupportedAbstractModel: return HStatus::SupportedPredicateAbstractModel;
  case RawHistoryStatus::Unknown: return HStatus::Unknown;
  case RawHistoryStatus::Unsupported: return HStatus::Unsupported;
  case RawHistoryStatus::InvalidInput: return HStatus::InvalidInput;
  case RawHistoryStatus::IncompatibleNamespace: return HStatus::IncompatibleNamespace;
  }
  return HStatus::InvalidInput;
}
HStatus status(LocalSequencingStatus S) {
  switch (S) {
  case LocalSequencingStatus::SupportedAbstractModel: return HStatus::SupportedPredicateAbstractModel;
  case LocalSequencingStatus::Unknown: return HStatus::Unknown;
  case LocalSequencingStatus::Unsupported: return HStatus::Unsupported;
  case LocalSequencingStatus::InvalidInput: return HStatus::InvalidInput;
  }
  return HStatus::InvalidInput;
}
struct RawStep {
  RawHistoryStateID Target;
  const llvm::Instruction *Event;
  const llvm::CallBase *Call;
  std::vector<LocalEdgeID> Witness;
};
// Checked raw graphs already validate source transitions, exact endpoint
// membership and either Prefix or Returning local prerequisites.
llvm::Optional<RawStep> step(const RawHistoryGraph &G, RawHistoryStateID At,
                            PairItem Item, PairSide Side) {
  const auto &S = G.States[At.Value];
  if (S.Ended) return llvm::None;
  if (Item.Kind == PairItemKind::Call) {
    auto Edge = S.Calls.find(Item.Call);
    if (Edge == S.Calls.end()) return llvm::None;
    return RawStep{Edge->second.Target, Edge->second.Call, Edge->second.Call,
                   Edge->second.LocalWitness};
  }
  auto Required = Side == PairSide::Left ? PairItemKind::EndLeft : PairItemKind::EndRight;
  if (Item.Kind != Required || !S.End) return llvm::None;
  return RawStep{S.End->Target, G.Reference, nullptr, S.End->LocalWitness};
}

} // namespace

DynamicInvocationContext DynamicInvocationContext::sameInvocation(
    const llvm::Function &Entry, const std::string &Declaration) {
  DynamicInvocationContext C;
  C.Relation = InvocationRelation::SameDynamicInvocation;
  C.Entry = &Entry;
  C.Description = Declaration;
  C.Occurrence = std::make_shared<const std::string>(Declaration);
  return C;
}
DynamicInvocationContext DynamicInvocationContext::differentInvocations(const std::string &Reason) {
  DynamicInvocationContext C;
  C.Relation = InvocationRelation::DifferentDynamicInvocations;
  C.Description = Reason;
  return C;
}

bool HGraph::accepts(const PairWord &Word) const {
  if (!Encoding || !Word.Namespace || !Encoding->identity().compatible(Word.Namespace->identity()))
    return false;
  auto Current = Initial;
  for (auto Symbol : Word.Symbols) {
    if (Current.Value >= States.size()) return false;
    auto Edge = States[Current.Value].Transitions.find(Symbol);
    if (Edge == States[Current.Value].Transitions.end()) return false;
    Current = Edge->second.Target;
  }
  return Current.Value < States.size() && Accepting.count(Current);
}

ControlCompatibilityAutomaton ConstructHDFA(
    const LocalSequencingResult &Local, const RecursiveControlAutomaton &Control,
    const AccessAutomaton &Left, const std::string &EntryLeft,
    std::shared_ptr<const RawCallSymbolNamespace> CallsLeft,
    const AccessAutomaton &Right, const std::string &EntryRight,
    std::shared_ptr<const RawCallSymbolNamespace> CallsRight,
    const DynamicInvocationContext &Context,
    std::shared_ptr<const PairEncodingNamespace> Encoding) {
  ControlCompatibilityAutomaton Result;
  auto Fail = [&](HStatus Status, const std::string &Why) {
    Result.Status = Status;
    Result.Reasons.push_back(Why);
  };
  if (Context.relation() != InvocationRelation::SameDynamicInvocation ||
      !Context.occurrence() || !Context.entryFunction()) {
    Fail(HStatus::Unknown, "requires an explicit arbitrary but fixed SameDynamicInvocation declaration");
    return Result;
  }
  if (Local.Status != LocalSequencingStatus::SupportedAbstractModel) {
    Fail(status(Local.Status), "local sequencing coverage is not eligible");
    for (const auto &Reason : Local.Reasons) Result.Reasons.push_back(Reason.Message);
    return Result;
  }
  if (!Local.Graph || Local.Graph->Returns.Completeness != ReturnSummaryCompleteness::Complete) {
    Fail(HStatus::Unknown, "missing local graph or incomplete normal-return coverage");
    return Result;
  }
  if (Control.Status != ControlAutomatonStatus::SupportedAbstractModel ||
      Left.Status == AccessAutomatonStatus::Unsupported || Right.Status == AccessAutomatonStatus::Unsupported) {
    Fail(HStatus::Unsupported, "unsupported original control/access coverage");
    for (const auto &Reason : Control.Reasons) Result.Reasons.push_back(Reason.Message);
    for (const auto &Reason : Left.Reasons) Result.Reasons.push_back(Reason.Message);
    for (const auto &Reason : Right.Reasons) Result.Reasons.push_back(Reason.Message);
    return Result;
  }
  if (!Left.Reference || !Right.Reference || !Control.Graph || !Left.Graph || !Right.Graph ||
      Left.Status != AccessAutomatonStatus::SupportedAbstractModel ||
      Right.Status != AccessAutomatonStatus::SupportedAbstractModel) {
    Fail(HStatus::InvalidInput, "missing or invalid original reference/control/access graph");
    return Result;
  }
  if (!CallsLeft || !CallsRight || !Encoding || !Encoding->rawNamespace() ||
      !CallsLeft->identity().compatible(CallsRight->identity()) ||
      !CallsLeft->identity().compatible(Encoding->rawNamespace()->identity())) {
    Fail(HStatus::IncompatibleNamespace, "left/right original-call and pair namespaces are incompatible");
    return Result;
  }
  if (Encoding->leftReference() != Left.Reference || Encoding->rightReference() != Right.Reference ||
      Encoding->leftBefore() != Left.Graph->Before || Encoding->rightBefore() != Right.Graph->Before) {
    Fail(HStatus::InvalidInput, "pair encoding endpoints do not match the exact access references");
    return Result;
  }
  auto L = BuildRawHistoryValidator(RawHistoryMode::Prefix, Local, Control, Left,
      EntryLeft, *Left.Reference, CallsLeft);
  auto R = BuildRawHistoryValidator(RawHistoryMode::Prefix, Local, Control, Right,
      EntryRight, *Right.Reference, CallsRight);
  auto CompleteRaw = [&](const RawHistoryResult &Raw) {
    if (Raw.Status == RawHistoryStatus::SupportedAbstractModel && Raw.Graph) return true;
    Fail(Raw.Status == RawHistoryStatus::SupportedAbstractModel ? HStatus::Unknown : status(Raw.Status),
         "raw-history prerequisite is not complete");
    Result.Reasons.insert(Result.Reasons.end(), Raw.Reasons.begin(), Raw.Reasons.end());
    return false;
  };
  if (!CompleteRaw(L) || !CompleteRaw(R)) return Result;
  if (L.Graph->EntryFunction != R.Graph->EntryFunction ||
      L.Graph->EntryFunction != Context.entryFunction()) {
    Fail(HStatus::Unknown, "selected entries do not identify the declared occurrence's same entry function");
    return Result;
  }
  auto Returning = BuildReturningRawHistoryResiduals(L);
  if (!CompleteRaw(Returning)) return Result;
  auto G = std::make_unique<HGraph>(*L.Graph, *Returning.Graph, *R.Graph);
  G->Context = Context;
  G->Encoding = std::move(Encoding);
  using Key = std::tuple<HPhase, RawHistoryStateID, RawHistoryStateID>;
  std::map<Key, HStateID> Known;
  auto Intern = [&](HPhase Phase, RawHistoryStateID LeftState, RawHistoryStateID RightState) {
    Key K(Phase, LeftState, RightState);
    auto Found = Known.find(K);
    if (Found != Known.end()) return Found->second;
    HStateID ID(G->States.size());
    Known.emplace(K, ID);
    G->States.push_back({Phase, LeftState, RightState, {}});
    if (Phase == HPhase::Split && G->LeftPrefix.States[LeftState.Value].Ended &&
        G->RightPrefix.States[RightState.Value].Ended)
      G->Accepting.insert(ID);
    return ID;
  };
  G->Initial = Intern(HPhase::Shared, G->LeftPrefix.Initial, G->RightPrefix.Initial);
  auto CompleteQuery = [&](const LocalPathQueryResult &Q) {
    if (Q.Status == LocalSequencingStatus::SupportedAbstractModel && Q.HasPath) return true;
    Fail(Q.Status == LocalSequencingStatus::SupportedAbstractModel ? HStatus::Unknown : status(Q.Status),
         "ordering prerequisite query has incomplete coverage");
    for (const auto &Reason : Q.Reasons) Result.Reasons.push_back(Reason.Message);
    return false;
  };
  for (std::size_t Index = 0; Index < G->States.size(); ++Index) {
    const auto Current = G->States[Index];
    const auto &LS = G->LeftPrefix.States[Current.Left.Value];
    const auto &RS = G->RightPrefix.States[Current.Right.Value];
    if (Current.Phase == HPhase::Shared && (LS.Ended || RS.Ended || LS.Function != RS.Function)) {
      Fail(HStatus::InvalidInput, "shared state has inconsistent current-function/endpoint provenance");
      return Result;
    }
    for (std::size_t Number = 0; Number < G->Encoding->tokens().size(); ++Number) {
      const auto &Token = G->Encoding->tokens()[Number];
      PairSymbolID Symbol(Number);
      if (Current.Phase == HPhase::Shared) {
        if (Token.Kind != PairTokenKind::Sync && Token.Kind != PairTokenKind::Fork) continue;
        auto LeftStep = step(G->LeftPrefix, Current.Left, Token.Left, PairSide::Left);
        auto RightStep = step(G->RightPrefix, Current.Right, Token.Right, PairSide::Right);
        if (!LeftStep || !RightStep) continue;
        if (Token.Kind == PairTokenKind::Sync) {
          if (!LeftStep->Call || !RightStep->Call || LeftStep->Call != RightStep->Call ||
              Token.Left.Call != Token.Right.Call) continue;
          // Prefix Reach only: neither this shared call nor its ancestors must
          // return. Both observed endpoints may precede their eventual divergence.
          auto Target = Intern(HPhase::Shared, LeftStep->Target, RightStep->Target);
          G->States[Index].Transitions.emplace(Symbol,
              HEdge{Target, LS.Function, std::move(LeftStep->Witness)});
        } else {
          if (LeftStep->Call && RightStep->Call && LeftStep->Call == RightStep->Call) continue;
          // One local path supplies first-divergence order. Completing the left
          // divergent call is necessary; returning from this common frame is not.
          auto Q = LeftStep->Call ?
              ThroughCall(Local, *LS.Function, *LeftStep->Call, *RightStep->Event) :
              Through(Local, *LS.Function, *LeftStep->Event, *RightStep->Event);
          if (!CompleteQuery(Q)) return Result;
          if (!*Q.HasPath) continue;
          auto Target = Intern(HPhase::Split, LeftStep->Target, RightStep->Target);
          G->States[Index].Transitions.emplace(Symbol,
              HEdge{Target, LS.Function, std::move(Q.Witness)});
        }
      } else {
        if (Token.Kind == PairTokenKind::Left) {
          auto Next = step(G->LeftReturning, Current.Left, Token.Left, PairSide::Left);
          if (!Next) continue;
          auto Target = Intern(HPhase::Split, Next->Target, Current.Right);
          G->States[Index].Transitions.emplace(Symbol,
              HEdge{Target, LS.Function, std::move(Next->Witness)});
        } else if (Token.Kind == PairTokenKind::Right) {
          auto Next = step(G->RightPrefix, Current.Right, Token.Right, PairSide::Right);
          if (!Next) continue;
          auto Target = Intern(HPhase::Split, Current.Left, Next->Target);
          G->States[Index].Transitions.emplace(Symbol,
              HEdge{Target, RS.Function, std::move(Next->Witness)});
        }
      }
    }
  }
  Result.Status = HStatus::SupportedPredicateAbstractModel;
  Result.Graph = std::move(G);
  return Result;
}

} // namespace hello_module
