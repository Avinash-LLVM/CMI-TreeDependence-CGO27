#include "NormalReturnSummary.h"

#include "llvm/IR/CFG.h"
#include "llvm/IR/Instructions.h"
#include "llvm/IR/IntrinsicInst.h"

#include <cassert>

namespace hello_module {
namespace {

// Empty means supported for local normal-return reachability only. It says
// nothing about data feasibility, memory effects, or exception propagation.
const char *unsupportedReason(
    const llvm::Instruction &I,
    const llvm::DenseSet<const llvm::Function *> &Members) {
  if (const auto *Call = llvm::dyn_cast<llvm::CallBase>(&I)) {
    if (!llvm::isa<llvm::CallInst>(Call))
      return "invoke/callbr control transfer is not modeled";
    if (Call->isMustTailCall())
      return "musttail call is not modeled";
    if (Call->hasOperandBundles())
      return "call operand bundles are not modeled";
    const auto *Callee = Call->getCalledFunction();
    if (!Callee)
      return "indirect/inline-asm/alias/cast callee is not resolved";
    if (Call->hasFnAttr(llvm::Attribute::ReturnsTwice) ||
        Callee->hasFnAttribute(llvm::Attribute::ReturnsTwice))
      return "returns_twice call is not modeled";
    if (llvm::isa<llvm::DbgInfoIntrinsic>(Call))
      return "";
    if (Callee->isIntrinsic())
      return "non-debug intrinsic has no supported call model";
    // A direct noreturn call is a known normal-control barrier, including a
    // call outside S. No model of its effects or unwinding is inferred.
    if (Call->doesNotReturn() || Callee->doesNotReturn())
      return "";
    if (!Members.count(Callee))
      return "call outside SCC has no supported return summary";
    return "";
  }
  if (I.isEHPad())
    return "exception-handling pad is not modeled";
  if (I.isTerminator() && !llvm::isa<llvm::BranchInst>(I) &&
      !llvm::isa<llvm::SwitchInst>(I) && !llvm::isa<llvm::ReturnInst>(I) &&
      !llvm::isa<llvm::UnreachableInst>(I))
    return "special/exceptional terminator is not modeled";
  return "";
}

bool reachesReturn(const llvm::Function &F,
                   const llvm::DenseSet<const llvm::Function *> &Members,
                   const llvm::DenseSet<const llvm::Function *> &Known) {
  if (F.doesNotReturn())
    return false;
  llvm::DenseSet<const llvm::Instruction *> Seen;
  std::vector<const llvm::Instruction *> Pending{&F.getEntryBlock().front()};
  for (std::size_t Index = 0; Index < Pending.size(); ++Index) {
    const auto *I = Pending[Index];
    if (!Seen.insert(I).second || unsupportedReason(*I, Members)[0])
      continue;
    if (llvm::isa<llvm::ReturnInst>(I))
      return true;
    if (const auto *Call = llvm::dyn_cast<llvm::CallBase>(I)) {
      const auto *Callee = Call->getCalledFunction();
      if (Call->doesNotReturn() || Callee->doesNotReturn())
        continue;
      if (!llvm::isa<llvm::DbgInfoIntrinsic>(Call) && !Known.count(Callee))
        continue;
    }
    if (I->isTerminator()) {
      for (const auto *Successor : llvm::successors(I->getParent()))
        Pending.push_back(&Successor->front());
    } else {
      Pending.push_back(I->getNextNode());
    }
  }
  return false;
}

} // namespace

NormalReturnSummary ComputeNormalReturnSummary(const RecursiveSCC &S) {
  NormalReturnSummary Result;
  llvm::DenseSet<const llvm::Function *> Members;
  for (const auto *F : S.Functions) {
    assert(F && !F->isDeclaration() && "Expected defined SCC member");
    Members.insert(F);
  }
  // Conservatively scan all member instructions, even abstractly unreachable
  // ones. Completeness is separate from the supported-path return facts.
  for (const auto *F : S.Functions)
    for (const auto &BB : *F)
      for (const auto &I : BB) {
        const char *Reason = unsupportedReason(I, Members);
        if (Reason[0]) {
          Result.Completeness = ReturnSummaryCompleteness::Unsupported;
          Result.Reasons.push_back({&I, Reason});
        }
      }
  bool Changed;
  do {
    Changed = false;
    for (const auto *F : S.Functions)
      if (!Result.MayReturn.count(F) && reachesReturn(*F, Members, Result.MayReturn)) {
        Result.MayReturn.insert(F);
        Changed = true;
      }
  } while (Changed);
  return Result;
}

} // namespace hello_module
