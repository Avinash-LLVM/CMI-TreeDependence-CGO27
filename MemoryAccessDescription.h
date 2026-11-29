#ifndef HELLO_MODULE_MEMORY_ACCESS_DESCRIPTION_H
#define HELLO_MODULE_MEMORY_ACCESS_DESCRIPTION_H

#include "llvm/ADT/APInt.h"
#include "llvm/ADT/Optional.h"

#include <cstdint>
#include <string>

namespace llvm {
class DataLayout;
class Instruction;
class Value;
class Type;
class raw_ostream;
} // namespace llvm

namespace hello_module {

enum class MemoryAccessStatus { Described, Unknown, InvalidInput };
enum class MemoryAccessKind { Load, Store };
enum class AddressBaseKind { Argument, Alloca, Global };

struct SymbolicAddress {
  const llvm::Value *Base;
  AddressBaseKind BaseKind;
  // Signed, target GEP-index-width offset. Never narrowed to a host integer.
  llvm::APInt ByteOffset;
};

struct MemoryAccessDescription {
  MemoryAccessStatus Status = MemoryAccessStatus::InvalidInput;
  llvm::Optional<MemoryAccessKind> Kind;
  const llvm::Value *OriginalPointer = nullptr;
  llvm::Optional<unsigned> AddressSpace;
  llvm::Optional<std::uint64_t> AccessBytes;
  llvm::Optional<SymbolicAddress> Address;
  std::string Reason;
};

// Symbolic decomposition only. DL must be the input module's layout; an empty
// layout is unknown, never replaced by the host layout. Pointers are non-owning.
MemoryAccessDescription DescribeMemoryAccess(const llvm::Instruction &I,
                                            const llvm::DataLayout &DL);
// Checked fixed allocation size, reusing the descriptor's layout safety rules.
llvm::Optional<std::uint64_t> FixedAllocationBytes(llvm::Type *Type,
                                                 const llvm::DataLayout &DL);
void PrintMemoryAccessDescription(const MemoryAccessDescription &Description,
                                  llvm::raw_ostream &Out);

} // namespace hello_module

#endif // HELLO_MODULE_MEMORY_ACCESS_DESCRIPTION_H
