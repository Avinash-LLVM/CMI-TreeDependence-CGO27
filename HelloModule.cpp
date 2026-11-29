#include "HelloModuleInterfaces.h"
#include "NormalReturnSummary.h"
#include "RecursiveControlAutomaton.h"
#include "AccessAutomaton.h"
#include "MemoryAccessDescription.h"
#include "RecursivePointerArguments.h"
#include "CommonLocationAutomaton.h"
#include "TreeDependenceIntegration.h"

#include "llvm/ADT/DenseSet.h"
#include "llvm/ADT/SCCIterator.h"
#include "llvm/Analysis/CallGraph.h"
#include "llvm/IR/Instructions.h"
#include "llvm/IR/Module.h"
#include "llvm/Pass.h"
#include "llvm/Support/CommandLine.h"
#include "llvm/Support/raw_ostream.h"

#include <algorithm>

namespace {
llvm::cl::opt<bool> PrintInstructionIdentifiers(
    "hello-module-print-ids",
    llvm::cl::desc("Print HelloModule instruction identifiers to stderr"),
    llvm::cl::init(false));

llvm::cl::opt<bool> PrintRecursiveSCCs(
    "hello-module-print-sccs",
    llvm::cl::desc("Print detected recursive SCCs in module order to stderr"),
    llvm::cl::init(false));

llvm::cl::opt<bool> PrintIncomingInvocations(
    "hello-module-print-invocations",
    llvm::cl::desc("Print static incoming call sites for each recursive SCC"),
    llvm::cl::init(false));

llvm::cl::opt<bool> PrintNormalReturns(
    "hello-module-print-returns",
    llvm::cl::desc("Print abstract normal-return facts and completeness"),
    llvm::cl::init(false));

llvm::cl::opt<bool> PrintAncestryGraph(
    "hello-module-print-control",
    llvm::cl::desc("Print predicate-abstracted recursive ancestry graphs"),
    llvm::cl::init(false));

llvm::cl::opt<bool> PrintAccessGraphs(
    "hello-module-print-access",
    llvm::cl::desc("Print potential ancestry contexts for SCC loads and stores"),
    llvm::cl::init(false));

llvm::cl::opt<bool> PrintMemoryDescriptions(
    "hello-module-print-memory",
    llvm::cl::desc("Describe SCC load/store pointer bases and constant byte offsets"),
    llvm::cl::init(false));

llvm::cl::opt<bool> PrintPointerArguments(
    "hello-module-print-pointer-args",
    llvm::cl::desc("Describe fixed pointer bindings at resolved intra-SCC calls"),
    llvm::cl::init(false));

struct HelloModule : public llvm::ModulePass {
  static char ID;

  HelloModule() : llvm::ModulePass(ID) {}

