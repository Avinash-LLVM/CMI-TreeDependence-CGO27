#include "LiftValidation.h"

#include "llvm/IR/Instructions.h"
#include "llvm/IR/Module.h"

#include <algorithm>

namespace hello_module {
namespace detail {
namespace {

template <class T, class Equal>
bool sameVector(const std::vector<T> &A, const std::vector<T> &B, Equal Eq) {
  return A.size() == B.size() && std::equal(A.begin(), A.end(), B.begin(), Eq);
}
bool sameInteger(const llvm::APInt &A, const llvm::APInt &B) {
  return A.getBitWidth() == B.getBitWidth() && A == B;
}
bool sameMemory(const MemoryAccessDescription &A, const MemoryAccessDescription &B) {
  if (A.Status != B.Status || A.Kind != B.Kind || A.OriginalPointer != B.OriginalPointer ||
      A.AddressSpace != B.AddressSpace || A.AccessBytes != B.AccessBytes ||
      bool(A.Address) != bool(B.Address) || A.Reason != B.Reason)
    return false;
  return !A.Address || (A.Address->Base == B.Address->Base &&
      A.Address->BaseKind == B.Address->BaseKind &&
      sameInteger(A.Address->ByteOffset, B.Address->ByteOffset));
}
bool sameBinding(const RecursivePointerBinding &A, const RecursivePointerBinding &B) {
  if (A.Formal != B.Formal || A.FormalIndex != B.FormalIndex || A.Actual != B.Actual ||
      A.PeeledActual != B.PeeledActual || A.FormalAddressSpace != B.FormalAddressSpace ||
      A.ActualAddressSpace != B.ActualAddressSpace || A.FormalAttributes != B.FormalAttributes ||
      A.CallSiteAttributes != B.CallSiteAttributes || A.Status != B.Status || A.Form != B.Form ||
      A.Reasons != B.Reasons || bool(A.ArgumentSource) != bool(B.ArgumentSource) ||
      bool(A.LoadSource) != bool(B.LoadSource))
    return false;
  if (A.ArgumentSource && (A.ArgumentSource->Argument != B.ArgumentSource->Argument ||
      A.ArgumentSource->Index != B.ArgumentSource->Index ||
      A.ArgumentSource->Attributes != B.ArgumentSource->Attributes))
    return false;
  if (A.LoadSource) {
    const auto &X = *A.LoadSource;
    const auto &Y = *B.LoadSource;
    if (X.Load != Y.Load || X.ID != Y.ID || !sameMemory(X.Slot, Y.Slot) ||
        X.LoadedPointerAddressSpace != Y.LoadedPointerAddressSpace || X.Volatile != Y.Volatile ||
        X.Atomic != Y.Atomic || X.Ordering != Y.Ordering || X.SyncScopeID != Y.SyncScopeID ||
        X.Alignment != Y.Alignment)
      return false;
  }
  return true;
}
bool sameCall(const RecursivePointerCall &A, const RecursivePointerCall &B) {
  return A.Call == B.Call && A.ID == B.ID && A.Caller == B.Caller && A.Callee == B.Callee &&
      A.CallCallingConvention == B.CallCallingConvention &&
      A.CalleeCallingConvention == B.CalleeCallingConvention &&
      A.UnsupportedReasons == B.UnsupportedReasons && sameVector(A.Bindings, B.Bindings, sameBinding);
}
bool sameNFA(const automata::NFA &A, const automata::NFA &B) {
  return A.symbols() == B.symbols() && A.entries() == B.entries() &&
      A.acceptingStates() == B.acceptingStates() &&
      sameVector(A.states(), B.states(), [](const automata::NFA::State &X,
                                           const automata::NFA::State &Y) {
        return X.Epsilon == Y.Epsilon && X.Transitions == Y.Transitions;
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
bool sameAssumptions(const TreeInputAssumptions &A, const TreeInputAssumptions &B) {
  return A.ProperTreeNoCyclesOrSharing == B.ProperTreeNoCyclesOrSharing &&
      A.ChildLinksUnchangedDuringTraversal == B.ChildLinksUnchangedDuringTraversal &&
      A.NodeObjectsDisjoint == B.NodeObjectsDisjoint;
}
bool sameConfig(const TreeModelConfig &A, const TreeModelConfig &B) {
  return A.NodeSchema == B.NodeSchema && A.NodeAddressSpace == B.NodeAddressSpace &&
      A.NodeFormals == B.NodeFormals && A.ChildFields == B.ChildFields && A.Symbols && B.Symbols &&
      A.Symbols->nameSpace().compatible(B.Symbols->nameSpace()) &&
      A.Symbols->schema() == B.Symbols->schema() &&
      A.Symbols->addressSpace() == B.Symbols->addressSpace() &&
      A.Symbols->fields() == B.Symbols->fields() && sameAssumptions(A.DeclaredAssumptions, B.DeclaredAssumptions);
}
bool sameStructural(const StructuralAccessGraph &A, const StructuralAccessGraph &B) {
  return sameConfig(A.Config, B.Config) && sameVector(A.Fields, B.Fields,
      [](const ChildFieldLayout &X, const ChildFieldLayout &Y) {
        return X.Index == Y.Index && X.Offset == Y.Offset && X.Bytes == Y.Bytes && X.Symbol == Y.Symbol;
      }) && sameVector(A.Mappings, B.Mappings,
      [](const StructuralCallMapping &X, const StructuralCallMapping &Y) {
        return X.SourceSymbol == Y.SourceSymbol && X.StructuralSymbol == Y.StructuralSymbol &&
            X.SelectedFormalIndex == Y.SelectedFormalIndex && sameCall(X.Provenance, Y.Provenance);
      }) && sameDFA(A.SourceAccessDFA, B.SourceAccessDFA) &&
      sameVector(A.SourceControlPoints, B.SourceControlPoints, samePoint) &&
      sameVector(A.Entries, B.Entries, sameEntry) &&
      sameVector(A.Invocations, B.Invocations,
      [](const StructuralInvocationEntry &X, const StructuralInvocationEntry &Y) {
        return sameInvocation(X.Source, Y.Source) && X.StructuralInitial == Y.StructuralInitial;
      }) && sameNFA(A.RelabeledNFA, B.RelabeledNFA) && sameDFA(A.DFA, B.DFA) &&
      A.SourceStateForNFA == B.SourceStateForNFA &&
      A.Terminal.Reference == B.Terminal.Reference &&
      A.Terminal.BeforeReference == B.Terminal.BeforeReference &&
      A.Terminal.NodeBytes == B.Terminal.NodeBytes && sameMemory(A.Terminal.Address, B.Terminal.Address);
}
bool sameRoots(const RootComparisonContext &A, const RootComparisonContext &B) {
  return A.Relationship == B.Relationship && A.Declaration == B.Declaration &&
      A.TreeContractCoversBothContexts == B.TreeContractCoversBothContexts;
}
bool sameProduct(const automata::ProductDFA &A, const automata::ProductDFA &B) {
  const auto &X = A.selectedEntries();
  const auto &Y = B.selectedEntries();
  return A.alphabetNamespace().compatible(B.alphabetNamespace()) && A.symbols() == B.symbols() &&
      A.acceptingStates() == B.acceptingStates() && A.initialState() == B.initialState() &&
      X.LeftName == Y.LeftName && X.RightName == Y.RightName &&
      X.LeftInitial == Y.LeftInitial && X.RightInitial == Y.RightInitial &&
      sameVector(A.states(), B.states(), [](const automata::ProductDFA::State &P,
                                           const automata::ProductDFA::State &Q) {
        return P.Left == Q.Left && P.Right == Q.Right && P.Transitions == Q.Transitions;
      });
}
bool sameKMetadata(const CommonLocationGraph &A, const CommonLocationGraph &B) {
  return sameRoots(A.Roots, B.Roots) && A.Precision == B.Precision && A.EmptyReason == B.EmptyReason &&
      bool(A.Overlap) == bool(B.Overlap) && (!A.Overlap ||
        (sameInteger(A.Overlap->Begin, B.Overlap->Begin) && sameInteger(A.Overlap->End, B.Overlap->End))) &&
      A.Paths && B.Paths && sameProduct(*A.Paths, *B.Paths);
}
bool sameRaw(const RawHistoryGraph &A, const RawHistoryGraph &B) {
  // SourceLocal/Control/Access are validated by the original canonical builder.
  return A.Mode == B.Mode && A.EntryName == B.EntryName && A.EntryFunction == B.EntryFunction &&
      A.Reference == B.Reference && A.BeforeReference == B.BeforeReference &&
      A.Initial == B.Initial && A.Accepting == B.Accepting && A.Namespace && B.Namespace &&
      A.Namespace->identity().compatible(B.Namespace->identity()) &&
      sameVector(A.States, B.States, [](const RawHistoryState &X, const RawHistoryState &Y) {
        if (X.Function != Y.Function || X.SourceState != Y.SourceState || X.Ended != Y.Ended ||
            X.Calls.size() != Y.Calls.size() || bool(X.End) != bool(Y.End)) return false;
        for (const auto &Edge : X.Calls) {
          auto Found = Y.Calls.find(Edge.first);
          if (Found == Y.Calls.end() || Edge.second.Target != Found->second.Target ||
              Edge.second.Call != Found->second.Call || Edge.second.OriginalSymbol != Found->second.OriginalSymbol ||
              Edge.second.LocalWitness != Found->second.LocalWitness) return false;
        }
        return !X.End || (X.End->Target == Y.End->Target && X.End->LocalWitness == Y.End->LocalWitness);
      });
}
LiftStatus propagate(CommonLocationStatus S) {
  switch (S) {
  case CommonLocationStatus::Unknown: return LiftStatus::Unknown;
  case CommonLocationStatus::Unsupported: return LiftStatus::Unsupported;
  case CommonLocationStatus::IncompatibleConfiguration: return LiftStatus::IncompatibleConfiguration;
  case CommonLocationStatus::ContractConflict: return LiftStatus::ContractConflict;
  default: return LiftStatus::InvalidInput;
  }
}
LiftStatus propagate(RawHistoryStatus S) {
  switch (S) {
  case RawHistoryStatus::Unknown: return LiftStatus::Unknown;
  case RawHistoryStatus::Unsupported: return LiftStatus::Unsupported;
  case RawHistoryStatus::IncompatibleNamespace: return LiftStatus::IncompatibleNamespace;
  default: return LiftStatus::InvalidInput;
  }
}
LiftStatus propagate(StructuralAccessStatus S) {
  switch (S) {
  case StructuralAccessStatus::Unknown: return LiftStatus::Unknown;
  case StructuralAccessStatus::Unsupported: return LiftStatus::Unsupported;
  case StructuralAccessStatus::InvalidConfiguration: return LiftStatus::IncompatibleConfiguration;
  case StructuralAccessStatus::ContractConflict: return LiftStatus::ContractConflict;
  default: return LiftStatus::InvalidInput;
  }
}

RawHistoryResult canonicalPrefix(const RawHistoryGraph &P) {
  RawHistoryResult Failure;
  if (P.Mode != RawHistoryMode::Prefix || !P.Reference) {
    Failure.Reasons.push_back("binding must be an exact Prefix graph");
    return Failure;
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
  return BuildRawHistoryValidator(RawHistoryMode::Prefix, Local, Control, Access,
                                 P.EntryName, *P.Reference, P.Namespace);
}

StructuralAccessResult canonicalStructural(const StructuralAccessGraph &Original,
                                           const RawHistoryGraph &P) {
  RecursiveSCC SCC;
  InstructionIdentifiers IDs;
  for (const auto &Entry : P.SourceControl.Entries) SCC.Functions.push_back(Entry.Function);
  for (const auto &Point : P.SourceControl.Points)
    if (Point.Instruction) IDs[Point.Instruction] = *Point.Identifier;
  const auto &DL = P.Reference->getModule()->getDataLayout();
  auto PointerCalls = DescribeRecursivePointerArguments(SCC, IDs, DL);
  RecursiveControlAutomaton Control;
  Control.Status = ControlAutomatonStatus::SupportedAbstractModel;
  Control.Graph = std::make_unique<AncestryGraph>(P.SourceControl);
  AccessAutomaton Access;
  Access.Status = AccessAutomatonStatus::SupportedAbstractModel;
  Access.Reference = P.Reference;
  Access.Graph = std::make_unique<AccessGraph>(P.SourceAccess);
  return BuildStructuralAccessAutomaton(Access, Control, PointerCalls, Original.Config, DL);
}

} // namespace

CheckedLiftSources ValidateLiftSources(const CommonLocationAutomaton &K,
    const RawHistoryResult &LeftPrefix, const RawHistoryResult &RightPrefix,
    std::shared_ptr<const PairEncodingNamespace> Encoding) {
  CheckedLiftSources Result;
  auto Fail = [&](LiftStatus Status, const std::string &Why) {
    Result.Status = Status;
    Result.Reasons.push_back(Why);
  };
  if (K.Status != CommonLocationStatus::SupportedUnderTreeContract) {
    Fail(propagate(K.Status), "K input is unsuccessful; no spatial lift");
    Result.Reasons.insert(Result.Reasons.end(), K.Reasons.begin(), K.Reasons.end());
    return Result;
  }
  if (!K.Graph || !K.Graph->Paths) {
    Fail(LiftStatus::InvalidInput, "successful K input lacks its complete graph/product");
    return Result;
  }
  for (const auto &Side : {std::make_pair("left", &LeftPrefix), std::make_pair("right", &RightPrefix)}) {
    if (Side.second->Status != RawHistoryStatus::SupportedAbstractModel) {
      Fail(propagate(Side.second->Status), std::string(Side.first) + " Prefix coverage is unavailable");
      Result.Reasons.insert(Result.Reasons.end(), Side.second->Reasons.begin(), Side.second->Reasons.end());
      return Result;
    }
    if (!Side.second->Graph) {
      Fail(LiftStatus::Unknown, std::string(Side.first) + " successful Prefix input has no graph");
      return Result;
    }
  }
  const auto &L = *LeftPrefix.Graph;
  const auto &R = *RightPrefix.Graph;
  if (!Encoding || !Encoding->identity().valid() || !Encoding->rawNamespace() || !L.Namespace || !R.Namespace ||
      !L.Namespace->identity().compatible(R.Namespace->identity()) ||
      !L.Namespace->identity().compatible(Encoding->rawNamespace()->identity())) {
    Fail(LiftStatus::IncompatibleNamespace, "pair namespace and raw source namespaces are missing/incompatible");
    return Result;
  }
  if (!L.Reference || !R.Reference || Encoding->leftReference() != L.Reference ||
      Encoding->rightReference() != R.Reference || Encoding->leftBefore() != L.BeforeReference ||
      Encoding->rightBefore() != R.BeforeReference) {
    Fail(LiftStatus::InvalidInput, "pair endpoints differ from exact raw source reference provenance");
    return Result;
  }
  auto CL = canonicalPrefix(L), CR = canonicalPrefix(R);
  for (const auto &Side : {std::make_pair("left", &CL), std::make_pair("right", &CR)}) {
    if (Side.second->Status != RawHistoryStatus::SupportedAbstractModel || !Side.second->Graph) {
      Fail(Side.second->Status == RawHistoryStatus::SupportedAbstractModel ? LiftStatus::Unknown :
           propagate(Side.second->Status), std::string(Side.first) + " canonical raw provenance validation failed");
      Result.Reasons.insert(Result.Reasons.end(), Side.second->Reasons.begin(), Side.second->Reasons.end());
      return Result;
    }
  }
  if (!sameRaw(L, *CL.Graph) || !sameRaw(R, *CR.Graph)) {
    Fail(LiftStatus::InvalidInput, "raw Prefix state IDs/edges do not match canonical source provenance");
    return Result;
  }
  const auto &KG = *K.Graph;
  const auto &Entries = KG.Paths->selectedEntries();
  if (Entries.LeftName != L.EntryName || Entries.RightName != R.EntryName ||
      KG.LeftSource.Terminal.Reference != L.Reference || KG.RightSource.Terminal.Reference != R.Reference ||
      KG.LeftSource.Terminal.BeforeReference != L.BeforeReference ||
      KG.RightSource.Terminal.BeforeReference != R.BeforeReference) {
    Fail(LiftStatus::InvalidInput, "K selected entries/references do not match the exact pair source bindings");
    return Result;
  }
  if (!sameRoots(K.Roots, KG.Roots)) {
    Fail(LiftStatus::InvalidInput, "K result and graph disagree on root/joint-contract declarations");
    return Result;
  }
  // Re-describe current LLVM calls/slots and rebuild structural snapshots under
  // each ORIGINAL config. Do not impose equal NodeFormals or change K's contract.
  auto SL = canonicalStructural(KG.LeftSource, *CL.Graph);
  auto SR = canonicalStructural(KG.RightSource, *CR.Graph);
  for (const auto &Side : {std::make_pair("left", &SL), std::make_pair("right", &SR)}) {
    if (Side.second->Status != StructuralAccessStatus::SupportedUnderTreeContract || !Side.second->Graph) {
      Fail(Side.second->Status == StructuralAccessStatus::SupportedUnderTreeContract ? LiftStatus::InvalidInput :
           propagate(Side.second->Status), std::string(Side.first) + " structural source reconstruction failed");
      Result.Reasons.insert(Result.Reasons.end(), Side.second->Reasons.begin(), Side.second->Reasons.end());
      return Result;
    }
  }
  if (!sameStructural(KG.LeftSource, *SL.Graph) || !sameStructural(KG.RightSource, *SR.Graph)) {
    Fail(LiftStatus::InvalidInput, "structural mapping/layout/terminal/raw provenance differs from its canonical source");
    return Result;
  }
  auto ExpectedK = ConstructKDFA(SL, Entries.LeftName, SR, Entries.RightName, KG.Roots);
  if (ExpectedK.Status != CommonLocationStatus::SupportedUnderTreeContract || !ExpectedK.Graph) {
    Fail(ExpectedK.Status == CommonLocationStatus::SupportedUnderTreeContract ? LiftStatus::InvalidInput :
         propagate(ExpectedK.Status), "K metadata/configuration reconstruction failed");
    Result.Reasons.insert(Result.Reasons.end(), ExpectedK.Reasons.begin(), ExpectedK.Reasons.end());
    return Result;
  }
  if (!sameKMetadata(KG, *ExpectedK.Graph)) {
    Fail(LiftStatus::InvalidInput, "K product states/entries/overlap/precision differ from original spatial construction");
    return Result;
  }
  Result.Status = LiftStatus::SupportedUnderTreeContract;
  Result.Left = std::make_unique<RawHistoryGraph>(*CL.Graph);
  Result.Right = std::make_unique<RawHistoryGraph>(*CR.Graph);
  return Result;
}

} // namespace detail
} // namespace hello_module
