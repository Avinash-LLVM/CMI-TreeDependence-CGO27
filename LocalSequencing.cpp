#include "LocalSequencing.h"

#include "llvm/IR/CFG.h"
#include "llvm/IR/Instructions.h"
#include "llvm/IR/IntrinsicInst.h"
#include "llvm/IR/Module.h"

#include <algorithm>
#include <set>

namespace hello_module {
namespace {

bool hasLocalCycle(const llvm::Function &F) {
  std::map<const llvm::BasicBlock *, std::size_t> Indegree;
  // Include every block, not just blocks reachable from the function entry.
  for (const auto &BB : F)
    Indegree.emplace(&BB, 0);
  for (const auto &BB : F)
    for (const auto *Successor : llvm::successors(&BB))
      ++Indegree.at(Successor);
  std::vector<const llvm::BasicBlock *> Work;
  for (const auto &BB : F)
    if (!Indegree.at(&BB))
      Work.push_back(&BB);
  for (std::size_t Index = 0; Index < Work.size(); ++Index)
    for (const auto *Successor : llvm::successors(Work[Index]))
      if (--Indegree.at(Successor) == 0)
        Work.push_back(Successor);
  // Duplicate switch successors are counted and removed as separate edges.
  return Work.size() != F.size();
}

LocalFunctionGraph buildFunction(const llvm::Function &F,
    const InstructionIdentifiers &IDs, const NormalReturnSummary &Returns) {
  LocalFunctionGraph G;
  G.Function = &F;
  auto Point = [&](LocalPointKind Kind, const llvm::Instruction *I) {
    LocalPointID ID(G.Points.size());
    G.Points.push_back({Kind, &F, I ? I->getParent() : nullptr, I,
                       I ? llvm::Optional<InstructionIdentifier>(IDs.find(I)->second) : llvm::None, {}});
    return ID;
  };
  for (const auto &BB : F)
    for (const auto &I : BB) {
      auto Before = Point(LocalPointKind::Before, &I);
      auto Executed = Point(LocalPointKind::Executed, &I);
      auto After = Point(LocalPointKind::After, &I);
      G.Instructions.emplace(&I, LocalInstructionPoints{Before, Executed, After});
    }
  G.Exit = Point(LocalPointKind::NormalExit, nullptr);
  G.Entry = G.Instructions.at(&F.getEntryBlock().front()).Before;
  auto Edge = [&](LocalPointID From, LocalPointID To, LocalEdgeKind Kind,
                  const llvm::Instruction &I, llvm::Optional<unsigned> Successor = llvm::None) {
    const auto *Call = llvm::dyn_cast<llvm::CallBase>(&I);
    LocalEdgeID ID(G.Edges.size());
    G.Edges.push_back({From, To, Kind, &I, Call,
                       Call ? Call->getCalledFunction() : nullptr, Successor});
    G.Points[From.Value].Outgoing.push_back(ID);
  };
  for (const auto &BB : F)
    for (const auto &I : BB) {
      const auto &P = G.Instructions.at(&I);
      Edge(P.Before, P.Executed, LocalEdgeKind::Execute, I);
      if (const auto *Call = llvm::dyn_cast<llvm::CallBase>(&I)) {
        const auto *Callee = Call->getCalledFunction();
        bool Complete = !Call->doesNotReturn() && !Callee->doesNotReturn() &&
            (llvm::isa<llvm::DbgInfoIntrinsic>(Call) || Returns.MayReturn.count(Callee));
        auto Continuation = G.Instructions.at(I.getNextNode()).Before;
        G.Calls.push_back({Call, Callee, P.After, Continuation, Complete});
        if (Complete)
          Edge(P.Executed, P.After, LocalEdgeKind::CompleteCall, I);
        // This is its unique local continuation, not a callee-entry edge.
        // After(C) remains unreachable from C when completion is unavailable.
        Edge(P.After, Continuation, LocalEdgeKind::NextInstruction, I);
      } else if (llvm::isa<llvm::UnreachableInst>(I)) {
        // Reach/execute the barrier, but no normal completion or continuation.
      } else if (llvm::isa<llvm::ReturnInst>(I)) {
        if (!F.doesNotReturn()) {
          Edge(P.Executed, P.After, LocalEdgeKind::CompleteInstruction, I);
          Edge(P.After, G.Exit, LocalEdgeKind::NormalReturn, I);
        }
      } else {
        Edge(P.Executed, P.After, LocalEdgeKind::CompleteInstruction, I);
        if (I.isTerminator()) {
          for (unsigned Index = 0; Index < I.getNumSuccessors(); ++Index)
            Edge(P.After, G.Instructions.at(&I.getSuccessor(Index)->front()).Before,
                 LocalEdgeKind::CFGSuccessor, I, Index);
        } else {
          Edge(P.After, G.Instructions.at(I.getNextNode()).Before,
               LocalEdgeKind::NextInstruction, I);
        }
      }
    }
  return G;
}

enum class QueryKind { Reach, Through, ThroughCall, ReturnsThrough, ReturnsThroughCall };

LocalPathQueryResult query(const LocalSequencingResult &Summary, const llvm::Function &F,
    const llvm::Instruction &R, const llvm::Instruction *W, QueryKind Kind) {
  LocalPathQueryResult Result;
  auto Fail = [&](LocalSequencingStatus Status, const std::string &Reason) {
    Result.Status = Status;
    Result.HasPath = llvm::None;
    Result.Witness.clear();
    Result.Reasons.push_back({&F, &R, Reason});
  };
  if (Summary.Status != LocalSequencingStatus::SupportedAbstractModel) {
    Result.Status = Summary.Status;
    Result.Reasons = Summary.Reasons;
    if (Result.Reasons.empty())
      Result.Reasons.push_back({&F, &R, "local sequencing coverage is unavailable"});
    return Result;
  }
  if (!Summary.Graph || Summary.Graph->Returns.Completeness != ReturnSummaryCompleteness::Complete) {
    Fail(LocalSequencingStatus::Unknown, "missing graph or incomplete normal-return coverage");
    return Result;
  }
  const LocalFunctionGraph *G = nullptr;
  for (const auto &Candidate : Summary.Graph->Functions)
    if (Candidate.Function == &F) {
      G = &Candidate;
      break;
    }
  if (!G || R.getFunction() != &F || !G->Instructions.count(&R) ||
      (W && (W->getFunction() != &F || !G->Instructions.count(W)))) {
    Fail(LocalSequencingStatus::InvalidInput, "function/instruction is outside the recorded local graph");
    return Result;
  }
  bool CallQuery = Kind == QueryKind::ThroughCall || Kind == QueryKind::ReturnsThroughCall;
  if (CallQuery && !llvm::isa<llvm::CallInst>(R)) {
    Fail(LocalSequencingStatus::InvalidInput, "completed-call milestone requires an ordinary CallInst");
    return Result;
  }
  const auto &P = G->Instructions.at(&R);
  std::vector<LocalPointID> Milestones;
  if (Kind == QueryKind::Reach)
    Milestones.push_back(P.Before);
  else {
    Milestones.push_back(CallQuery ? P.After : P.Executed);
    Milestones.push_back(W ? G->Instructions.at(W).Executed : G->Exit);
  }
  if (G->Entry.Value >= G->Points.size()) {
    Fail(LocalSequencingStatus::InvalidInput, "invalid local entry point");
    return Result;
  }
  for (auto M : Milestones)
    if (M.Value >= G->Points.size()) {
      Fail(LocalSequencingStatus::InvalidInput, "invalid local milestone point");
      return Result;
    }
  Result.Status = LocalSequencingStatus::SupportedAbstractModel;
  Result.HasPath = false;
  if (Kind == QueryKind::Through && &R == W)
    return Result; // Strict order never counts one event as both milestones.

  // One-path product with milestone progress. Neither independent Reach facts
  // nor MayReturn(F) are substituted for this path through all milestones.
  struct Position {
    LocalPointID Point;
    std::size_t Progress;
    std::size_t Previous;
    llvm::Optional<LocalEdgeID> Via;
  };
  auto Advance = [&](LocalPointID Point, std::size_t Progress) {
    return Progress < Milestones.size() && Milestones[Progress] == Point ? Progress + 1 : Progress;
  };
  std::vector<Position> Work{{G->Entry, Advance(G->Entry, 0), 0, llvm::None}};
  std::set<std::pair<LocalPointID, std::size_t>> Seen{{Work[0].Point, Work[0].Progress}};
  for (std::size_t Index = 0; Index < Work.size(); ++Index) {
    auto Current = Work[Index];
    if (Current.Progress == Milestones.size()) {
      Result.HasPath = true;
      for (auto Back = Index; Work[Back].Via; Back = Work[Back].Previous)
        Result.Witness.push_back(*Work[Back].Via);
      std::reverse(Result.Witness.begin(), Result.Witness.end());
      return Result;
    }
    for (auto EdgeID : G->Points[Current.Point.Value].Outgoing) {
      if (EdgeID.Value >= G->Edges.size()) {
        Fail(LocalSequencingStatus::InvalidInput, "invalid local edge ID");
        return Result;
      }
      const auto &E = G->Edges[EdgeID.Value];
      if (E.From != Current.Point || E.To.Value >= G->Points.size()) {
        Fail(LocalSequencingStatus::InvalidInput, "invalid local edge endpoints");
        return Result;
      }
      auto Progress = Advance(E.To, Current.Progress);
      if (Seen.insert({E.To, Progress}).second)
        Work.push_back({E.To, Progress, Index, EdgeID});
    }
  }
  return Result;
}
} // namespace

LocalSequencingResult BuildLocalSequencingSummary(
    const RecursiveSCC &S, const InstructionIdentifiers &Identifiers) {
  LocalSequencingResult Result;
  auto Invalid = [&](const llvm::Function *F, const llvm::Instruction *I, const std::string &Reason) {
    Result.Reasons.push_back({F, I, Reason});
  };
  if (S.Functions.empty()) {
    Invalid(nullptr, nullptr, "empty function collection");
    return Result;
  }
  const llvm::Module *Module = nullptr;
  llvm::DenseSet<const llvm::Function *> Members;
  std::set<InstructionIdentifier> SeenIDs;
  for (const auto *F : S.Functions) {
    if (!F || !F->getParent() || F->isDeclaration() || !Members.insert(F).second ||
        (Module && Module != F->getParent())) {
      Invalid(F, nullptr, "expected unique defined functions from one module");
      return Result;
    }
    Module = F->getParent();
    for (const auto &BB : *F) {
      if (BB.empty() || !BB.getTerminator()) {
        Invalid(F, nullptr, "missing block instructions/terminator");
        return Result;
      }
      for (const auto *Successor : llvm::successors(&BB))
        if (Successor->getParent() != F) {
          Invalid(F, BB.getTerminator(), "CFG successor belongs to another function");
          return Result;
        }
      for (const auto &I : BB) {
        auto ID = Identifiers.find(&I);
        if (ID == Identifiers.end() || !SeenIDs.insert(ID->second).second) {
          Invalid(F, &I, "missing or duplicate instruction identifier");
          return Result;
        }
      }
    }
  }
  RecursiveSCC Ordered;
  for (const auto &F : *Module)
    if (Members.count(&F))
      Ordered.Functions.push_back(&F);
  // Reuse the existing supported-subset scan and fixed point unchanged. This
  // also avoids trusting a forged/stale caller-supplied Complete status.
  auto Returns = ComputeNormalReturnSummary(Ordered);
  if (Returns.Completeness != ReturnSummaryCompleteness::Complete) {
    Result.Status = LocalSequencingStatus::Unsupported;
    for (const auto &Reason : Returns.Reasons)
      Result.Reasons.push_back({Reason.Instruction->getFunction(), Reason.Instruction, Reason.Message});
    return Result;
  }
  for (const auto *F : Ordered.Functions)
    if (hasLocalCycle(*F))
      Result.Reasons.push_back({F, nullptr, "intraprocedural CFG repetition (including unreachable cycles) is not modeled"});
  if (!Result.Reasons.empty()) {
    Result.Status = LocalSequencingStatus::Unknown;
    return Result;
  }
  std::unique_ptr<LocalSequencingGraph> Graph(new LocalSequencingGraph);
  Graph->Returns = std::move(Returns);
  for (const auto *F : Ordered.Functions)
    Graph->Functions.push_back(buildFunction(*F, Identifiers, Graph->Returns));
  Result.Status = LocalSequencingStatus::SupportedAbstractModel;
  Result.Graph = std::move(Graph);
  return Result;
}

LocalPathQueryResult Reach(const LocalSequencingResult &S, const llvm::Function &F,
                           const llvm::Instruction &X) {
  return query(S, F, X, nullptr, QueryKind::Reach);
}
LocalPathQueryResult Through(const LocalSequencingResult &S, const llvm::Function &F,
                             const llvm::Instruction &R, const llvm::Instruction &W) {
  return query(S, F, R, &W, QueryKind::Through);
}
LocalPathQueryResult ThroughCall(const LocalSequencingResult &S, const llvm::Function &F,
                                 const llvm::CallBase &C, const llvm::Instruction &W) {
  return query(S, F, C, &W, QueryKind::ThroughCall);
}
LocalPathQueryResult ReturnsThrough(const LocalSequencingResult &S, const llvm::Function &F,
                                    const llvm::Instruction &R) {
  return query(S, F, R, nullptr, QueryKind::ReturnsThrough);
}
LocalPathQueryResult ReturnsThroughCall(const LocalSequencingResult &S, const llvm::Function &F,
                                        const llvm::CallBase &C) {
  return query(S, F, C, nullptr, QueryKind::ReturnsThroughCall);
}

} // namespace hello_module