  bool runOnModule(llvm::Module &M) override {
    llvm::errs() << "Hello World\n";
    InstructionIDs.clear();
    InstructionIDs = AssignInstructionIdentifiers(M);
    RecursiveComponents.clear();
    RecursiveComponents = IdentifyRecursiveSCCs(M);
    IncomingInvocations.clear();
    for (const auto &S : RecursiveComponents)
      IncomingInvocations.push_back(CollectExternalIncomingCallSites(M, S));
    ReturnSummaries.clear();
    for (const auto &S : RecursiveComponents)
      ReturnSummaries.push_back(hello_module::ComputeNormalReturnSummary(S));
    ControlAutomata.clear();
    for (std::size_t Index = 0; Index < RecursiveComponents.size(); ++Index)
      ControlAutomata.push_back(ConstructRecursiveControlAutomaton(
          RecursiveComponents[Index], InstructionIDs, ReturnSummaries[Index],
          IncomingInvocations[Index]));
    AccessAutomata.clear();
    PointerArguments.clear();
    for (const auto &S : RecursiveComponents)
      PointerArguments.push_back(hello_module::DescribeRecursivePointerArguments(
          S, InstructionIDs, M.getDataLayout()));
    for (const auto &Control : ControlAutomata) {
      AccessAutomata.emplace_back();
      if (Control.Status != hello_module::ControlAutomatonStatus::SupportedAbstractModel)
        continue;
      std::vector<const hello_module::ControlPoint *> References;
      for (const auto &Point : Control.Graph->Points)
        if (Point.Instruction && (llvm::isa<llvm::LoadInst>(Point.Instruction) ||
                                  llvm::isa<llvm::StoreInst>(Point.Instruction)))
          References.push_back(&Point);
      std::sort(References.begin(), References.end(),
                [](const hello_module::ControlPoint *A, const hello_module::ControlPoint *B) {
                  return *A->Identifier < *B->Identifier;
                });
      for (const auto *Point : References)
        AccessAutomata.back().push_back(ConstructAccessAutomaton(Control, *Point->Instruction));
    }
    if (PrintInstructionIdentifiers) {
      for (const auto &F : M)
        for (const auto &BB : F)
          for (const auto &I : BB) {
            llvm::errs() << "Instruction ID " << InstructionIDs.lookup(&I)
                         << ": ";
            I.print(llvm::errs());
            llvm::errs() << '\n';
          }
    }
    if (PrintRecursiveSCCs) {
      llvm::errs() << "Recursive SCCs: " << RecursiveComponents.size() << '\n';
      for (std::size_t Index = 0; Index < RecursiveComponents.size(); ++Index) {
        llvm::errs() << "Recursive SCC " << Index << ":";
        for (const auto *F : RecursiveComponents[Index].Functions) {
          llvm::errs() << ' ';
          F->printAsOperand(llvm::errs(), false);
        }
        llvm::errs() << '\n';
      }
    }
    if (PrintIncomingInvocations) {
      for (std::size_t Index = 0; Index < IncomingInvocations.size(); ++Index) {
        const auto &Sites = IncomingInvocations[Index];
        llvm::errs() << "SCC " << Index << " incoming sites: " << Sites.size()
                     << '\n';
        std::vector<const llvm::CallBase *> OrderedSites;
        for (const auto &Entry : Sites)
          OrderedSites.push_back(Entry.first);
        std::sort(OrderedSites.begin(), OrderedSites.end(),
                  [&](const llvm::CallBase *A, const llvm::CallBase *B) {
                    return Sites.find(A)->second.ID < Sites.find(B)->second.ID;
                  });
        for (const auto *Site : OrderedSites) {
          const auto &Invocation = Sites.find(Site)->second;
          llvm::errs() << "Invocation " << Invocation.ID << ": instruction "
                       << InstructionIDs.lookup(Site) << " caller ";
          Invocation.Caller->printAsOperand(llvm::errs(), false);
          llvm::errs() << " callee ";
          Invocation.Callee->printAsOperand(llvm::errs(), false);
          llvm::errs() << " kind " << Site->getOpcodeName() << '\n';
        }
      }
    }
    if (PrintNormalReturns) {
      for (std::size_t Index = 0; Index < ReturnSummaries.size(); ++Index) {
        const auto &Summary = ReturnSummaries[Index];
        llvm::errs() << "Normal return SCC " << Index << ": "
                     << (Summary.Completeness ==
                                 hello_module::ReturnSummaryCompleteness::Complete
                             ? "Complete" : "Unsupported") << '\n';
        for (const auto *F : RecursiveComponents[Index].Functions) {
          llvm::errs() << "Function ";
          F->printAsOperand(llvm::errs(), false);
          llvm::errs() << ": " << (Summary.MayReturn.count(F)
                                       ? "MayReturn" : "NoReturnFact") << '\n';
        }
        for (const auto &Reason : Summary.Reasons) {
          llvm::errs() << "Unsupported instruction "
                       << InstructionIDs.lookup(Reason.Instruction) << " in ";
          Reason.Instruction->getFunction()->printAsOperand(llvm::errs(), false);
          llvm::errs() << ": " << Reason.Message << '\n';
        }
      }
    }
    if (PrintAncestryGraph)
      for (std::size_t Index = 0; Index < ControlAutomata.size(); ++Index) {
        llvm::errs() << "Ancestry SCC " << Index << ": ";
        hello_module::PrintRecursiveControlAutomaton(
            ControlAutomata[Index], InstructionIDs, llvm::errs());
      }
    if (PrintAccessGraphs)
      for (std::size_t Index = 0; Index < AccessAutomata.size(); ++Index) {
        if (!ControlAutomata[Index].Graph) {
          llvm::errs() << "Access SCC " << Index << ": Unsupported (not enumerated)\n";
          for (const auto &Reason : ControlAutomata[Index].Reasons)
            llvm::errs() << "  instruction " << InstructionIDs.lookup(Reason.Instruction)
                         << ": " << Reason.Message << '\n';
          continue;
        }
        llvm::errs() << "Access SCC " << Index << ": "
                     << AccessAutomata[Index].size() << " load/store references\n";
        for (const auto &Access : AccessAutomata[Index]) {
          llvm::errs() << "Access instruction "
                       << InstructionIDs.lookup(Access.Reference) << ": ";
          hello_module::PrintAccessAutomaton(Access, llvm::errs());
        }
      }
    if (PrintMemoryDescriptions)
      for (const auto &S : RecursiveComponents)
        for (const auto *F : S.Functions)
          for (const auto &BB : *F)
            for (const auto &I : BB)
              if (llvm::isa<llvm::LoadInst>(I) || llvm::isa<llvm::StoreInst>(I)) {
                llvm::errs() << "Memory instruction " << InstructionIDs.lookup(&I)
                             << " function ";
                F->printAsOperand(llvm::errs(), false);
                llvm::errs() << ": ";
                hello_module::PrintMemoryAccessDescription(
                    hello_module::DescribeMemoryAccess(I, M.getDataLayout()), llvm::errs());
              }
    if (PrintPointerArguments)
      for (const auto &Calls : PointerArguments)
        for (const auto &Call : Calls)
          hello_module::PrintRecursivePointerCall(Call, llvm::errs());
    hello_module::RunConfiguredTreeAnalysis(M, InstructionIDs, RecursiveComponents,
        ControlAutomata, AccessAutomata, PointerArguments);
    return false;
  }

