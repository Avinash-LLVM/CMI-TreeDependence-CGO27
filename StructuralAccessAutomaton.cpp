#include "StructuralAccessAutomaton.h"

#include "llvm/IR/DataLayout.h"
#include "llvm/IR/Instructions.h"

#include <algorithm>
#include <set>

namespace hello_module {

CanonicalTreeSymbols::CanonicalTreeSymbols(llvm::StructType *Schema, unsigned AS,
    const std::vector<unsigned> &ChildFields, const std::string &Label)
    : Schema(Schema), AddressSpace(AS), Namespace(automata::AlphabetNamespace::create(Label)) {
  std::set<unsigned> Ordered(ChildFields.begin(), ChildFields.end());
  for (auto Field : Ordered)
    Fields.emplace(Field, automata::SymbolID(Fields.size()));
}

std::shared_ptr<const CanonicalTreeSymbols> CanonicalTreeSymbols::create(
    llvm::StructType *Schema, unsigned AS, const std::vector<unsigned> &Fields,
    const std::string &Label) {
  return std::shared_ptr<const CanonicalTreeSymbols>(new CanonicalTreeSymbols(Schema, AS, Fields, Label));
}

namespace {
bool specialFormal(const llvm::Argument &Arg) {
  auto Attrs = Arg.getParent()->getAttributes().getParamAttributes(Arg.getArgNo());
  for (auto Kind : {llvm::Attribute::ByVal, llvm::Attribute::InAlloca, llvm::Attribute::StructRet,
                    llvm::Attribute::InReg, llvm::Attribute::Nest,
                    llvm::Attribute::SwiftSelf, llvm::Attribute::SwiftError})
    if (Attrs.hasAttribute(Kind))
      return true;
  return false;
}

bool sameOffset(const llvm::APInt &Offset, std::uint64_t Value) {
  return !Offset.isNegative() && Offset.getActiveBits() <= 64 && Offset.getZExtValue() == Value;
}

bool overlaps(const SymbolicAddress &Address, std::uint64_t Bytes,
              std::uint64_t FieldOffset, std::uint64_t FieldBytes) {
  unsigned Bits = std::max(65u, Address.ByteOffset.getBitWidth()) + 1;
  auto Begin = Address.ByteOffset.sext(Bits);
  auto End = Begin + llvm::APInt(Bits, Bytes);
  return Begin.slt(llvm::APInt(Bits, FieldOffset + FieldBytes)) &&
         End.sgt(llvm::APInt(Bits, FieldOffset));
}
} // namespace

StructuralAccessResult BuildStructuralAccessAutomaton(
    const AccessAutomaton &Access, const RecursiveControlAutomaton &Control,
    const std::vector<RecursivePointerCall> &PointerCalls,
    const TreeModelConfig &Config, const llvm::DataLayout &DL) {
  StructuralAccessResult Result;
  auto Fail = [&](StructuralAccessStatus Status, const std::string &Reason) {
    Result.Status = Status;
    Result.Reasons.push_back(Reason);
  };
  if (Access.Status == AccessAutomatonStatus::Unsupported ||
      Control.Status == ControlAutomatonStatus::Unsupported) {
    Fail(StructuralAccessStatus::Unsupported, "unsupported access/control input");
    for (const auto &Reason : Control.Reasons)
      Result.Reasons.push_back(Reason.Message);
    for (const auto &Reason : Access.Reasons)
      Result.Reasons.push_back(Reason.Message);
    return Result;
  }
  if (Access.Status != AccessAutomatonStatus::SupportedAbstractModel || !Access.Graph || !Control.Graph) {
    Fail(StructuralAccessStatus::InvalidInput, "invalid or missing access/control graph");
    return Result;
  }
  if (!Config.NodeSchema || !Config.Symbols ||
      Config.Symbols->schema() != Config.NodeSchema ||
      Config.Symbols->addressSpace() != Config.NodeAddressSpace ||
      !Config.Symbols->nameSpace().valid()) {
    Fail(StructuralAccessStatus::InvalidConfiguration, "schema/address space/canonical namespace mismatch");
    return Result;
  }
  const auto &Assumptions = Config.DeclaredAssumptions;
  if (!Assumptions.ProperTreeNoCyclesOrSharing || !Assumptions.ChildLinksUnchangedDuringTraversal ||
      !Assumptions.NodeObjectsDisjoint) {
    Fail(StructuralAccessStatus::InvalidConfiguration, "required tree assumptions were not declared");
    return Result;
  }
  auto NodeBytes = FixedAllocationBytes(Config.NodeSchema, DL);
  if (!NodeBytes || !*NodeBytes) {
    Fail(StructuralAccessStatus::Unknown, "node schema has unavailable/unsupported fixed layout");
    return Result;
  }
  auto *NodePointer = llvm::PointerType::get(Config.NodeSchema, Config.NodeAddressSpace);
  const auto &C = *Control.Graph;
  const auto &A = *Access.Graph;
  if (!A.Reference || Access.Reference != A.Reference || A.Before.Value >= A.Points.size() ||
      A.Points[A.Before.Value].Instruction != A.Reference) {
    Fail(StructuralAccessStatus::InvalidInput, "missing/inconsistent access reference provenance");
    return Result;
  }
  for (const auto &Entry : C.Entries) {
    auto Selected = Config.NodeFormals.find(Entry.Function);
    if (Selected == Config.NodeFormals.end() || !Selected->second ||
        Selected->second->getParent() != Entry.Function ||
        Selected->second->getType() != NodePointer || specialFormal(*Selected->second)) {
      Fail(StructuralAccessStatus::InvalidConfiguration, "missing/incompatible/special selected node formal");
      return Result;
    }
  }
  std::set<unsigned> Fields(Config.ChildFields.begin(), Config.ChildFields.end());
  if (Fields.size() != Config.ChildFields.size() || Fields.size() != Config.Symbols->fields().size()) {
    Fail(StructuralAccessStatus::InvalidConfiguration, "duplicate or incompatible canonical child fields");
    return Result;
  }
  std::vector<ChildFieldLayout> Layouts;
  const auto *Layout = DL.getStructLayout(Config.NodeSchema);
  for (auto Field : Fields) {
    if (Field >= Config.NodeSchema->getNumElements() || !Config.Symbols->fields().count(Field) ||
        Config.NodeSchema->getElementType(Field) != NodePointer) {
      Fail(StructuralAccessStatus::InvalidConfiguration, "child field must be a node pointer in the configured address space");
      return Result;
    }
    Layouts.push_back({Field, Layout->getElementOffset(Field),
        DL.getTypeStoreSize(Config.NodeSchema->getElementType(Field)).getFixedSize(),
        Config.Symbols->fields().at(Field)});
  }
  // Conservatively scan all participating instructions, including unreachable
  // stores. Unresolved stores are not a proof of topology stability; the input
  // contract remains a declaration, even when no direct conflict is found.
  for (const auto &Entry : C.Entries)
    for (const auto &BB : *Entry.Function)
      for (const auto &I : BB)
        if (llvm::isa<llvm::StoreInst>(I)) {
          auto Description = DescribeMemoryAccess(I, DL);
          if (Description.Address && Description.AccessBytes &&
              Description.Address->Base == Config.NodeFormals.at(Entry.Function))
            for (const auto &Field : Layouts)
              if (overlaps(*Description.Address, *Description.AccessBytes, Field.Offset, Field.Bytes)) {
                Fail(StructuralAccessStatus::ContractConflict, "direct store overlaps configured child field " + std::to_string(Field.Index));
                return Result;
              }
        }
  auto Terminal = DescribeMemoryAccess(*A.Reference, DL);
  auto Selected = Config.NodeFormals.find(A.Reference->getFunction());
  if (!Terminal.Address || !Terminal.AccessBytes || Selected == Config.NodeFormals.end() ||
      Terminal.Address->Base != Selected->second || Terminal.AddressSpace != Config.NodeAddressSpace) {
    Fail(StructuralAccessStatus::Unknown, "reference is not described relative to its selected node formal: " + Terminal.Reason);
    return Result;
  }
  const auto &Offset = Terminal.Address->ByteOffset;
  unsigned Bits = std::max(65u, Offset.getBitWidth()) + 1;
  if (Offset.isNegative() || (Offset.zext(Bits) + llvm::APInt(Bits, *Terminal.AccessBytes))
                                .ugt(llvm::APInt(Bits, *NodeBytes))) {
    Fail(StructuralAccessStatus::Unknown, "reference's complete byte interval is outside the configured node");
    return Result;
  }
  // The access input must be the original control DFA with acceptance replaced.
  if (A.Points.size() != C.Points.size() || A.DFA.states().size() != C.DFA.states().size() ||
      A.DFA.entries() != C.DFA.entries() || A.DFA.symbols() != C.DFA.symbols() ||
      A.Entries.size() != C.Entries.size() || A.Invocations.size() != C.Invocations.size()) {
    Fail(StructuralAccessStatus::InvalidInput, "access/control provenance or DFA mismatch");
    return Result;
  }
  for (std::size_t Index = 0; Index < A.Points.size(); ++Index) {
    const auto &P = A.Points[Index];
    const auto &Q = C.Points[Index];
    if (P.Instruction != Q.Instruction || P.Block != Q.Block || P.Function != Q.Function ||
        P.Identifier != Q.Identifier) {
      Fail(StructuralAccessStatus::InvalidInput, "access/control original endpoint mismatch");
      return Result;
    }
  }
  for (std::size_t Index = 0; Index < A.Entries.size(); ++Index)
    if (A.Entries[Index].Name != C.Entries[Index].Name || A.Entries[Index].Function != C.Entries[Index].Function) {
      Fail(StructuralAccessStatus::InvalidInput, "access/control function-entry mismatch");
      return Result;
    }
  for (std::size_t Index = 0; Index < A.Invocations.size(); ++Index) {
    const auto &P = A.Invocations[Index];
    const auto &Q = C.Invocations[Index];
    if (P.Call != Q.Call || P.Invocation.ID != Q.Invocation.ID || P.Invocation.Caller != Q.Invocation.Caller ||
        P.Invocation.Callee != Q.Invocation.Callee || P.EntryName != Q.EntryName || P.Initial != Q.Initial) {
      Fail(StructuralAccessStatus::InvalidInput, "access/control invocation provenance mismatch");
      return Result;
    }
  }
  for (std::size_t Index = 0; Index < A.DFA.states().size(); ++Index)
    if (A.DFA.states()[Index].Members != C.DFA.states()[Index].Members ||
        A.DFA.states()[Index].Transitions != C.DFA.states()[Index].Transitions ||
        (A.DFA.acceptingStates().count(automata::DFAStateID(Index)) != 0) !=
            (A.DFA.states()[Index].Members.count(A.Before) != 0)) {
      Fail(StructuralAccessStatus::InvalidInput, "access/control state mismatch");
      return Result;
    }
  std::vector<StructuralCallMapping> Mappings;
  for (const auto &Call : C.Calls) {
    auto Record = std::find_if(PointerCalls.begin(), PointerCalls.end(), [&](const RecursivePointerCall &R) {
      return R.Call == Call.Call && R.ID == Call.Symbol.Value;
    });
    if (Record == PointerCalls.end() || Record->Caller != Call.Call->getFunction() || Record->Callee != Call.Callee) {
      Fail(StructuralAccessStatus::InvalidInput, "recursive symbol has no matching pointer-binding record");
      return Result;
    }
    auto CalleeNode = Config.NodeFormals.at(Record->Callee);
    auto CallerNode = Config.NodeFormals.at(Record->Caller);
    auto Binding = std::find_if(Record->Bindings.begin(), Record->Bindings.end(), [&](const RecursivePointerBinding &B) {
      return B.Formal == CalleeNode && B.FormalIndex == CalleeNode->getArgNo();
    });
    if (Binding == Record->Bindings.end()) {
      Fail(StructuralAccessStatus::InvalidInput, "selected node binding is missing");
      return Result;
    }
    if (Binding->Actual != Call.Call->getArgOperand(CalleeNode->getArgNo())) {
      Fail(StructuralAccessStatus::InvalidInput, "selected binding does not match the actual call operand");
      return Result;
    }
    if (!Record->UnsupportedReasons.empty() || Binding->Status == PointerBindingStatus::Unsupported) {
      Fail(StructuralAccessStatus::Unsupported, "selected node binding has unsupported passing/calling semantics");
      return Result;
    }
    if (Binding->Status != PointerBindingStatus::Described ||
        Binding->FormalAddressSpace != Config.NodeAddressSpace || Binding->ActualAddressSpace != Config.NodeAddressSpace) {
      Fail(StructuralAccessStatus::Unknown, "selected node actual/source slot cannot be structurally mapped");
      return Result;
    }
    llvm::Optional<automata::SymbolID> Symbol;
    if (Binding->ArgumentSource && Binding->ArgumentSource->Argument == CallerNode &&
        Binding->PeeledActual == CallerNode) {
      // Unchanged selected-node forwarding is the empty structural step.
    } else if (Binding->LoadSource) {
      const auto &Load = *Binding->LoadSource;
      const auto &Slot = Load.Slot;
      bool LoadRecorded = std::any_of(C.Points.begin(), C.Points.end(), [&](const ControlPoint &P) {
        return P.Instruction == Load.Load && P.Identifier && *P.Identifier == Load.ID;
      });
      if (!LoadRecorded || Binding->PeeledActual != Load.Load || Slot.OriginalPointer != Load.Load->getPointerOperand()) {
        Fail(StructuralAccessStatus::InvalidInput, "pointer-load identity/ID/source-slot provenance mismatch");
        return Result;
      }
      if (Load.Atomic || Load.Volatile) {
        Fail(StructuralAccessStatus::Unsupported, "child mapping requires an ordinary non-atomic/non-volatile pointer load");
        return Result;
      }
      if (Load.Load->getType() != NodePointer || Load.LoadedPointerAddressSpace != Config.NodeAddressSpace ||
          Slot.Status != MemoryAccessStatus::Described || !Slot.Address || !Slot.AccessBytes ||
          Slot.AddressSpace != Config.NodeAddressSpace ||
          Slot.Address->BaseKind != AddressBaseKind::Argument || Slot.Address->Base != CallerNode) {
        Fail(StructuralAccessStatus::Unknown, "loaded node-pointer representation or selected-argument slot mismatch");
        return Result;
      }
      for (const auto &Field : Layouts)
        if (sameOffset(Slot.Address->ByteOffset, Field.Offset) && *Slot.AccessBytes == Field.Bytes)
          Symbol = Field.Symbol;
      if (!Symbol) {
        Fail(StructuralAccessStatus::Unknown, "pointer load is not exactly a configured child field interval");
        return Result;
      }
    } else {
      Fail(StructuralAccessStatus::Unknown, "actual is not selected-node forwarding or a configured child load");
      return Result;
    }
    Mappings.push_back({Call.Symbol, Symbol, *Record, CalleeNode->getArgNo()});
  }
  // Allocate a fresh graph only after all checks succeed; no partial graph leaks.
  std::unique_ptr<StructuralAccessGraph> Graph(new StructuralAccessGraph);
  Graph->Config = Config;
  Graph->Fields = std::move(Layouts);
  Graph->Mappings = std::move(Mappings);
  Graph->SourceAccessDFA = A.DFA;
  Graph->SourceControlPoints = A.Points;
  Graph->Entries = A.Entries;
  Graph->Terminal = {A.Reference, A.Before, std::move(Terminal), *NodeBytes};
  for (std::size_t Index = 0; Index < A.DFA.states().size(); ++Index) {
    auto State = Graph->RelabeledNFA.addState();
    Graph->SourceStateForNFA.push_back(automata::DFAStateID(Index));
    if (A.DFA.acceptingStates().count(automata::DFAStateID(Index)))
      Graph->RelabeledNFA.setAccepting(State);
  }
  for (const auto &Field : Graph->Fields)
    Graph->RelabeledNFA.addSymbol(Field.Symbol);
  for (const auto &Entry : A.DFA.entries())
    Graph->RelabeledNFA.addEntry(Entry.first, automata::NFAStateID(Entry.second.Value));
  for (std::size_t Index = 0; Index < A.DFA.states().size(); ++Index)
    for (const auto &Edge : A.DFA.states()[Index].Transitions) {
      auto Mapping = std::find_if(Graph->Mappings.begin(), Graph->Mappings.end(), [&](const StructuralCallMapping &M) {
        return M.SourceSymbol == Edge.first;
      });
      if (Mapping == Graph->Mappings.end()) {
        Fail(StructuralAccessStatus::InvalidInput, "access transition lacks a structural symbol mapping");
        return Result;
      }
      if (Mapping->StructuralSymbol)
        Graph->RelabeledNFA.addTransition(automata::NFAStateID(Index), *Mapping->StructuralSymbol,
                                          automata::NFAStateID(Edge.second.Value));
      else
        Graph->RelabeledNFA.addEpsilon(automata::NFAStateID(Index), automata::NFAStateID(Edge.second.Value));
    }
  Graph->DFA = automata::determinize(Graph->RelabeledNFA);
  for (const auto &Invocation : A.Invocations)
    Graph->Invocations.push_back({Invocation, Graph->DFA.entries().at(Invocation.EntryName)});
  Result.Status = StructuralAccessStatus::SupportedUnderTreeContract;
  Result.Graph = std::move(Graph);
  return Result;
}

} // namespace hello_module
