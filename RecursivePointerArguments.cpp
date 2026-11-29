#include "RecursivePointerArguments.h"

#include "llvm/ADT/DenseSet.h"
#include "llvm/IR/Function.h"
#include "llvm/IR/Instructions.h"
#include "llvm/IR/Operator.h"
#include "llvm/Support/raw_ostream.h"

#include <cassert>
#include <utility>

namespace hello_module {
namespace {
InstructionIdentifier idFor(const llvm::Instruction *I, const InstructionIdentifiers &IDs) {
  auto It = IDs.find(I);
  assert(It != IDs.end() && "Identifiers must cover the unchanged module");
  return It->second;
}

std::string specialPassing(llvm::AttributeSet Attributes) {
  for (auto Kind : {llvm::Attribute::ByVal, llvm::Attribute::InAlloca,
                    llvm::Attribute::StructRet, llvm::Attribute::InReg,
                    llvm::Attribute::Nest, llvm::Attribute::SwiftSelf,
                    llvm::Attribute::SwiftError})
    if (Attributes.hasAttribute(Kind))
      return "unmodeled parameter passing: " + Attributes.getAsString();
  return "";
}

void rejectPassing(RecursivePointerBinding &Binding, llvm::AttributeSet Attributes,
                   const char *Where) {
  auto Reason = specialPassing(Attributes);
  if (!Reason.empty()) {
    Binding.Status = PointerBindingStatus::Unsupported;
    Binding.Reasons.push_back(std::string(Where) + ": " + Reason);
  }
}
} // namespace

std::vector<RecursivePointerCall> DescribeRecursivePointerArguments(
    const RecursiveSCC &S, const InstructionIdentifiers &IDs, const llvm::DataLayout &DL) {
  llvm::DenseSet<const llvm::Function *> Members;
  for (const auto *F : S.Functions)
    Members.insert(F);
  std::vector<RecursivePointerCall> Result;
  for (const auto *F : S.Functions)
    for (const auto &BB : *F)
      for (const auto &I : BB) {
        const auto *Call = llvm::dyn_cast<llvm::CallBase>(&I);
        if (!Call)
          continue;
        const auto *Callee = Call->getCalledFunction();
        if (!Callee || !Members.count(Callee))
          continue;
        RecursivePointerCall Record{Call, idFor(Call, IDs), F, Callee,
            Call->getCallingConv(), Callee->getCallingConv(), {}, {}};
        if (!llvm::isa<llvm::CallInst>(Call))
          Record.UnsupportedReasons.push_back("non-ordinary call form (invoke/callbr)");
        if (Call->isMustTailCall())
          Record.UnsupportedReasons.push_back("musttail calling semantics are not modeled");
        if (Call->hasOperandBundles())
          Record.UnsupportedReasons.push_back("operand-bundle calling semantics are not modeled");
        if (Call->hasFnAttr(llvm::Attribute::ReturnsTwice) ||
            Callee->hasFnAttribute(llvm::Attribute::ReturnsTwice))
          Record.UnsupportedReasons.push_back("returns_twice calling semantics are not modeled");
        for (const auto &Formal : Callee->args()) {
          if (!Formal.getType()->isPointerTy())
            continue;
          unsigned Index = Formal.getArgNo();
          assert(Index < Call->arg_size() && "Fixed formal must have an actual");
          const auto *Actual = Call->getArgOperand(Index);
          RecursivePointerBinding Binding{&Formal, Index, Actual, Actual,
              Formal.getType()->getPointerAddressSpace(),
              Actual->getType()->getPointerAddressSpace(),
              Callee->getAttributes().getParamAttributes(Index),
              Call->getAttributes().getParamAttributes(Index)};
          bool ChangedSpace = false;
          while (const auto *Cast = llvm::dyn_cast<llvm::BitCastOperator>(Binding.PeeledActual)) {
            const auto *Operand = Cast->getOperand(0);
            if (!Operand->getType()->isPointerTy() ||
                Operand->getType()->getPointerAddressSpace() != Binding.ActualAddressSpace) {
              ChangedSpace = true;
              break;
            }
            Binding.PeeledActual = Operand;
          }
          if (ChangedSpace) {
            Binding.Reasons.push_back("actual pointer bitcast changes address space");
          } else if (const auto *Argument = llvm::dyn_cast<llvm::Argument>(Binding.PeeledActual)) {
            if (Argument->getParent() == F) {
              Binding.Form = PointerOperandForm::CallerArgument;
              auto Attributes = F->getAttributes().getParamAttributes(Argument->getArgNo());
              Binding.ArgumentSource = CallerArgumentSource{Argument, Argument->getArgNo(), Attributes};
              Binding.Status = PointerBindingStatus::Described;
              rejectPassing(Binding, Attributes, "caller argument");
            } else {
              Binding.Reasons.push_back("argument does not belong to the caller");
            }
          } else if (const auto *Load = llvm::dyn_cast<llvm::LoadInst>(Binding.PeeledActual)) {
            Binding.Form = PointerOperandForm::PointerLoad;
            auto Slot = DescribeMemoryAccess(*Load, DL);
            bool Described = Slot.Status == MemoryAccessStatus::Described;
            if (!Described)
              Binding.Reasons.push_back("pointer-load source slot: " + Slot.Reason);
            Binding.LoadSource = PointerLoadSource{Load, idFor(Load, IDs), std::move(Slot),
                Load->getType()->getPointerAddressSpace(), Load->isVolatile(), Load->isAtomic(),
                Load->getOrdering(), Load->getSyncScopeID(), Load->getAlignment()};
            Binding.Status = Described ? PointerBindingStatus::Described : PointerBindingStatus::Unknown;
            const auto &SourceSlot = Binding.LoadSource->Slot;
            if (SourceSlot.Address)
              if (const auto *Argument = llvm::dyn_cast<llvm::Argument>(SourceSlot.Address->Base))
                rejectPassing(Binding, Argument->getParent()->getAttributes()
                    .getParamAttributes(Argument->getArgNo()), "source-slot argument");
          } else if (llvm::isa<llvm::PHINode>(Binding.PeeledActual) ||
                     llvm::isa<llvm::SelectInst>(Binding.PeeledActual)) {
            Binding.Reasons.push_back("pointer PHI/select actual is not decomposed");
          } else if (const auto *GEP = llvm::dyn_cast<llvm::GEPOperator>(Binding.PeeledActual)) {
            Binding.Reasons.push_back(GEP->hasAllConstantIndices()
                ? "direct GEP actual is not modeled" : "dynamic-index GEP actual is not modeled");
          } else {
            Binding.Reasons.push_back("actual is not a caller pointer argument or pointer-valued load");
          }
          rejectPassing(Binding, Binding.FormalAttributes, "callee formal");
          rejectPassing(Binding, Binding.CallSiteAttributes, "call-site parameter");
          if (!Record.UnsupportedReasons.empty()) {
            Binding.Status = PointerBindingStatus::Unsupported;
            Binding.Reasons.insert(Binding.Reasons.end(), Record.UnsupportedReasons.begin(),
                                   Record.UnsupportedReasons.end());
          }
          Record.Bindings.push_back(std::move(Binding));
        }
        Result.push_back(std::move(Record));
      }
  return Result;
}

void PrintRecursivePointerCall(const RecursivePointerCall &C, llvm::raw_ostream &Out) {
  Out << "Pointer call " << C.ID << " caller ";
  C.Caller->printAsOperand(Out, false);
  Out << " callee ";
  C.Callee->printAsOperand(Out, false);
  Out << " pointer-bindings=" << C.Bindings.size() << " cc=" << C.CallCallingConvention
      << '/' << C.CalleeCallingConvention << '\n';
  for (const auto &Reason : C.UnsupportedReasons)
    Out << "  Unsupported call: " << Reason << '\n';
  for (const auto &B : C.Bindings) {
    Out << "  parameter " << B.FormalIndex << " formal=";
    B.Formal->printAsOperand(Out, false);
    Out << " actual=";
    B.Actual->printAsOperand(Out, false);
    Out << " formal-as=" << B.FormalAddressSpace << " actual-as=" << B.ActualAddressSpace
        << " status=" << (B.Status == PointerBindingStatus::Described ? "Described" :
                            B.Status == PointerBindingStatus::Unknown ? "Unknown" : "Unsupported")
        << " formal-attrs=[" << B.FormalAttributes.getAsString() << "] call-attrs=["
        << B.CallSiteAttributes.getAsString() << "]\n";
    if (B.ArgumentSource) {
      Out << "    caller-argument " << B.ArgumentSource->Index << " identity=";
      B.ArgumentSource->Argument->printAsOperand(Out, false);
      Out << " attrs=[" << B.ArgumentSource->Attributes.getAsString() << "]\n";
    }
    if (B.LoadSource) {
      const auto &L = *B.LoadSource;
      Out << "    pointer-load " << L.ID << " identity=";
      L.Load->printAsOperand(Out, false);
      Out << " result-as=" << L.LoadedPointerAddressSpace << " volatile=" << L.Volatile
          << " atomic=" << L.Atomic << " ordering=" << llvm::toIRString(L.Ordering)
          << " syncscope=" << L.SyncScopeID << " alignment=" << L.Alignment << '\n';
      Out << "    source-slot ";
      PrintMemoryAccessDescription(L.Slot, Out);
    }
    for (const auto &Reason : B.Reasons)
      Out << "    reason: " << Reason << '\n';
  }
}

} // namespace hello_module