  void getAnalysisUsage(llvm::AnalysisUsage &AU) const override {
    AU.addRequired<llvm::CallGraphWrapperPass>();
    AU.setPreservesAll();
  }

private:
  hello_module::InstructionIdentifiers InstructionIDs;
  hello_module::RecursiveSCCs RecursiveComponents;
  // One collection per RecursiveComponents entry, including empty collections.
  std::vector<hello_module::ExternalInvocations> IncomingInvocations;
  std::vector<hello_module::NormalReturnSummary> ReturnSummaries;
  std::vector<hello_module::RecursiveControlAutomaton> ControlAutomata;
  std::vector<std::vector<hello_module::AccessAutomaton>> AccessAutomata;
  std::vector<std::vector<hello_module::RecursivePointerCall>> PointerArguments;

  hello_module::InstructionIdentifiers
  AssignInstructionIdentifiers(const llvm::Module &M) const;

  hello_module::RecursiveSCCs
  IdentifyRecursiveSCCs(const llvm::Module &M) const;

  hello_module::ExternalInvocations CollectExternalIncomingCallSites(
      const llvm::Module &M, const hello_module::RecursiveSCC &S) const;

  // Collection stages below remain declarations and are uncalled.
  hello_module::MemoryReferences
  CollectMemoryReferences(const hello_module::RecursiveSCC &S) const;

  hello_module::CandidateDependencePairs CollectCandidateDependencePairs(
      const hello_module::MemoryReferences &References) const;

  // Supplementary algorithms 1-6, in document order.
  hello_module::RecursiveControlAutomaton ConstructRecursiveControlAutomaton(
      const hello_module::RecursiveSCC &S,
      const hello_module::InstructionIdentifiers &Identifiers,
      const hello_module::NormalReturnSummary &Returns,
      const hello_module::ExternalInvocations &Invocations) const;

  hello_module::AccessAutomaton ConstructAccessAutomaton(
      const hello_module::RecursiveControlAutomaton &Atr,
      const llvm::Instruction &R) const;

  // Standalone spatial helper; production pair selection/integration is absent.
  hello_module::CommonLocationAutomaton ConstructKDFA(
      const hello_module::StructuralAccessResult &AccessR, const std::string &EntryR,
      const hello_module::StructuralAccessResult &AccessW, const std::string &EntryW,
      const hello_module::RootComparisonContext &Roots) const {
    return hello_module::ConstructKDFA(AccessR, EntryR, AccessW, EntryW, Roots);
  }

  hello_module::ControlCompatibilityAutomaton ConstructHDFA(
      const hello_module::RecursiveControlAutomaton &Atr,
      const hello_module::ExternalInvocations &Invocations,
      const llvm::Instruction &R, const llvm::Instruction &W) const;

  hello_module::DependenceAutomaton ConstructDependenceDFA(
      const hello_module::ControlCompatibilityAutomaton &H,
      const hello_module::LiftedCommonLocationResult &Spatial) const;

