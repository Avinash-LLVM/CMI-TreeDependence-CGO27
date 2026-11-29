#include "CommonLocationAutomaton.h"

#include "llvm/IR/Instructions.h"

#include <algorithm>

namespace hello_module {
namespace {

CommonLocationStatus propagate(StructuralAccessStatus Status) {
  switch (Status) {
  case StructuralAccessStatus::Unknown: return CommonLocationStatus::Unknown;
  case StructuralAccessStatus::Unsupported: return CommonLocationStatus::Unsupported;
  case StructuralAccessStatus::InvalidConfiguration:
    return CommonLocationStatus::IncompatibleConfiguration;
  case StructuralAccessStatus::ContractConflict: return CommonLocationStatus::ContractConflict;
  default: return CommonLocationStatus::InvalidInput;
  }
}

bool declared(const TreeInputAssumptions &A) {
  return A.ProperTreeNoCyclesOrSharing && A.ChildLinksUnchangedDuringTraversal &&
         A.NodeObjectsDisjoint;
}

// These are consistency checks on successful builder outputs, not a new proof
// of tree shape, topology stability, or LLVM program feasibility.
std::string invalidConfig(const StructuralAccessGraph &G) {
  const auto &C = G.Config;
  if (!C.NodeSchema || !C.Symbols || !C.Symbols->nameSpace().valid() ||
      C.Symbols->schema() != C.NodeSchema ||
      C.Symbols->addressSpace() != C.NodeAddressSpace || !declared(C.DeclaredAssumptions))
    return "missing/inconsistent schema, address space, namespace, or declared tree assumptions";
  std::set<unsigned> Fields(C.ChildFields.begin(), C.ChildFields.end());
  if (Fields.size() != C.ChildFields.size() || Fields.size() != G.Fields.size() ||
      Fields.size() != C.Symbols->fields().size() || !G.Terminal.NodeBytes)
    return "inconsistent child-field configuration or node allocation size";
  std::set<unsigned> Seen;
  std::set<automata::SymbolID> Symbols;
  for (const auto &F : G.Fields) {
    auto Symbol = C.Symbols->fields().find(F.Index);
    if (!Fields.count(F.Index) || !Seen.insert(F.Index).second ||
        Symbol == C.Symbols->fields().end() || Symbol->second != F.Symbol ||
        !F.Bytes || F.Offset > G.Terminal.NodeBytes ||
        F.Bytes > G.Terminal.NodeBytes - F.Offset)
      return "inconsistent canonical field mapping or field byte interval";
    Symbols.insert(F.Symbol);
  }
  if (Symbols != G.DFA.symbols())
    return "structural DFA alphabet differs from configured field symbols";
  for (const auto &Entry : G.Entries) {
    auto Formal = C.NodeFormals.find(Entry.Function);
    if (!Entry.Function || Formal == C.NodeFormals.end() || !Formal->second ||
        Formal->second->getParent() != Entry.Function ||
        !Formal->second->getType()->isPointerTy() ||
        Formal->second->getType()->getPointerElementType() != C.NodeSchema ||
        Formal->second->getType()->getPointerAddressSpace() != C.NodeAddressSpace)
      return "missing/incompatible selected node formal";
  }
  return "";
}

std::string invalidReference(const StructuralAccessGraph &G) {
  const auto &T = G.Terminal;
  const auto &D = T.Address;
  if (!T.Reference || (!llvm::isa<llvm::LoadInst>(T.Reference) &&
                       !llvm::isa<llvm::StoreInst>(T.Reference)) ||
      D.Status != MemoryAccessStatus::Described || !D.Kind || !D.OriginalPointer ||
      !D.AddressSpace || *D.AddressSpace != G.Config.NodeAddressSpace ||
      !D.Address || !D.AccessBytes || D.Address->BaseKind != AddressBaseKind::Argument ||
      T.BeforeReference.Value >= G.SourceControlPoints.size() ||
      G.SourceControlPoints[T.BeforeReference.Value].Instruction != T.Reference)
    return "missing/inconsistent reference or terminal address provenance";
  auto Formal = G.Config.NodeFormals.find(T.Reference->getFunction());
  if (Formal == G.Config.NodeFormals.end() || D.Address->Base != Formal->second)
    return "reference is not relative to its selected node formal";
  if (const auto *Load = llvm::dyn_cast<llvm::LoadInst>(T.Reference)) {
    if (*D.Kind != MemoryAccessKind::Load || D.OriginalPointer != Load->getPointerOperand())
      return "load kind/pointer differs from reference provenance";
  } else {
    const auto *Store = llvm::cast<llvm::StoreInst>(T.Reference);
    if (*D.Kind != MemoryAccessKind::Store || D.OriginalPointer != Store->getPointerOperand())
      return "store kind/pointer differs from reference provenance";
  }
  const auto &Offset = D.Address->ByteOffset;
  unsigned Bits = std::max(65u, Offset.getBitWidth()) + 1;
  if (Offset.isNegative() ||
      (Offset.sext(Bits) + llvm::APInt(Bits, *D.AccessBytes)).ugt(llvm::APInt(Bits, T.NodeBytes)))
    return "reference byte interval lies outside the configured node";
  return "";
}

bool compatibleLayout(const StructuralAccessGraph &L, const StructuralAccessGraph &R) {
  if (L.Terminal.NodeBytes != R.Terminal.NodeBytes || L.Fields.size() != R.Fields.size())
    return false;
  for (const auto &LF : L.Fields) {
    auto RF = std::find_if(R.Fields.begin(), R.Fields.end(), [&](const ChildFieldLayout &F) {
      return F.Index == LF.Index;
    });
    if (RF == R.Fields.end() || LF.Offset != RF->Offset || LF.Bytes != RF->Bytes ||
        LF.Symbol != RF->Symbol)
      return false;
  }
  return true;
}
} // namespace

CommonLocationAutomaton ConstructKDFA(
    const StructuralAccessResult &Left, const std::string &LeftEntry,
    const StructuralAccessResult &Right, const std::string &RightEntry,
    const RootComparisonContext &Roots) {
  CommonLocationAutomaton Result;
  Result.Roots = Roots;
  auto Fail = [&](CommonLocationStatus Status, const std::string &Reason) {
    Result.Status = Status;
    Result.Reasons.push_back(Reason);
  };
  for (const auto &Side : {std::make_pair("left", &Left), std::make_pair("right", &Right)}) {
    if (Side.second->Status != StructuralAccessStatus::SupportedUnderTreeContract) {
      Fail(propagate(Side.second->Status), std::string(Side.first) + ": unsuccessful structural input");
      for (const auto &Reason : Side.second->Reasons)
        Result.Reasons.push_back(std::string(Side.first) + ": " + Reason);
      return Result;
    }
    if (!Side.second->Graph) {
      Fail(CommonLocationStatus::InvalidInput, std::string(Side.first) + ": successful input has no graph");
      return Result;
    }
    auto Error = invalidConfig(*Side.second->Graph);
    if (!Error.empty()) {
      Fail(CommonLocationStatus::IncompatibleConfiguration, std::string(Side.first) + ": " + Error);
      return Result;
    }
    Error = invalidReference(*Side.second->Graph);
    if (!Error.empty()) {
      Fail(CommonLocationStatus::InvalidInput, std::string(Side.first) + ": " + Error);
      return Result;
    }
  }
  const auto &L = *Left.Graph;
  const auto &R = *Right.Graph;
  if (L.Config.NodeSchema != R.Config.NodeSchema ||
      L.Config.NodeAddressSpace != R.Config.NodeAddressSpace ||
      !L.Config.Symbols->nameSpace().compatible(R.Config.Symbols->nameSpace()) ||
      !compatibleLayout(L, R)) {
    Fail(CommonLocationStatus::IncompatibleConfiguration,
         "operands differ in node schema, address space, canonical namespace, or node/field layout");
    return Result;
  }
  // Entry validation and root conditions precede all empty-result shortcuts.
  if (!L.DFA.entries().count(LeftEntry) || !R.DFA.entries().count(RightEntry)) {
    Fail(CommonLocationStatus::InvalidInput, "selected named entry does not exist in its operand");
    return Result;
  }
  if (Roots.Relationship != RootRelationship::SameRoot) {
    Fail(CommonLocationStatus::Unknown, "root relationship unresolved; explicitly declared SameRoot is required");
    return Result;
  }
  if (!Roots.TreeContractCoversBothContexts) {
    Fail(CommonLocationStatus::Unknown,
         "tree contract must be declared to cover both compared contexts jointly (including stable child links)");
    return Result;
  }

  const auto &LA = L.Terminal.Address;
  const auto &RA = R.Terminal.Address;
  // At least 66 bits accommodates signed offsets and the sum with any uint64
  // width; wider target offsets retain all bits. Never truncate to host integers.
  unsigned Bits = std::max({65u, LA.Address->ByteOffset.getBitWidth(),
                           RA.Address->ByteOffset.getBitWidth()}) + 1;
  auto LB = LA.Address->ByteOffset.sext(Bits);
  auto RB = RA.Address->ByteOffset.sext(Bits);
  auto LE = LB + llvm::APInt(Bits, *LA.AccessBytes);
  auto RE = RB + llvm::APInt(Bits, *RA.AccessBytes);
  auto Begin = LB.sgt(RB) ? LB : RB;
  auto End = LE.slt(RE) ? LE : RE;
  llvm::Optional<CommonByteInterval> Overlap;
  if (Begin.slt(End))
    Overlap = CommonByteInterval{Begin, End};

  // Disjoint bytes give an actual empty candidate language, using a temporary
  // empty accepting set. Both operands and their retained snapshots stay intact.
  auto LeftPaths = Overlap ? L.DFA : L.DFA.withAcceptingStates({});
  auto Product = automata::intersectDFA(
      automata::DFAOperand::fromDFA(LeftPaths, L.Config.Symbols->nameSpace()), LeftEntry,
      automata::DFAOperand::fromDFA(R.DFA, R.Config.Symbols->nameSpace()), RightEntry);
  if (Product.Status != automata::DFAIntersectionStatus::Success || !Product.Graph) {
    Fail(CommonLocationStatus::InvalidInput, "structural DFA product validation failed");
    Result.Reasons.insert(Result.Reasons.end(), Product.Reasons.begin(), Product.Reasons.end());
    return Result;
  }
  std::unique_ptr<CommonLocationGraph> Graph(new CommonLocationGraph);
  Graph->LeftSource = L;
  Graph->RightSource = R;
  Graph->Roots = Roots;
  Graph->Overlap = std::move(Overlap);
  Graph->Paths = std::move(Product.Graph);
  if (!Graph->Overlap)
    Graph->EmptyReason = EmptyCommonLocationReason::DisjointByteIntervals;
  else if (Graph->empty()) // Generic product creates reachable states only.
    Graph->EmptyReason = EmptyCommonLocationReason::DisjointPathLanguages;
  Result.Status = CommonLocationStatus::SupportedUnderTreeContract;
  Result.Graph = std::move(Graph);
  return Result;
}

} // namespace hello_module
