#include "ConditionalHazards.h"
#include "llvm/IR/InstIterator.h"
#include "llvm/IR/IntrinsicInst.h"
#include "llvm/IR/Module.h"
#include <algorithm>
namespace hello_module {
namespace {
bool store(const llvm::Instruction *I) { return llvm::isa<llvm::StoreInst>(I); }
bool sameConfig(const TreeModelConfig &A,const TreeModelConfig &B) {
  return A.NodeSchema==B.NodeSchema && A.NodeAddressSpace==B.NodeAddressSpace &&
    A.NodeFormals==B.NodeFormals && A.ChildFields==B.ChildFields && A.Symbols && B.Symbols &&
    A.Symbols->nameSpace().compatible(B.Symbols->nameSpace()) &&
    A.DeclaredAssumptions.ProperTreeNoCyclesOrSharing==B.DeclaredAssumptions.ProperTreeNoCyclesOrSharing &&
    A.DeclaredAssumptions.ChildLinksUnchangedDuringTraversal==B.DeclaredAssumptions.ChildLinksUnchangedDuringTraversal &&
    A.DeclaredAssumptions.NodeObjectsDisjoint==B.DeclaredAssumptions.NodeObjectsDisjoint;
}
bool sameRoots(const RootComparisonContext &A,const RootComparisonContext &B) {
  return A.Relationship==B.Relationship && A.Declaration==B.Declaration &&
    A.TreeContractCoversBothContexts==B.TreeContractCoversBothContexts;
}
bool matches(const DependenceGraph &G,const HazardQueryScope &S,HazardDirection D) {
  return G.Encoding && G.Encoding->leftReference()==D.Before && G.Encoding->rightReference()==D.After &&
    G.Occurrence.relation()==S.Occurrence.relation() && G.Occurrence.entryFunction()==S.Occurrence.entryFunction() &&
    G.Occurrence.occurrence()==S.Occurrence.occurrence() &&
    G.HSource.LeftPrefix.EntryName==S.Entry && G.HSource.RightPrefix.EntryName==S.Entry &&
    G.HSource.LeftPrefix.Namespace && G.HSource.RightPrefix.Namespace && S.Calls &&
    G.HSource.LeftPrefix.Namespace->identity().compatible(S.Calls->identity()) &&
    G.HSource.RightPrefix.Namespace->identity().compatible(S.Calls->identity()) &&
    sameRoots(G.SpatialSource.Roots,S.Roots) && sameConfig(G.SpatialSource.LeftStructural.Config,S.Tree) &&
    sameConfig(G.SpatialSource.RightStructural.Config,S.Tree);
}
bool sameWord(const RawHistoryWord &A,const RawHistoryWord &B) {
  if(A.size()!=B.size()) return false;
  for(std::size_t I=0;I<A.size();++I) {
    if(A[I].kind()!=B[I].kind()) return false;
    if(A[I].kind()==RawHistoryToken::Kind::Endpoint) { if(A[I].endpoint()!=B[I].endpoint()) return false; }
    else if(A[I].callSymbol()!=B[I].callSymbol() || !A[I].nameSpace() || !B[I].nameSpace() ||
      !A[I].nameSpace()->identity().compatible(B[I].nameSpace()->identity())) return false;
  }
  return true;
}
bool validSuccess(const DependenceCheckResult &R) {
  if(!R.Scope || (R.Status!=DependenceCheckStatus::CandidateFound && R.Status!=DependenceCheckStatus::NoCandidate)) return false;
  DependenceAutomaton D; D.Status=DependenceAutomatonStatus::SupportedAbstractCandidateRelation;
  D.Graph=std::make_unique<DependenceGraph>(*R.Scope);
  auto Rechecked=CheckDependence(D);
  if(Rechecked.Status!=R.Status) return false;
  if(R.Status==DependenceCheckStatus::NoCandidate) return !R.Certificate;
  if(!R.Certificate) return false;
  const auto &C=*R.Certificate;
  if(!R.Scope->acceptsSerialization(C.Encoding) || C.Path.size()!=C.Encoding.Symbols.size()+1 ||
    C.Path.front()!=R.Scope->Initial || !R.Scope->Accepting.count(C.Path.back())) return false;
  for(std::size_t I=1;I<C.Path.size();++I) {
    if(C.Path[I-1].Value>=R.Scope->States.size()) return false;
    auto E=R.Scope->States[C.Path[I-1].Value].Transitions.find(C.Encoding.Symbols[I-1]);
    auto P=R.Predecessors.find(C.Path[I]);
    if(E==R.Scope->States[C.Path[I-1].Value].Transitions.end() || E->second!=C.Path[I] ||
      P==R.Predecessors.end() || P->second.State!=C.Path[I-1] || P->second.Symbol!=C.Encoding.Symbols[I-1]) return false;
  }
  auto Decoded=DecodePairWord(C.Encoding);
  return Decoded.Histories && sameWord(Decoded.Histories->Left,C.Histories.Left) &&
    sameWord(Decoded.Histories->Right,C.Histories.Right);
}
} // namespace

HazardPlanResult PlanHazardPairs(const RecursiveSCC &S,const InstructionIdentifiers &IDs) {
  HazardPlanResult R;
  auto Invalid=[&](const char *Why) { R.Reasons.push_back(Why); };
  if(S.Functions.empty()) { Invalid("empty supplied SCC"); return R; }
  const llvm::Module *M=nullptr; std::set<const llvm::Function *> Members;
  for(auto *F:S.Functions) {
    if(!F || F->isDeclaration() || !F->getParent() || !Members.insert(F).second || (M && M!=F->getParent())) {
      Invalid("SCC must contain unique defined functions from one module"); return R;
    }
    M=F->getParent();
  }
  std::set<InstructionIdentifier> Unique; std::size_t Count=0;
  for(const auto &F:*M) for(const auto &I:llvm::instructions(F)) {
    ++Count; auto ID=IDs.find(&I);
    if(ID==IDs.end() || !Unique.insert(ID->second).second) {
      Invalid("instruction IDs must cover every module instruction uniquely"); return R;
    }
  }
  if(Count!=IDs.size()) { Invalid("instruction provenance contains foreign/stale entries"); return R; }
  auto P=std::make_unique<HazardPairPlan>();P->IDs=IDs;
  for(const auto &F:*M) if(Members.count(&F)) P->SCC.Functions.push_back(&F);
  auto Local=BuildLocalSequencingSummary(P->SCC,IDs);
  for(const auto &E:Local.Reasons) P->Gaps.push_back({E.Instruction,"control coverage: "+E.Message});
  if(!Local.Graph && Local.Reasons.empty()) P->Gaps.push_back({nullptr,"incomplete local control coverage"});
  for(auto *F:P->SCC.Functions) for(const auto &I:llvm::instructions(F)) {
    if(const auto *L=llvm::dyn_cast<llvm::LoadInst>(&I)) {
      P->References.push_back(&I);
      if(L->isAtomic() || L->isVolatile()) P->Gaps.push_back({&I,"atomic/volatile load effects are not modeled"});
    } else if(const auto *W=llvm::dyn_cast<llvm::StoreInst>(&I)) {
      P->References.push_back(&I);
      if(W->isAtomic() || W->isVolatile()) P->Gaps.push_back({&I,"atomic/volatile store effects are not modeled"});
    } else if(const auto *C=llvm::dyn_cast<llvm::CallBase>(&I)) {
      if(llvm::isa<llvm::DbgInfoIntrinsic>(C)) continue;
      if(llvm::isa<llvm::MemIntrinsic>(C)) P->Gaps.push_back({&I,"memory intrinsic effects are not modeled"});
      else if(!llvm::isa<llvm::CallInst>(C) || !C->getCalledFunction() || !Members.count(C->getCalledFunction()) ||
        C->isMustTailCall() || C->hasOperandBundles()) P->Gaps.push_back({&I,"unmodeled call effects"});
      // Ordinary intra-SCC calls use the scanned member bodies, NOT generic
      // mayReadOrWriteMemory flags. Other call/control restrictions stay above.
    } else if(llvm::isa<llvm::AtomicRMWInst>(&I) || llvm::isa<llvm::AtomicCmpXchgInst>(&I) ||
              llvm::isa<llvm::FenceInst>(&I) || I.mayReadOrWriteMemory())
      P->Gaps.push_back({&I,"unmodeled atomic, fence or other memory effect"});
  }
  auto Bindings=DescribeRecursivePointerArguments(P->SCC,IDs,M->getDataLayout());
  for(const auto &C:Bindings) {
    for(const auto &Why:C.UnsupportedReasons) P->Gaps.push_back({C.Call,"call passing semantics: "+Why});
    for(const auto &B:C.Bindings) if(B.Status==PointerBindingStatus::Unsupported)
      for(const auto &Why:B.Reasons) P->Gaps.push_back({C.Call,"parameter passing semantics: "+Why});
  }
  for(std::size_t I=0;I<P->References.size();++I) for(std::size_t J=I;J<P->References.size();++J) {
    auto *A=P->References[I],*B=P->References[J];
    if(!store(A) && !store(B)) continue;
    PlannedHazardPair Pair{A,B,{{A,B}}};
    if(I!=J) Pair.Directions.push_back({B,A});
    P->Pairs.push_back(std::move(Pair));
  }
  R.Plan=std::move(P);return R;
}

ConditionalHazardReport ReportConditionalHazards(const HazardPlanResult &Input,
    const HazardQueryScope &S,const std::vector<DirectionalCheck> &Checks) {
  ConditionalHazardReport R; R.Scope=S;
  if(!Input.Plan) { R.Reasons=Input.Reasons;R.Reasons.push_back("missing valid pair plan");return R; }
  // Rescan so edited pair lists or removed coverage gaps cannot hide work.
  auto Fresh=PlanHazardPairs(Input.Plan->SCC,Input.Plan->IDs);
  if(!Fresh.Plan) {R.Reasons=Fresh.Reasons;return R;}
  R.Plan=std::move(Fresh.Plan);R.CoverageComplete=R.Plan->Gaps.empty();
  bool ScopeOK=S.Calls && S.Occurrence.relation()==InvocationRelation::SameDynamicInvocation &&
    S.Occurrence.occurrence() && S.Roots.Relationship==RootRelationship::SameRoot &&
    S.Roots.TreeContractCoversBothContexts && S.Tree.Symbols && S.Tree.NodeSchema &&
    S.Tree.DeclaredAssumptions.ProperTreeNoCyclesOrSharing &&
    S.Tree.DeclaredAssumptions.ChildLinksUnchangedDuringTraversal && S.Tree.DeclaredAssumptions.NodeObjectsDisjoint;
  if(ScopeOK) {
    ScopeOK=S.Tree.Symbols->schema()==S.Tree.NodeSchema &&
      S.Tree.Symbols->addressSpace()==S.Tree.NodeAddressSpace &&
      S.Tree.NodeFormals.size()==R.Plan->SCC.Functions.size();
    std::set<unsigned> Fields(S.Tree.ChildFields.begin(),S.Tree.ChildFields.end());
    ScopeOK=ScopeOK && Fields.size()==S.Tree.ChildFields.size() && Fields.size()==S.Tree.Symbols->fields().size();
    for(auto Field:Fields) if(!S.Tree.Symbols->fields().count(Field)) ScopeOK=false;
    for(auto *F:R.Plan->SCC.Functions) {
      auto A=S.Tree.NodeFormals.find(F);
      if(A==S.Tree.NodeFormals.end() || !A->second || A->second->getParent()!=F ||
        !A->second->getType()->isPointerTy() ||
        A->second->getType()->getPointerElementType()!=S.Tree.NodeSchema ||
        A->second->getType()->getPointerAddressSpace()!=S.Tree.NodeAddressSpace) ScopeOK=false;
    }
  }
  if(ScopeOK) {
    std::set<const llvm::Function *> Functions;std::set<const llvm::Instruction *> Recorded;
    bool Entry=false;
    for(const auto &E:S.Calls->source().Entries) {Functions.insert(E.Function);if(E.Name==S.Entry && E.Function==S.Occurrence.entryFunction()) Entry=true;}
    ScopeOK=Entry && Functions==std::set<const llvm::Function *>(R.Plan->SCC.Functions.begin(),R.Plan->SCC.Functions.end());
    for(const auto &P:S.Calls->source().Points) if(P.Instruction) {
      auto ID=R.Plan->IDs.find(P.Instruction);
      if(ID==R.Plan->IDs.end() || !P.Identifier || *P.Identifier!=ID->second || !Functions.count(P.Function)) ScopeOK=false;
      Recorded.insert(P.Instruction);
    }
    for(auto *F:R.Plan->SCC.Functions) for(const auto &I:llvm::instructions(F)) if(!Recorded.count(&I)) ScopeOK=false;
  }
  if(!ScopeOK) R.Reasons.push_back("intended occurrence/entry/root/tree/raw provenance scope is missing or incompatible");
  bool Any=false,All=ScopeOK;
  std::set<std::pair<const llvm::Instruction *,const llvm::Instruction *>> Requested;
  for(const auto &P:R.Plan->Pairs) {
    ConditionalPairReport PR;PR.Pair=P;bool Complete=ScopeOK;
    for(auto D:P.Directions) {
      Requested.insert({D.Before,D.After});unsigned Matches=0;bool Negative=false;
      for(const auto &C:Checks) if(C.Direction.Before==D.Before && C.Direction.After==D.After) {
        ++Matches;PR.Inputs.push_back(C);
        if(!ScopeOK || !C.Result || !C.Result->Scope || !matches(*C.Result->Scope,S,D) || !validSuccess(*C.Result)) {
          Complete=false;PR.Reasons.push_back("missing/non-success/mismatched directional result");
          if(C.Result) PR.Reasons.insert(PR.Reasons.end(),C.Result->Reasons.begin(),C.Result->Reasons.end());
          continue;
        }
        if(C.Result->Status==DependenceCheckStatus::CandidateFound) {
          auto Kind=store(D.Before)?(store(D.After)?PotentialConflictKind::WAW:PotentialConflictKind::RAW):PotentialConflictKind::WAR;
          PR.Candidates.push_back({D,Kind,C.Result});
        } else Negative=true;
      }
      if(Matches!=1) {Complete=false;PR.Reasons.push_back(Matches?"duplicate directional results":"required direction is missing");}
      if(!Negative) Complete=false;
    }
    if(!PR.Candidates.empty()) {PR.Status=ConditionalHazardStatus::PotentialConflict;Any=true;}
    else if(Complete) PR.Status=ConditionalHazardStatus::NoCandidateUnderModel;
    else All=false;
    R.Pairs.push_back(std::move(PR));
  }
  for(const auto &C:Checks) if(!Requested.count({C.Direction.Before,C.Direction.After})) {
    All=false;R.Reasons.push_back("unexpected result outside the planned directions");
  }
  if(Any) R.Status=ConditionalHazardStatus::PotentialConflict;
  else if(!R.CoverageComplete || !All) R.Status=ConditionalHazardStatus::Unknown;
  else R.Status=R.Plan->Pairs.empty()?ConditionalHazardStatus::ReadOnlyNoWrites:ConditionalHazardStatus::NoCandidateUnderModel;
  if(!R.CoverageComplete) R.Reasons.push_back("incomplete coverage; no complete scope-level no-hazard conclusion");
  return R;
}
} // namespace hello_module
