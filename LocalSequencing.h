#ifndef HELLO_MODULE_LOCAL_SEQUENCING_H
#define HELLO_MODULE_LOCAL_SEQUENCING_H

#include "FiniteAutomaton.h" // Strong ID template only; no automaton construction.
#include "NormalReturnSummary.h"
#include "llvm/ADT/Optional.h"

#include <map>
#include <memory>

namespace llvm { class BasicBlock; }

namespace hello_module {

enum class LocalSequencingStatus { SupportedAbstractModel, Unknown, Unsupported, InvalidInput };
struct LocalSequencingReason {
  const llvm::Function *Function = nullptr;
  const llvm::Instruction *Instruction = nullptr;
  std::string Message;
};

struct LocalPointTag;
struct LocalEdgeTag;
using LocalPointID = automata::ID<LocalPointTag>;
using LocalEdgeID = automata::ID<LocalEdgeTag>;
enum class LocalPointKind { Before, Executed, After, NormalExit };
enum class LocalEdgeKind {
  Execute, CompleteInstruction, CompleteCall, NextInstruction, CFGSuccessor, NormalReturn
};

struct LocalPoint {
  LocalPointKind Kind;
  const llvm::Function *Function;
  const llvm::BasicBlock *Block;
  const llvm::Instruction *Instruction;
  llvm::Optional<InstructionIdentifier> Identifier;
  std::vector<LocalEdgeID> Outgoing;
};
struct LocalEdge {
  LocalPointID From;
  LocalPointID To;
  LocalEdgeKind Kind;
  const llvm::Instruction *Instruction;
  const llvm::CallBase *Call = nullptr;
  const llvm::Function *Callee = nullptr;
  llvm::Optional<unsigned> SuccessorIndex;
};
struct LocalInstructionPoints {
  LocalPointID Before;
  LocalPointID Executed;
  LocalPointID After;
};
struct LocalCallContinuation {
  const llvm::CallBase *Call;
  const llvm::Function *Callee;
  LocalPointID After;
  LocalPointID Continuation;
  bool MayCompleteNormally;
};
struct LocalFunctionGraph {
  const llvm::Function *Function = nullptr;
  LocalPointID Entry = LocalPointID(0);
  LocalPointID Exit = LocalPointID(0);
  std::vector<LocalPoint> Points;
  std::vector<LocalEdge> Edges;
  std::map<const llvm::Instruction *, LocalInstructionPoints> Instructions;
  std::vector<LocalCallContinuation> Calls;
};
struct LocalSequencingGraph {
  NormalReturnSummary Returns;
  // Module function order. Each graph's point/edge IDs have their own namespace.
  std::vector<LocalFunctionGraph> Functions;
};
struct LocalSequencingResult {
  LocalSequencingStatus Status = LocalSequencingStatus::InvalidInput;
  std::vector<LocalSequencingReason> Reasons;
  // No partial SCC graph on any failure. Exposed read-only to consumers.
  std::unique_ptr<const LocalSequencingGraph> Graph;
};
struct LocalPathQueryResult {
  LocalSequencingStatus Status = LocalSequencingStatus::InvalidInput;
  // Set only for SupportedAbstractModel. False is a complete abstract-model fact.
  llvm::Optional<bool> HasPath;
  std::vector<LocalSequencingReason> Reasons;
  // One local entry-to-goal path, in the queried function's edge-ID namespace.
  // Normal-call edges summarize existential completion, not a callee trace.
  std::vector<LocalEdgeID> Witness;
};

// Standalone: computes the existing normal-return helper, requires completeness,
// and rejects ALL intraprocedural CFG cycles, including unreachable ones. No
// call-graph acyclicity requirement. Identifiers are provenance, never order.
// LLVM pointers require a valid, unchanged module that outlives this result.
LocalSequencingResult BuildLocalSequencingSummary(
    const RecursiveSCC &S, const InstructionIdentifiers &Identifiers);

// Reach stops at Before(X). Through requires execution of R then W, strictly;
// it does not require W to complete. The call queries require C's normal
// completion, not merely reaching/starting it. All instructions are valid
// endpoint kinds; C must be a supported ordinary CallInst in this function.
LocalPathQueryResult Reach(const LocalSequencingResult &, const llvm::Function &F,
                           const llvm::Instruction &X);
LocalPathQueryResult Through(const LocalSequencingResult &, const llvm::Function &F,
                             const llvm::Instruction &R, const llvm::Instruction &W);
LocalPathQueryResult ThroughCall(const LocalSequencingResult &, const llvm::Function &F,
                                 const llvm::CallBase &C, const llvm::Instruction &W);
LocalPathQueryResult ReturnsThrough(const LocalSequencingResult &, const llvm::Function &F,
                                    const llvm::Instruction &R);
LocalPathQueryResult ReturnsThroughCall(const LocalSequencingResult &, const llvm::Function &F,
                                        const llvm::CallBase &C);

} // namespace hello_module

#endif // HELLO_MODULE_LOCAL_SEQUENCING_H