  hello_module::DependenceResult CheckDependence(
      const hello_module::DependenceAutomaton &D,
      const llvm::Instruction &R, const llvm::Instruction &W) const;
};

hello_module::AccessAutomaton HelloModule::ConstructAccessAutomaton(
    const hello_module::RecursiveControlAutomaton &Control,
    const llvm::Instruction &R) const {
  return hello_module::BuildAccessAutomaton(Control, R);
}

hello_module::RecursiveControlAutomaton
HelloModule::ConstructRecursiveControlAutomaton(
    const hello_module::RecursiveSCC &S,
    const hello_module::InstructionIdentifiers &Identifiers,
    const hello_module::NormalReturnSummary &Returns,
    const hello_module::ExternalInvocations &Invocations) const {
  return hello_module::BuildRecursiveControlAutomaton(S, Identifiers, Returns,
                                                     Invocations);
}

hello_module::InstructionIdentifiers
HelloModule::AssignInstructionIdentifiers(const llvm::Module &M) const {
  hello_module::InstructionIdentifiers Identifiers;
  hello_module::InstructionIdentifier NextID = 0;
  for (const auto &F : M)
    for (const auto &BB : F)
      for (const auto &I : BB)
        Identifiers[&I] = NextID++;
  return Identifiers;
}

hello_module::RecursiveSCCs
HelloModule::IdentifyRecursiveSCCs(const llvm::Module &M) const {
  const auto &CG = getAnalysis<llvm::CallGraphWrapperPass>().getCallGraph();
  hello_module::RecursiveSCCs Components;
  llvm::DenseSet<const llvm::CallGraphNode *> Seen;
  llvm::DenseMap<const llvm::Function *, std::size_t> FunctionOrder;
  std::size_t Index = 0;
  for (const auto &F : M)
    FunctionOrder[&F] = Index++;

  // Use every defined function as a possible root: traversal only from the
  // synthetic external entry can miss disconnected internal recursive cycles.
  for (const auto &F : M) {
    if (F.isDeclaration() || Seen.count(CG[&F]))
      continue;
    for (auto It = llvm::scc_begin(CG[&F]); !It.isAtEnd(); ++It) {
      const auto &Nodes = *It;
      if (Seen.count(Nodes.front()))
        continue;
      hello_module::RecursiveSCC Component;
      for (const auto *Node : Nodes) {
        Seen.insert(Node);
        const auto *Function = Node->getFunction();
        if (Function && !Function->isDeclaration())
          Component.Functions.push_back(Function);
      }
      bool Recursive = Component.Functions.size() > 1;
      if (Component.Functions.size() == 1) {
        const auto *Node = CG[Component.Functions.front()];
        for (const auto &Edge : *Node)
          if (Edge.second == Node) {
            Recursive = true;
            break;
          }
      }
      if (!Recursive)
        continue;
      std::sort(Component.Functions.begin(), Component.Functions.end(),
                [&](const llvm::Function *A, const llvm::Function *B) {
                  return FunctionOrder.lookup(A) < FunctionOrder.lookup(B);
                });
      Components.push_back(std::move(Component));
    }
  }
  std::sort(Components.begin(), Components.end(),
            [&](const hello_module::RecursiveSCC &A,
                const hello_module::RecursiveSCC &B) {
              return FunctionOrder.lookup(A.Functions.front()) <
                     FunctionOrder.lookup(B.Functions.front());
            });
  // Missing unresolved indirect-call edges can hide recursion. These results
  // do not establish non-recursion or independence for unreported functions.
  return Components;
}

hello_module::ExternalInvocations HelloModule::CollectExternalIncomingCallSites(
    const llvm::Module &M, const hello_module::RecursiveSCC &S) const {
  llvm::DenseSet<const llvm::Function *> Members;
  for (const auto *F : S.Functions)
    Members.insert(F);
  hello_module::ExternalInvocations Invocations;
  hello_module::InvocationIdentifier NextID = 0;
  for (const auto &F : M) {
    if (Members.count(&F))
      continue;
    for (const auto &BB : F)
      for (const auto &I : BB) {
        const auto *Call = llvm::dyn_cast<llvm::CallBase>(&I);
        if (!Call)
          continue;
        // Match LLVM 10's direct-call query. Unresolved indirect targets,
        // aliases and pointer-cast callees are not resolved by this stage.
        const auto *Callee = Call->getCalledFunction();
        if (Callee && Members.count(Callee))
          Invocations[Call] = {&F, Callee, NextID++};
      }
  }
  return Invocations;
}
} // namespace

char HelloModule::ID = 0;
static llvm::RegisterPass<HelloModule>
    X("hello-module", "Print Hello World once per module", false, false);
