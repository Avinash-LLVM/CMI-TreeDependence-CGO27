#ifndef HELLO_MODULE_RECURSIVE_POINTER_ARGUMENTS_H
#define HELLO_MODULE_RECURSIVE_POINTER_ARGUMENTS_H

#include "HelloModuleInterfaces.h"
#include "MemoryAccessDescription.h"
#include "llvm/IR/Attributes.h"
#include "llvm/Support/AtomicOrdering.h"

namespace llvm {
class Argument;
class LoadInst;
} // namespace llvm

namespace hello_module {

enum class PointerBindingStatus { Described, Unknown, Unsupported };
enum class PointerOperandForm { Other, CallerArgument, PointerLoad };

struct CallerArgumentSource {
  const llvm::Argument *Argument;
  unsigned Index;
  llvm::AttributeSet Attributes;
};

struct PointerLoadSource {
  const llvm::LoadInst *Load;
  InstructionIdentifier ID;
  MemoryAccessDescription Slot;
  unsigned LoadedPointerAddressSpace;
  bool Volatile;
  bool Atomic;
  llvm::AtomicOrdering Ordering;
  unsigned SyncScopeID;
  unsigned Alignment;
};

struct RecursivePointerBinding {
  const llvm::Argument *Formal;
  unsigned FormalIndex;
  const llvm::Value *Actual;
  const llvm::Value *PeeledActual;
  unsigned FormalAddressSpace;
  unsigned ActualAddressSpace;
  llvm::AttributeSet FormalAttributes;
  llvm::AttributeSet CallSiteAttributes;
  PointerBindingStatus Status = PointerBindingStatus::Unknown;
  PointerOperandForm Form = PointerOperandForm::Other;
  llvm::Optional<CallerArgumentSource> ArgumentSource;
  llvm::Optional<PointerLoadSource> LoadSource;
  std::vector<std::string> Reasons;
};

struct RecursivePointerCall {
  const llvm::CallBase *Call;
  InstructionIdentifier ID;
  const llvm::Function *Caller;
  const llvm::Function *Callee;
  unsigned CallCallingConvention;
  unsigned CalleeCallingConvention;
  // Non-ordinary call forms are retained as explicit unsupported records.
  std::vector<std::string> UnsupportedReasons;
  std::vector<RecursivePointerBinding> Bindings;
};

// S contains defined members in module order; IDs cover the unchanged module.
// Records fixed pointer formals only; vararg actuals are not fixed parameters.
// No loaded value resolution, structural path mapping, or alias inference.
std::vector<RecursivePointerCall> DescribeRecursivePointerArguments(
    const RecursiveSCC &S, const InstructionIdentifiers &IDs,
    const llvm::DataLayout &DL);
void PrintRecursivePointerCall(const RecursivePointerCall &Call,
                              llvm::raw_ostream &Out);

} // namespace hello_module

#endif // HELLO_MODULE_RECURSIVE_POINTER_ARGUMENTS_H
