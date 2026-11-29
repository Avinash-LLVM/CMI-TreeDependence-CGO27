#ifndef HELLO_MODULE_INTERFACES_H
#define HELLO_MODULE_INTERFACES_H

#include "llvm/ADT/DenseMap.h"

#include <cstdint>
#include <vector>

namespace llvm {
class CallBase;
class Function;
class Instruction;
} // namespace llvm

namespace hello_module {

using InstructionIdentifier = std::uint64_t;
using InstructionIdentifiers =
    llvm::DenseMap<const llvm::Instruction *, InstructionIdentifier>;

struct RecursiveSCC {
  std::vector<const llvm::Function *> Functions;
};
using RecursiveSCCs = std::vector<RecursiveSCC>;

// These identify static external call sites, not dynamic invocation histories.
using InvocationIdentifier = std::uint64_t;
struct ExternalInvocation {
  const llvm::Function *Caller;
  const llvm::Function *Callee;
  InvocationIdentifier ID;
};
// The map key is the call site; all pointers refer to the input module.
using ExternalInvocations =
    llvm::DenseMap<const llvm::CallBase *, ExternalInvocation>;

// Instruction identity only; access semantics and pair-selection rules are open.
using MemoryReferences = std::vector<const llvm::Instruction *>;
struct CandidateDependencePair {
  const llvm::Instruction *R;
  const llvm::Instruction *W;
};
using CandidateDependencePairs = std::vector<CandidateDependencePair>;

// No alphabet, history, path-condition, or state representation is chosen here.
class RecursiveControlAutomaton;
class AccessAutomaton;
class CommonLocationAutomaton;
class ControlCompatibilityAutomaton;
class DependenceAutomaton;
struct LiftedCommonLocationResult;

// Unknown must remain distinct from a proof of independence.
enum class DependenceResult { Unknown, Dependent, Independent };

} // namespace hello_module

#endif // HELLO_MODULE_INTERFACES_H
