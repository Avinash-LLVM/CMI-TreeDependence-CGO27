#include "MemoryAccessDescription.h"

#include "llvm/IR/DataLayout.h"
#include "llvm/IR/GetElementPtrTypeIterator.h"
#include "llvm/IR/GlobalVariable.h"
#include "llvm/IR/Instructions.h"
#include "llvm/IR/Operator.h"
#include "llvm/Support/raw_ostream.h"

#include <limits>

namespace hello_module {
namespace {

// Reject scalable/unsized layouts before DataLayout APIs requiring fixed sizes.
// Also conservatively bound aggregate arithmetic before LLVM 10's uint64_t size
// calculations. The bound leaves headroom for alignment and bit conversion.
bool fixedLayout(llvm::Type *Ty, const llvm::DataLayout &DL) {
  if (!Ty->isSized())
    return false;
  const auto Limit = std::numeric_limits<std::uint64_t>::max() / 16;
  if (auto *V = llvm::dyn_cast<llvm::VectorType>(Ty))
    return !V->getElementCount().Scalable && fixedLayout(V->getElementType(), DL) &&
        DL.getTypeStoreSize(V->getElementType()).getFixedSize() <= Limit / V->getNumElements();
  if (auto *A = llvm::dyn_cast<llvm::ArrayType>(Ty)) {
    if (!fixedLayout(A->getElementType(), DL))
      return false;
    auto Size = DL.getTypeAllocSize(A->getElementType()).getFixedSize();
    return !Size || A->getNumElements() <= Limit / Size;
  }
  if (auto *S = llvm::dyn_cast<llvm::StructType>(Ty)) {
    std::uint64_t UpperBound = 0;
    for (auto *Element : S->elements()) {
      if (!fixedLayout(Element, DL))
        return false;
      auto Size = DL.getTypeAllocSize(Element).getFixedSize();
      auto Alignment = S->isPacked() ? 1u : DL.getABITypeAlignment(Element);
      if (Size > Limit || Alignment > Limit - Size ||
          UpperBound > Limit - Size - Alignment)
        return false;
      UpperBound += Size + Alignment;
    }
  }
  return true;
}

bool checkedGEPOffset(const llvm::GEPOperator &GEP, const llvm::DataLayout &DL,
                      llvm::APInt &Offset, std::string &Reason) {
  if (!GEP.hasAllConstantIndices()) {
    Reason = "dynamic GEP index";
    return false;
  }
  if (!fixedLayout(GEP.getSourceElementType(), DL)) {
    Reason = "GEP layout is unsized, scalable, or exceeds supported size bounds";
    return false;
  }
  unsigned Bits = Offset.getBitWidth();
  if (Bits > std::numeric_limits<unsigned>::max() - 65) {
    Reason = "unrepresentable GEP index width";
    return false;
  }
  // Check mathematical terms before calling LLVM's modular offset API, which
  // otherwise silently truncates indices and wraps multiplication/addition.
  llvm::APInt Wide(Bits + 65, 0);
  for (auto It = llvm::gep_type_begin(&GEP), End = llvm::gep_type_end(&GEP); It != End; ++It) {
    auto *Index = llvm::cast<llvm::ConstantInt>(It.getOperand());
    llvm::APInt Term(Bits + 65, 0);
    if (auto *Struct = It.getStructTypeOrNull()) {
      Term = llvm::APInt(Bits + 65,
          DL.getStructLayout(Struct)->getElementOffset(Index->getZExtValue()));
    } else {
      if (!Index->getValue().isSignedIntN(Bits)) {
        Reason = "constant GEP index would require signed truncation";
        return false;
      }
      auto Stride = DL.getTypeAllocSize(It.getIndexedType()).getFixedSize();
      Term = Index->getValue().sextOrTrunc(Bits + 65) * llvm::APInt(Bits + 65, Stride);
    }
    Wide += Term;
    if (!Term.isSignedIntN(Bits) || !Wide.isSignedIntN(Bits)) {
      Reason = "constant GEP offset exceeds signed target index range";
      return false;
    }
  }
  llvm::APInt Local(Bits, 0);
  if (!GEP.accumulateConstantOffset(DL, Local)) {
    Reason = "LLVM could not compute a constant GEP offset";
    return false;
  }
  bool Overflow = false;
  auto Combined = Offset.sadd_ov(Local, Overflow);
  if (Overflow) {
    Reason = "accumulated GEP offset exceeds signed target index range";
    return false;
  }
  Offset = std::move(Combined);
  return true;
}
} // namespace

llvm::Optional<std::uint64_t> FixedAllocationBytes(llvm::Type *Type,
                                                 const llvm::DataLayout &DL) {
  if (DL.isDefault() || !fixedLayout(Type, DL))
    return llvm::None;
  auto Size = DL.getTypeAllocSize(Type);
  if (Size.isScalable())
    return llvm::None;
  return Size.getFixedSize();
}

MemoryAccessDescription DescribeMemoryAccess(const llvm::Instruction &I,
                                            const llvm::DataLayout &DL) {
  MemoryAccessDescription Result;
  llvm::Type *ValueType;
  if (auto *Load = llvm::dyn_cast<llvm::LoadInst>(&I)) {
    Result.Kind = MemoryAccessKind::Load;
    Result.OriginalPointer = Load->getPointerOperand();
    ValueType = Load->getType();
  } else if (auto *Store = llvm::dyn_cast<llvm::StoreInst>(&I)) {
    Result.Kind = MemoryAccessKind::Store;
    Result.OriginalPointer = Store->getPointerOperand();
    ValueType = Store->getValueOperand()->getType();
  } else {
    Result.Reason = "instruction is not LoadInst or StoreInst";
    return Result;
  }
  Result.Status = MemoryAccessStatus::Unknown;
  unsigned AS = Result.OriginalPointer->getType()->getPointerAddressSpace();
  Result.AddressSpace = AS;
  if (DL.isDefault()) {
    Result.Reason = "module DataLayout is missing; no host-layout fallback";
    return Result;
  }
  if (!fixedLayout(ValueType, DL)) {
    Result.Reason = "access type is unsized, scalable, or exceeds supported size bounds";
    return Result;
  }
  auto Size = DL.getTypeStoreSize(ValueType);
  if (Size.isScalable()) {
    Result.Reason = "access size is scalable";
    return Result;
  }
  Result.AccessBytes = Size.getFixedSize();
  unsigned Bits = DL.getIndexSizeInBits(AS);
  if (!Bits) {
    Result.Reason = "target GEP index width is unavailable";
    return Result;
  }
  llvm::APInt Offset(Bits, 0);
  const llvm::Value *Pointer = Result.OriginalPointer;
  while (true) {
    if (auto *Cast = llvm::dyn_cast<llvm::BitCastOperator>(Pointer)) {
      auto *Operand = Cast->getOperand(0);
      if (!Operand->getType()->isPointerTy() ||
          Operand->getType()->getPointerAddressSpace() != AS) {
        Result.Reason = "pointer bitcast changes address space";
        return Result;
      }
      Pointer = Operand;
      continue;
    }
    if (auto *GEP = llvm::dyn_cast<llvm::GEPOperator>(Pointer)) {
      if (GEP->getPointerAddressSpace() != AS) {
        Result.Reason = "GEP changes address space";
        return Result;
      }
      if (!checkedGEPOffset(*GEP, DL, Offset, Result.Reason))
        return Result;
      Pointer = GEP->getPointerOperand();
      continue;
    }
    AddressBaseKind Kind;
    if (llvm::isa<llvm::Argument>(Pointer))
      Kind = AddressBaseKind::Argument;
    else if (llvm::isa<llvm::AllocaInst>(Pointer))
      Kind = AddressBaseKind::Alloca;
    else if (llvm::isa<llvm::GlobalVariable>(Pointer))
      Kind = AddressBaseKind::Global;
    else {
      if (llvm::isa<llvm::LoadInst>(Pointer))
        Result.Reason = "pointer base is loaded from memory";
      else if (llvm::isa<llvm::PHINode>(Pointer) || llvm::isa<llvm::SelectInst>(Pointer))
        Result.Reason = "pointer PHI/select base";
      else if (auto *Op = llvm::dyn_cast<llvm::Operator>(Pointer)) {
        if (Op->getOpcode() == llvm::Instruction::AddrSpaceCast)
          Result.Reason = "address-space cast";
        else if (Op->getOpcode() == llvm::Instruction::IntToPtr)
          Result.Reason = "integer-to-pointer expression";
        else
          Result.Reason = "unsupported pointer base";
      } else {
        Result.Reason = "unsupported pointer base";
      }
      return Result;
    }
    Result.Address = SymbolicAddress{Pointer, Kind, std::move(Offset)};
    Result.Status = MemoryAccessStatus::Described;
    return Result;
  }
}

void PrintMemoryAccessDescription(const MemoryAccessDescription &D, llvm::raw_ostream &Out) {
  if (D.Kind)
    Out << (*D.Kind == MemoryAccessKind::Load ? "load" : "store");
  else
    Out << "invalid-kind";
  if (D.AddressSpace)
    Out << " as=" << *D.AddressSpace;
  Out << " bytes=";
  if (D.AccessBytes)
    Out << *D.AccessBytes;
  else
    Out << "unknown";
  if (D.OriginalPointer) {
    Out << " pointer=";
    D.OriginalPointer->printAsOperand(Out, false);
  }
  if (D.Status != MemoryAccessStatus::Described) {
    Out << (D.Status == MemoryAccessStatus::Unknown ? " Unknown: " : " InvalidInput: ")
        << D.Reason << '\n';
    return;
  }
  Out << " Described base=";
  D.Address->Base->printAsOperand(Out, false);
  Out << " category=" << (D.Address->BaseKind == AddressBaseKind::Argument ? "argument" :
                              D.Address->BaseKind == AddressBaseKind::Alloca ? "alloca" : "global")
      << " offset=" << D.Address->ByteOffset.toString(10, true) << '\n';
}

} // namespace hello_module
