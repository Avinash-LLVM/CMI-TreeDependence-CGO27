#include "RawHistoryValidator.h"

#include "llvm/IR/Instructions.h"
#include "llvm/IR/Module.h"

#include <algorithm>
#include <limits>
#include <tuple>

namespace hello_module {
namespace {

template <class T, class Equal>
bool sameVector(const std::vector<T> &A, const std::vector<T> &B, Equal Eq) {
  return A.size() == B.size() && std::equal(A.begin(), A.end(), B.begin(), Eq);
}
bool samePoints(const std::vector<ControlPoint> &A, const std::vector<ControlPoint> &B) {
  return sameVector(A, B, [](const ControlPoint &X, const ControlPoint &Y) {
    return X.Instruction == Y.Instruction && X.Block == Y.Block &&
        X.Function == Y.Function && X.Identifier == Y.Identifier;
  });
}
bool sameEntries(const std::vector<ControlEntry> &A, const std::vector<ControlEntry> &B) {
  return sameVector(A, B, [](const ControlEntry &X, const ControlEntry &Y) {
    return X.Function == Y.Function && X.Name == Y.Name;
  });
}
bool sameInvocations(const std::vector<InvocationEntry> &A,
                     const std::vector<InvocationEntry> &B) {
  return sameVector(A, B, [](const InvocationEntry &X, const InvocationEntry &Y) {
    return X.Call == Y.Call && X.Invocation.Caller == Y.Invocation.Caller &&
        X.Invocation.Callee == Y.Invocation.Callee && X.Invocation.ID == Y.Invocation.ID &&
        X.EntryName == Y.EntryName && X.Initial == Y.Initial;
  });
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
  return sameDFA(A.DFA, B.DFA) && samePoints(A.Points, B.Points) &&
      sameEntries(A.Entries, B.Entries) && sameInvocations(A.Invocations, B.Invocations) &&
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
bool sameLocal(const LocalSequencingGraph &A, const LocalSequencingGraph &B) {
  if (A.Returns.Completeness != B.Returns.Completeness ||
      A.Returns.MayReturn.size() != B.Returns.MayReturn.size())
    return false;
  for (const auto *F : A.Returns.MayReturn)
    if (!B.Returns.MayReturn.count(F))
      return false;
  return sameVector(A.Functions, B.Functions, [](const LocalFunctionGraph &X,
                                               const LocalFunctionGraph &Y) {
    if (X.Function != Y.Function || X.Entry != Y.Entry || X.Exit != Y.Exit ||
        X.Instructions.size() != Y.Instructions.size())
      return false;
    for (const auto &I : X.Instructions) {
      auto J = Y.Instructions.find(I.first);
      if (J == Y.Instructions.end() || I.second.Before != J->second.Before ||
          I.second.Executed != J->second.Executed || I.second.After != J->second.After)
        return false;
    }
    return sameVector(X.Points, Y.Points, [](const LocalPoint &P, const LocalPoint &Q) {
      return P.Kind == Q.Kind && P.Function == Q.Function && P.Block == Q.Block &&
          P.Instruction == Q.Instruction && P.Identifier == Q.Identifier &&
          P.Outgoing == Q.Outgoing;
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

RawHistoryStatus localStatus(LocalSequencingStatus S) {
  switch (S) {
  case LocalSequencingStatus::SupportedAbstractModel: return RawHistoryStatus::SupportedAbstractModel;
  case LocalSequencingStatus::Unknown: return RawHistoryStatus::Unknown;
  case LocalSequencingStatus::Unsupported: return RawHistoryStatus::Unsupported;
  case LocalSequencingStatus::InvalidInput: return RawHistoryStatus::InvalidInput;
  }
  return RawHistoryStatus::InvalidInput;
}

// Validate records before invoking existing builders, which assume valid inputs.
// Canonical reconstruction below verifies semantic graph consistency rather than
// trusting a nominal success status, state numbers, or a shared label string.
bool collectInputs(const AncestryGraph &C, RecursiveSCC &S,
    InstructionIdentifiers &IDs, ExternalInvocations &Invocations, std::string &Why) {
  auto Fail = [&](const std::string &Text) { Why = Text; return false; };
  std::set<const llvm::Function *> Functions;
  std::set<std::string> Names;
  const llvm::Module *Module = nullptr;
  for (const auto &E : C.Entries) {
    if (!E.Function || E.Function->isDeclaration() || !E.Function->getParent() ||
        !Functions.insert(E.Function).second || !Names.insert(E.Name).second)
      return Fail("invalid/duplicate control function entry");
    if (Module && Module != E.Function->getParent())
      return Fail("control entries belong to different modules");
    Module = E.Function->getParent();
  }
  if (!Module)
    return Fail("control graph has no function entries");
  for (const auto &F : *Module)
    if (Functions.count(&F))
      S.Functions.push_back(&F);
  std::set<InstructionIdentifier> SeenIDs;
  for (const auto &P : C.Points) {
    if (!Functions.count(P.Function))
      return Fail("control point has an unrecorded function");
    if (!P.Instruction) {
      if (P.Block || P.Identifier)
        return Fail("synthetic control point has instruction provenance");
      continue;
    }
    if (P.Instruction->getFunction() != P.Function || P.Instruction->getParent() != P.Block ||
        !P.Identifier || *P.Identifier > std::numeric_limits<std::size_t>::max() ||
        !SeenIDs.insert(*P.Identifier).second || !IDs.insert({P.Instruction, *P.Identifier}).second)
      return Fail("invalid/duplicate control instruction provenance or ID");
  }
  for (const auto *F : S.Functions)
    for (const auto &BB : *F)
      for (const auto &I : BB)
        if (!IDs.count(&I))
          return Fail("incomplete control instruction provenance");
  std::set<InvocationIdentifier> InvocationIDs;
  for (const auto &E : C.Invocations) {
    if (!E.Call || !E.Call->getFunction() || E.Call->getModule() != Module ||
        E.Call->getFunction() != E.Invocation.Caller ||
        E.Call->getCalledFunction() != E.Invocation.Callee ||
        !Functions.count(E.Invocation.Callee) || Functions.count(E.Invocation.Caller) ||
        !InvocationIDs.insert(E.Invocation.ID).second ||
        !Invocations.insert({E.Call, E.Invocation}).second)
      return Fail("invalid/duplicate incoming invocation provenance");
  }
  return true;
}

} // namespace

RawCallNamespaceResult MakeRawCallSymbolNamespace(
    const RecursiveControlAutomaton &Control, const std::string &Label) {
  RawCallNamespaceResult R;
  if (Control.Status != ControlAutomatonStatus::SupportedAbstractModel) {
    R.Status = RawHistoryStatus::Unsupported;
    R.Reasons.push_back("unsupported control input; no raw-call namespace");
    for (const auto &Reason : Control.Reasons) R.Reasons.push_back(Reason.Message);
    return R;
  }
  if (!Control.Graph) {
    R.Reasons.push_back("missing control graph");
    return R;
  }
  RecursiveSCC S;
  InstructionIdentifiers IDs;
  ExternalInvocations Invocations;
  std::string Why;
  if (!collectInputs(*Control.Graph, S, IDs, Invocations, Why)) {
    R.Reasons.push_back(Why);
    return R;
  }
  auto Returns = ComputeNormalReturnSummary(S);
  if (Returns.Completeness != ReturnSummaryCompleteness::Complete) {
    R.Status = RawHistoryStatus::Unsupported;
    R.Reasons.push_back("incomplete normal-return coverage");
    for (const auto &Reason : Returns.Reasons) R.Reasons.push_back(Reason.Message);
    return R;
  }
  auto Expected = BuildRecursiveControlAutomaton(S, IDs, Returns, Invocations);
  if (!Expected.Graph || !sameControl(*Control.Graph, *Expected.Graph)) {
    R.Reasons.push_back("control graph is inconsistent with original builder provenance");
    return R;
  }
  R.Namespace.reset(new RawCallSymbolNamespace(*Control.Graph, Label));
  R.Status = RawHistoryStatus::SupportedAbstractModel;
  return R;
}

RawHistoryToken RawHistoryToken::call(std::shared_ptr<const RawCallSymbolNamespace> NS,
                                      automata::SymbolID Symbol) {
  RawHistoryToken T(Kind::Call);
  T.Namespace = std::move(NS);
  T.Symbol = Symbol;
  return T;
}
RawHistoryToken RawHistoryToken::end(const llvm::Instruction &X) {
  RawHistoryToken T(Kind::Endpoint);
  T.Endpoint = &X;
  return T;
}
bool RawHistoryGraph::accepts(const RawHistoryWord &Word) const {
  auto Current = Initial;
  for (const auto &T : Word) {
    if (Current.Value >= States.size()) return false;
    const auto &S = States[Current.Value];
    if (S.Ended) return false;
    if (T.kind() == RawHistoryToken::Kind::Call) {
      if (!Namespace || !T.nameSpace() ||
          !Namespace->identity().compatible(T.nameSpace()->identity())) return false;
      auto Edge = S.Calls.find(T.callSymbol());
      if (Edge == S.Calls.end()) return false;
      Current = Edge->second.Target;
    } else {
      if (T.endpoint() != Reference || !S.End) return false;
      Current = S.End->Target;
    }
  }
  return Current.Value < States.size() && States[Current.Value].Ended && Accepting.count(Current);
}

RawHistoryResult BuildRawHistoryValidator(
    RawHistoryMode Mode, const LocalSequencingResult &Local,
    const RecursiveControlAutomaton &Control, const AccessAutomaton &Access,
    const std::string &SelectedEntry, const llvm::Instruction &X,
    std::shared_ptr<const RawCallSymbolNamespace> Namespace) {
  RawHistoryResult R;
  auto Fail = [&](RawHistoryStatus Status, const std::string &Why) {
    R.Status = Status;
    R.Reasons.push_back(Why);
  };
  if (Local.Status != LocalSequencingStatus::SupportedAbstractModel) {
    Fail(localStatus(Local.Status), "local sequencing input is not eligible");
    for (const auto &Reason : Local.Reasons) R.Reasons.push_back(Reason.Message);
    return R;
  }
  if (!Local.Graph || Local.Graph->Returns.Completeness != ReturnSummaryCompleteness::Complete) {
    Fail(RawHistoryStatus::Unknown, "missing local graph or incomplete normal-return coverage");
    return R;
  }
  if (Control.Status != ControlAutomatonStatus::SupportedAbstractModel ||
      Access.Status == AccessAutomatonStatus::Unsupported) {
    Fail(RawHistoryStatus::Unsupported, "unsupported control/access input");
    for (const auto &Reason : Control.Reasons) R.Reasons.push_back(Reason.Message);
    for (const auto &Reason : Access.Reasons) R.Reasons.push_back(Reason.Message);
    if (!Access.Message.empty()) R.Reasons.push_back(Access.Message);
    return R;
  }
  if (!Control.Graph || Access.Status != AccessAutomatonStatus::SupportedAbstractModel ||
      !Access.Graph || (!llvm::isa<llvm::LoadInst>(X) && !llvm::isa<llvm::StoreInst>(X)) ||
      Access.Reference != &X || Access.Graph->Reference != &X ||
      (Mode != RawHistoryMode::Prefix && Mode != RawHistoryMode::Returning)) {
    Fail(RawHistoryStatus::InvalidInput, "invalid mode, reference, or missing control/access graph");
    return R;
  }
  const auto &C = *Control.Graph;
  const auto &A = *Access.Graph;
  if (!Namespace || !Namespace->identity().valid() || !sameControl(Namespace->source(), C)) {
    Fail(RawHistoryStatus::IncompatibleNamespace, "raw-call namespace is missing or bound to different control provenance");
    return R;
  }
  RecursiveSCC SCC;
  InstructionIdentifiers IDs;
  ExternalInvocations Invocations;
  std::string Why;
  if (!collectInputs(C, SCC, IDs, Invocations, Why)) {
    Fail(RawHistoryStatus::InvalidInput, Why);
    return R;
  }
  // Reuse the checked builders to validate snapshots, including topology and
  // return facts. This is finite setup work, not enumeration of executions.
  auto CanonicalLocal = BuildLocalSequencingSummary(SCC, IDs);
  if (CanonicalLocal.Status != LocalSequencingStatus::SupportedAbstractModel || !CanonicalLocal.Graph) {
    Fail(CanonicalLocal.Status == LocalSequencingStatus::SupportedAbstractModel ?
             RawHistoryStatus::Unknown : localStatus(CanonicalLocal.Status),
         "current module is not eligible for local sequencing");
    for (const auto &Reason : CanonicalLocal.Reasons) R.Reasons.push_back(Reason.Message);
    return R;
  }
  if (!sameLocal(*Local.Graph, *CanonicalLocal.Graph)) {
    Fail(RawHistoryStatus::InvalidInput, "local graph/return facts do not match original instruction provenance");
    return R;
  }
  auto CanonicalControl = BuildRecursiveControlAutomaton(SCC, IDs, CanonicalLocal.Graph->Returns, Invocations);
  if (!CanonicalControl.Graph || !sameControl(C, *CanonicalControl.Graph)) {
    Fail(RawHistoryStatus::InvalidInput, "control graph does not match original local/control provenance");
    return R;
  }
  auto ExpectedAccess = BuildAccessAutomaton(Control, X);
  if (!ExpectedAccess.Graph || A.Before != ExpectedAccess.Graph->Before ||
      !sameDFA(A.DFA, ExpectedAccess.Graph->DFA) || !samePoints(A.Points, C.Points) ||
      !sameEntries(A.Entries, C.Entries) || !sameInvocations(A.Invocations, C.Invocations)) {
    Fail(RawHistoryStatus::InvalidInput, "access graph lacks exact original control/endpoint provenance");
    return R;
  }
  auto Entry = std::find_if(C.Entries.begin(), C.Entries.end(), [&](const ControlEntry &E) {
    return E.Name == SelectedEntry;
  });
  auto Initial = A.DFA.entries().find(SelectedEntry);
  if (Entry == C.Entries.end() || Initial == A.DFA.entries().end()) {
    Fail(RawHistoryStatus::InvalidInput, "selected function entry is absent");
    return R;
  }
  auto G = std::make_unique<RawHistoryGraph>(*Local.Graph, C, A);
  G->Mode = Mode;
  G->EntryName = SelectedEntry;
  G->EntryFunction = Entry->Function;
  G->Reference = &X;
  G->BeforeReference = A.Before;
  G->Namespace = std::move(Namespace);
  using Key = std::tuple<const llvm::Function *, automata::DFAStateID, bool>;
  std::map<Key, RawHistoryStateID> Known;
  auto Intern = [&](const llvm::Function *F, automata::DFAStateID Q, bool Ended) {
    Key K(F, Q, Ended);
    auto Found = Known.find(K);
    if (Found != Known.end()) return Found->second;
    RawHistoryStateID ID(G->States.size());
    Known.emplace(K, ID);
    G->States.push_back({F, Q, Ended, {}, llvm::None});
    if (Ended) G->Accepting.insert(ID);
    return ID;
  };
  G->Initial = Intern(Entry->Function, Initial->second, false);
  std::map<automata::SymbolID, const RecursiveCallPoint *> Calls;
  for (const auto &Call : C.Calls) Calls.emplace(Call.Symbol, &Call);
  auto QueryOK = [&](const LocalPathQueryResult &Q) {
    if (Q.Status == LocalSequencingStatus::SupportedAbstractModel && Q.HasPath) return true;
    Fail(Q.Status == LocalSequencingStatus::SupportedAbstractModel ? RawHistoryStatus::Unknown : localStatus(Q.Status),
         "local prerequisite query has no complete answer");
    for (const auto &Reason : Q.Reasons) R.Reasons.push_back(Reason.Message);
    return false;
  };
  // Reachable-state BFS. Pointer keys identify functions; they never determine
  // traversal order. Calls are visited in ascending original-symbol order.
  for (std::size_t Index = 0; Index < G->States.size(); ++Index) {
    const auto State = G->States[Index]; // Intern can reallocate the vector.
    if (State.Ended) continue;
    const auto &Source = A.DFA.states()[State.SourceState.Value];
    for (const auto &E : Source.Transitions) {
      const auto &Call = *Calls.at(E.first); // Canonical provenance checked above.
      if (Call.Call->getFunction() != State.Function || !Source.Members.count(Call.Before)) {
        Fail(RawHistoryStatus::InvalidInput, "call transition has inconsistent caller/source-state provenance");
        return R;
      }
      auto Q = Mode == RawHistoryMode::Prefix ? Reach(Local, *State.Function, *Call.Call) :
          ReturnsThroughCall(Local, *State.Function, *Call.Call);
      if (!QueryOK(Q)) return R;
      if (!*Q.HasPath) continue;
      auto Target = Intern(Call.Callee, E.second, false);
      G->States[Index].Calls.emplace(E.first,
          RawHistoryCallEdge{Target, Call.Call, E.first, std::move(Q.Witness)});
    }
    if (State.Function == X.getFunction() && Source.Members.count(A.Before) &&
        A.DFA.acceptingStates().count(State.SourceState)) {
      auto Q = Mode == RawHistoryMode::Prefix ? Reach(Local, *State.Function, X) :
          ReturnsThrough(Local, *State.Function, X);
      if (!QueryOK(Q)) return R;
      if (*Q.HasPath) {
        auto Target = Intern(State.Function, State.SourceState, true);
        G->States[Index].End = RawHistoryEndEdge{Target, std::move(Q.Witness)};
      }
    }
  }
  R.Status = RawHistoryStatus::SupportedAbstractModel;
  R.Graph = std::move(G);
  return R;
}

RawHistoryResult BuildReturningRawHistoryResiduals(const RawHistoryResult &Prefix) {
  RawHistoryResult R;
  auto Fail = [&](RawHistoryStatus Status, const std::string &Why) {
    R.Status = Status;
    R.Reasons.push_back(Why);
  };
  if (Prefix.Status != RawHistoryStatus::SupportedAbstractModel) {
    R.Status = Prefix.Status;
    R.Reasons = Prefix.Reasons;
    R.Reasons.push_back("Prefix coverage unavailable for Returning residuals");
    return R;
  }
  if (!Prefix.Graph) {
    Fail(RawHistoryStatus::Unknown, "missing Prefix graph");
    return R;
  }
  const auto &P = *Prefix.Graph;
  if (P.Mode != RawHistoryMode::Prefix || !P.Reference) {
    Fail(RawHistoryStatus::InvalidInput, "Returning residuals require an exact original Prefix graph");
    return R;
  }
  LocalSequencingResult Local;
  Local.Status = LocalSequencingStatus::SupportedAbstractModel;
  Local.Graph = std::make_unique<LocalSequencingGraph>(P.SourceLocal);
  RecursiveControlAutomaton Control;
  Control.Status = ControlAutomatonStatus::SupportedAbstractModel;
  Control.Graph = std::make_unique<AncestryGraph>(P.SourceControl);
  AccessAutomaton Access;
  Access.Status = AccessAutomatonStatus::SupportedAbstractModel;
  Access.Reference = P.Reference;
  Access.Graph = std::make_unique<AccessGraph>(P.SourceAccess);
  auto Checked = BuildRawHistoryValidator(RawHistoryMode::Prefix, Local, Control,
      Access, P.EntryName, *P.Reference, P.Namespace);
  if (Checked.Status != RawHistoryStatus::SupportedAbstractModel || !Checked.Graph) {
    R.Status = Checked.Status == RawHistoryStatus::SupportedAbstractModel ?
        RawHistoryStatus::Unknown : Checked.Status;
    R.Reasons = std::move(Checked.Reasons);
    R.Reasons.push_back("Prefix source provenance failed residual validation");
    return R;
  }
  const auto &Expected = *Checked.Graph;
  bool Matches = P.EntryFunction == Expected.EntryFunction && P.Initial == Expected.Initial &&
      P.BeforeReference == Expected.BeforeReference && P.Accepting == Expected.Accepting &&
      sameVector(P.States, Expected.States, [](const RawHistoryState &X, const RawHistoryState &Y) {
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
  if (!Matches) {
    Fail(RawHistoryStatus::InvalidInput, "Prefix state IDs/edges do not match their original provenance");
    return R;
  }
  auto G = std::make_unique<RawHistoryGraph>(Expected);
  G->Mode = RawHistoryMode::Returning;
  auto Complete = [&](const LocalPathQueryResult &Q) {
    if (Q.Status == LocalSequencingStatus::SupportedAbstractModel && Q.HasPath) return true;
    Fail(Q.Status == LocalSequencingStatus::SupportedAbstractModel ? RawHistoryStatus::Unknown :
         localStatus(Q.Status), "Returning residual prerequisite lacks complete coverage");
    for (const auto &Reason : Q.Reasons) R.Reasons.push_back(Reason.Message);
    return false;
  };
  for (auto &State : G->States) {
    if (State.Ended) continue;
    for (auto E = State.Calls.begin(); E != State.Calls.end();) {
      auto Q = ReturnsThroughCall(Local, *State.Function, *E->second.Call);
      if (!Complete(Q)) return R;
      if (!*Q.HasPath) E = State.Calls.erase(E);
      else { E->second.LocalWitness = std::move(Q.Witness); ++E; }
    }
    if (State.End) {
      auto Q = ReturnsThrough(Local, *State.Function, *G->Reference);
      if (!Complete(Q)) return R;
      if (!*Q.HasPath) State.End = llvm::None;
      else State.End->LocalWitness = std::move(Q.Witness);
    }
  }
  R.Status = RawHistoryStatus::SupportedAbstractModel;
  R.Graph = std::move(G);
  return R;
}

} // namespace hello_module
