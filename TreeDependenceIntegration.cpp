#include "TreeDependenceIntegration.h"
#include "llvm/IR/Instructions.h"
#include "llvm/IR/Module.h"
#include "llvm/Support/CommandLine.h"
#include "llvm/Support/raw_ostream.h"
#include <algorithm>
namespace hello_module {
namespace {
llvm::cl::opt<bool> Analyze("hello-module-analyze",llvm::cl::desc("Analyze one configured recursive tree entry invocation"),llvm::cl::init(false));
llvm::cl::opt<std::string> EntryOption("hello-module-entry",llvm::cl::desc("Selected recursive SCC entry function"));
llvm::cl::opt<std::string> TypeOption("hello-module-node-type",llvm::cl::desc("Exact LLVM named node struct (without percent)"));
llvm::cl::list<std::string> FormalOptions("hello-module-node-formal",llvm::cl::desc("function:zero-based-parameter-index; repeat for every SCC member"));
llvm::cl::list<unsigned> FieldOptions("hello-module-child-fields",llvm::cl::CommaSeparated,llvm::cl::desc("Comma-separated node child-pointer field indices"));
llvm::cl::opt<bool> AssumeTree("hello-module-assume-stable-tree",llvm::cl::desc("Declare proper trees, stable child links during this invocation and disjoint nodes"),llvm::cl::init(false));
const char *outcome(ConditionalHazardStatus S) {
  switch(S) {
  case ConditionalHazardStatus::PotentialConflict:return "PotentialConflict";
  case ConditionalHazardStatus::NoCandidateUnderModel:return "NoCandidateUnderModel";
  case ConditionalHazardStatus::ReadOnlyNoWrites:return "ReadOnlyNoWrites";
  case ConditionalHazardStatus::Unknown:return "Unknown";
  } return "Unknown";
}
const char *checkStatus(DependenceCheckStatus S) {
  switch(S) {
  case DependenceCheckStatus::CandidateFound:return "CandidateFound";
  case DependenceCheckStatus::NoCandidate:return "NoCandidate";
  case DependenceCheckStatus::Unknown:return "Unknown";
  case DependenceCheckStatus::Unsupported:return "Unsupported";
  case DependenceCheckStatus::InvalidInput:return "InvalidInput";
  case DependenceCheckStatus::IncompatibleNamespace:return "IncompatibleNamespace";
  case DependenceCheckStatus::IncompatibleBindings:return "IncompatibleBindings";
  case DependenceCheckStatus::IncompatibleConfiguration:return "IncompatibleConfiguration";
  case DependenceCheckStatus::ContractConflict:return "ContractConflict";
  } return "Unknown";
}
const char *category(PotentialConflictKind K) {
  return K==PotentialConflictKind::RAW?"RAW":K==PotentialConflictKind::WAR?"WAR":"WAW";
}
bool special(const llvm::Argument &A) {
  const auto Attr=A.getParent()->getAttributes().getParamAttributes(A.getArgNo());
  for(auto K:{llvm::Attribute::ByVal,llvm::Attribute::InAlloca,llvm::Attribute::StructRet,
      llvm::Attribute::InReg,llvm::Attribute::Nest,llvm::Attribute::SwiftSelf,llvm::Attribute::SwiftError})
    if(Attr.hasAttribute(K)) return true;
  return false;
}
void reason(const std::string &S) { llvm::errs()<<"TreeAnalysis reason: "<<S<<'\n'; }
} // namespace
void RunConfiguredTreeAnalysis(llvm::Module &M,const InstructionIdentifiers &IDs,
    const RecursiveSCCs &SCCs,const std::vector<RecursiveControlAutomaton> &Controls,
    const std::vector<std::vector<AccessAutomaton>> &Accesses,
    const std::vector<std::vector<RecursivePointerCall>> &Bindings) {
  if(!Analyze) return;
  auto Invalid=[&](const std::string &Why) {
    llvm::errs()<<"TreeAnalysis scope Unknown configuration-invalid\n";reason(Why);
  };
  if(EntryOption.empty() || TypeOption.empty() || FormalOptions.empty() || FieldOptions.empty() || !AssumeTree) {
    Invalid("require entry, node-type, every node-formal, nonempty child-fields and explicit assume-stable-tree");return;
  }
  auto *Entry=M.getFunction(EntryOption);
  if(!Entry || Entry->isDeclaration()) {Invalid("entry is not a defined function");return;}
  std::size_t Index=0;
  for(;Index<SCCs.size();++Index)
    if(std::find(SCCs[Index].Functions.begin(),SCCs[Index].Functions.end(),Entry)!=SCCs[Index].Functions.end()) break;
  if(Index==SCCs.size()) {Invalid("entry is not in a detected recursive SCC; unresolved indirect recursion is unsupported");return;}
  const auto &S=SCCs[Index];const auto &Control=Controls[Index];
  TreeModelConfig Config;Config.NodeSchema=M.getTypeByName(TypeOption);
  if(!Config.NodeSchema || Config.NodeSchema->isOpaque()) {Invalid("node-type must name a defined LLVM struct");return;}
  auto Size=FixedAllocationBytes(Config.NodeSchema,M.getDataLayout());
  if(!Size || !*Size) {Invalid("DataLayout/node schema has unavailable or unsupported fixed layout");return;}
  llvm::Optional<unsigned> AS;
  for(const auto &Text:FormalOptions) {
    auto Pair=llvm::StringRef(Text).rsplit(':');unsigned N=0;
    if(Pair.first.empty() || Pair.second.empty() || Pair.second.getAsInteger(10,N)) {Invalid("node-formal must be function:nonnegative-index");return;}
    auto *F=M.getFunction(Pair.first);
    if(!F || std::find(S.Functions.begin(),S.Functions.end(),F)==S.Functions.end() || N>=F->arg_size()) {
      Invalid("node-formal must select an existing parameter of a selected SCC member");return;
    }
    auto *A=F->getArg(N);auto *T=llvm::dyn_cast<llvm::PointerType>(A->getType());
    if(!T || T->getElementType()!=Config.NodeSchema || special(*A) || (AS && *AS!=T->getAddressSpace())) {
      Invalid("selected formals must be ordinary pointers to the node schema in one address space");return;
    }
    AS=T->getAddressSpace();
    if(!Config.NodeFormals.emplace(F,A).second) {Invalid("duplicate node-formal for SCC member");return;}
  }
  if(Config.NodeFormals.size()!=S.Functions.size()) {Invalid("supply exactly one node-formal for every selected SCC member");return;}
  Config.NodeAddressSpace=*AS;
  Config.ChildFields.assign(FieldOptions.begin(),FieldOptions.end());
  std::sort(Config.ChildFields.begin(),Config.ChildFields.end());
  if(std::adjacent_find(Config.ChildFields.begin(),Config.ChildFields.end())!=Config.ChildFields.end()) {Invalid("duplicate child field");return;}
  auto *NodePointer=llvm::PointerType::get(Config.NodeSchema,*AS);
  for(auto Field:Config.ChildFields)
    if(Field>=Config.NodeSchema->getNumElements() || Config.NodeSchema->getElementType(Field)!=NodePointer ||
       !FixedAllocationBytes(Config.NodeSchema->getElementType(Field),M.getDataLayout())) {
      Invalid("each child field must be a sized node pointer in the configured address space");return;
    }
  Config.DeclaredAssumptions={true,true,true};
  Config.Symbols=CanonicalTreeSymbols::create(Config.NodeSchema,*AS,Config.ChildFields,"configured tree children");
  llvm::errs()<<"TreeAnalysis entry @"<<Entry->getName()<<" SCC";
  for(auto *F:S.Functions) llvm::errs()<<" @"<<F->getName();
  llvm::errs()<<"; one arbitrary fixed dynamic entry invocation\n"
    <<"TreeAnalysis assumptions: declared proper trees, stable child links throughout this invocation, disjoint node storage; not proved\n"
    <<"TreeAnalysis conditions: SameRoot = selected node argument of this invocation; predicate-abstracted; no cross-invocation or whole-module claim\n";
  auto Plan=PlanHazardPairs(S,IDs);
  auto Local=BuildLocalSequencingSummary(S,IDs);
  auto Raw=MakeRawCallSymbolNamespace(Control,"configured original calls");
  std::string EntryName;
  if(Control.Graph) for(const auto &E:Control.Graph->Entries) if(E.Function==Entry) EntryName=E.Name;
  // Exactly ONE opaque occurrence object for both roles in every direction.
  HazardQueryScope Scope{EntryName,DynamicInvocationContext::sameInvocation(*Entry,"configured fixed entry invocation"),
    {RootRelationship::SameRoot,"selected node argument of the configured fixed entry invocation",true},Config,Raw.Namespace};
  struct Prepared { const AccessAutomaton *Access=nullptr;std::unique_ptr<AccessAutomaton> Owned;StructuralAccessResult Structural; };
  std::map<const llvm::Instruction *,Prepared> PreparedReferences;
  if(Plan.Plan) for(auto *I:Plan.Plan->References) {
    Prepared P;
    for(const auto &A:Accesses[Index]) if(A.Reference==I) {P.Access=&A;break;}
    if(!P.Access) {P.Owned=std::make_unique<AccessAutomaton>(BuildAccessAutomaton(Control,*I));P.Access=P.Owned.get();}
    P.Structural=BuildStructuralAccessAutomaton(*P.Access,Control,Bindings[Index],Config,M.getDataLayout());
    PreparedReferences.emplace(I,std::move(P));
  }
  std::vector<DirectionalCheck> Checks;
  if(Plan.Plan) for(const auto &Pair:Plan.Plan->Pairs) for(auto Direction:Pair.Directions) {
    const auto &L=PreparedReferences.at(Direction.Before),&R=PreparedReferences.at(Direction.After);
    auto PairNS=MakePairEncodingNamespace(Raw.Namespace,*Direction.Before,*Direction.After,"configured pair roles");
    auto H=hello_module::ConstructHDFA(Local,Control,*L.Access,EntryName,Raw.Namespace,
      *R.Access,EntryName,Raw.Namespace,Scope.Occurrence,PairNS.Namespace);
    auto K=hello_module::ConstructKDFA(L.Structural,EntryName,R.Structural,EntryName,Scope.Roots);
    auto Lift=hello_module::LiftCommonLocationToPairEncoding(K,H);
    auto D=hello_module::ConstructDependenceDFA(H,Lift);
    auto Check=std::make_shared<DependenceCheckResult>(hello_module::CheckDependence(D));
    // Retain reasons from both spatial and ordering sides, even when the first
    // upstream failure prevents later construction. Never substitute a negative.
    if(Check->Status!=DependenceCheckStatus::CandidateFound && Check->Status!=DependenceCheckStatus::NoCandidate) {
      Check->Reasons.insert(Check->Reasons.end(),K.Reasons.begin(),K.Reasons.end());
      Check->Reasons.insert(Check->Reasons.end(),PairNS.Reasons.begin(),PairNS.Reasons.end());
    }
    Checks.push_back({Direction,std::move(Check)});
  }
  // Always call the reporter, including empty plans and unavailable control.
  auto Report=ReportConditionalHazards(Plan,Scope,Checks);
  std::set<std::string> ReportedReasons;
  auto EmitReason=[&](const std::string &Why) {
    if(ReportedReasons.insert(Why).second) reason(Why);
  };
  std::size_t Requested=0,Completed=0;
  if(Plan.Plan) for(const auto &P:Plan.Plan->Pairs) Requested+=P.Directions.size();
  for(const auto &C:Checks) {
    const auto Status=C.Result->Status;
    if(Status==DependenceCheckStatus::CandidateFound || Status==DependenceCheckStatus::NoCandidate) ++Completed;
    llvm::errs()<<"TreeAnalysis direction "<<IDs.lookup(C.Direction.Before)<<" -> "<<IDs.lookup(C.Direction.After)<<' '<<checkStatus(Status)<<'\n';
    std::set<std::string> Seen;
    for(const auto &Why:C.Result->Reasons) if(Seen.insert(Why).second) EmitReason(Why);
  }
  llvm::errs()<<"TreeAnalysis counts references="<<(Plan.Plan?Plan.Plan->References.size():0)
    <<" pairs="<<(Plan.Plan?Plan.Plan->Pairs.size():0)<<" requested="<<Requested
    <<" processed="<<Checks.size()<<" completed="<<Completed<<'\n';
  if(Report.Plan) for(const auto &Gap:Report.Plan->Gaps) {
    llvm::errs()<<"TreeAnalysis coverage-gap";
    if(Gap.Instruction) llvm::errs()<<" instruction="<<IDs.lookup(Gap.Instruction);
    llvm::errs()<<": "<<Gap.Reason<<'\n';
  }
  for(const auto &P:Report.Pairs) {
    llvm::errs()<<"TreeAnalysis pair "<<IDs.lookup(P.Pair.First)<<' '<<IDs.lookup(P.Pair.Second)<<' '<<outcome(P.Status)<<'\n';
    for(const auto &C:P.Candidates) {
      const auto &Cert=*C.Checked->Certificate;
      llvm::errs()<<"TreeAnalysis candidate "<<IDs.lookup(C.Direction.Before)<<" -> "<<IDs.lookup(C.Direction.After)<<' '<<category(C.Kind)
        <<" abstract-certificate tokens="<<Cert.Encoding.Symbols.size()
        <<" left-calls="<<Cert.Histories.Left.size()-1<<" right-calls="<<Cert.Histories.Right.size()-1<<'\n';
    }
    std::set<std::string> Seen;for(const auto &Why:P.Reasons) if(Seen.insert(Why).second) EmitReason(Why);
  }
  for(const auto &Why:Report.Reasons) EmitReason(Why);
  for(const auto &Why:Plan.Reasons) EmitReason(Why);
  // Preparation failures are relevant even with zero write pairs.
  for(const auto &Why:Control.Reasons) EmitReason(Why.Message);
  for(const auto &Why:Local.Reasons) EmitReason(Why.Message);
  for(const auto &Why:Raw.Reasons) EmitReason(Why);
  llvm::errs()<<"TreeAnalysis scope "<<outcome(Report.Status)<<" coverage="<<(Report.CoverageComplete?"complete":"incomplete")
    <<" (conditional predicate-abstracted selected invocation only)\n";
}
} // namespace hello_module
