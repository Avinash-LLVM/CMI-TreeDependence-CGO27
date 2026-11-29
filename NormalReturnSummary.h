#ifndef HELLO_MODULE_NORMAL_RETURN_SUMMARY_H
#define HELLO_MODULE_NORMAL_RETURN_SUMMARY_H

#include "HelloModuleInterfaces.h"
#include "llvm/ADT/DenseSet.h"

#include <string>

namespace hello_module {

enum class ReturnSummaryCompleteness { Complete, Unsupported };

struct ReturnSummaryReason {
  const llvm::Instruction *Instruction;
  std::string Message;
};

struct NormalReturnSummary {
  ReturnSummaryCompleteness Completeness = ReturnSummaryCompleteness::Complete;
  llvm::DenseSet<const llvm::Function *> MayReturn;
  // Stable SCC function/block/instruction order, including unreachable code.
  std::vector<ReturnSummaryReason> Reasons;
};

// SCC members must be defined functions in canonical module order. Computes
// existential normal-return facts in a predicate-abstracted control model.
// Missing facts are not negative evidence when Completeness is Unsupported.
// Positive facts use supported paths only; unsupported instructions block that
// path while still allowing other supported paths to establish a fact.
NormalReturnSummary ComputeNormalReturnSummary(const RecursiveSCC &S);

} // namespace hello_module

#endif // HELLO_MODULE_NORMAL_RETURN_SUMMARY_H
