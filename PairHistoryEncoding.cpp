#include "PairHistoryEncoding.h"

#include "llvm/IR/Instructions.h"

namespace hello_module {
namespace {
bool sameItem(PairItem A, PairItem B) {
  return A.Kind == B.Kind && (A.Kind != PairItemKind::Call || A.Call == B.Call);
}
bool sameCall(PairItem A, PairItem B) {
  return A.Kind == PairItemKind::Call && B.Kind == PairItemKind::Call && A.Call == B.Call;
}
bool sameToken(const PairToken &A, const PairToken &B) {
  if (A.Kind != B.Kind) return false;
  if (A.Kind == PairTokenKind::Left) return sameItem(A.Left, B.Left);
  if (A.Kind == PairTokenKind::Right) return sameItem(A.Right, B.Right);
  return sameItem(A.Left, B.Left) && sameItem(A.Right, B.Right);
}
llvm::Optional<automata::NFAStateID> before(const AncestryGraph &G, const llvm::Instruction &X) {
  llvm::Optional<automata::NFAStateID> Found;
  for (std::size_t I = 0; I < G.Points.size(); ++I) {
    const auto &P = G.Points[I];
    if (P.Instruction != &X) continue;
    if (Found || !P.Identifier || P.Function != X.getFunction() || P.Block != X.getParent())
      return llvm::None;
    Found = automata::NFAStateID(I);
  }
  return Found;
}
} // namespace

PairEncodingNamespace::PairEncodingNamespace(std::shared_ptr<const RawCallSymbolNamespace> Raw,
    const llvm::Instruction &R, const llvm::Instruction &W,
    automata::NFAStateID BeforeR, automata::NFAStateID BeforeW, const std::string &Label)
    : Identity(automata::AlphabetNamespace::create(Label)), Raw(std::move(Raw)),
      R(&R), W(&W), BeforeR(BeforeR), BeforeW(BeforeW) {
  std::vector<PairItem> Left, Right;
  for (auto C : this->Raw->source().NFA.symbols()) {
    auto I = PairItem::call(C);
    Tokens.push_back({PairTokenKind::Sync, I, I});
    Left.push_back(I);
    Right.push_back(I);
  }
  Left.push_back(PairItem::endLeft());
  Right.push_back(PairItem::endRight());
  for (auto L : Left)
    for (auto R : Right)
      if (!sameCall(L, R)) Tokens.push_back({PairTokenKind::Fork, L, R});
  for (auto L : Left) Tokens.push_back({PairTokenKind::Left, L, PairItem::endRight()});
  for (auto R : Right) Tokens.push_back({PairTokenKind::Right, PairItem::endLeft(), R});
}
llvm::Optional<PairSymbolID> PairEncodingNamespace::find(PairToken T) const {
  for (std::size_t I = 0; I < Tokens.size(); ++I)
    if (sameToken(T, Tokens[I])) return PairSymbolID(I);
  return llvm::None;
}
llvm::Optional<PairSymbolID> PairEncodingNamespace::sync(automata::SymbolID C) const {
  return find({PairTokenKind::Sync, PairItem::call(C), PairItem::call(C)});
}
llvm::Optional<PairSymbolID> PairEncodingNamespace::fork(PairItem L, PairItem R) const {
  return find({PairTokenKind::Fork, L, R});
}
llvm::Optional<PairSymbolID> PairEncodingNamespace::left(PairItem I) const {
  return find({PairTokenKind::Left, I, PairItem::endRight()});
}
llvm::Optional<PairSymbolID> PairEncodingNamespace::right(PairItem I) const {
  return find({PairTokenKind::Right, PairItem::endLeft(), I});
}
PairNamespaceResult MakePairEncodingNamespace(std::shared_ptr<const RawCallSymbolNamespace> Calls,
    const llvm::Instruction &R, const llvm::Instruction &W, const std::string &Label) {
  PairNamespaceResult Result;
  if (!Calls || !Calls->identity().valid()) {
    Result.Status = RawHistoryStatus::IncompatibleNamespace;
    Result.Reasons.push_back("missing original raw-call namespace");
    return Result;
  }
  if ((!llvm::isa<llvm::LoadInst>(R) && !llvm::isa<llvm::StoreInst>(R)) ||
      (!llvm::isa<llvm::LoadInst>(W) && !llvm::isa<llvm::StoreInst>(W))) {
    Result.Reasons.push_back("pair endpoints must be exact load/store instructions");
    return Result;
  }
  auto BR = before(Calls->source(), R), BW = before(Calls->source(), W);
  if (!BR || !BW) {
    Result.Reasons.push_back("pair endpoint lacks exact original control provenance");
    return Result;
  }
  Result.Namespace.reset(new PairEncodingNamespace(std::move(Calls), R, W, *BR, *BW, Label));
  Result.Status = RawHistoryStatus::SupportedAbstractModel;
  return Result;
}

PairDecodeResult DecodePairWord(const PairWord &Word) {
  PairDecodeResult R;
  if (!Word.Namespace || !Word.Namespace->identity().valid()) {
    R.Reason = "missing pair encoding namespace";
    return R;
  }
  R.Status = PairWordStatus::MalformedWord;
  auto Pair = std::make_unique<DecodedHistoryPair>();
  bool Split = false, EndedLeft = false, EndedRight = false;
  auto Append = [&](PairItem I, PairSide Side) {
    bool &Ended = Side == PairSide::Left ? EndedLeft : EndedRight;
    auto &Track = Side == PairSide::Left ? Pair->Left : Pair->Right;
    if (Ended) { R.Reason = "side advanced after its endpoint"; return false; }
    if (I.Kind == PairItemKind::Call) {
      Track.push_back(RawHistoryToken::call(Word.Namespace->rawNamespace(), I.Call));
    } else {
      auto Expected = Side == PairSide::Left ? PairItemKind::EndLeft : PairItemKind::EndRight;
      if (I.Kind != Expected) { R.Reason = "wrong endpoint role"; return false; }
      Track.push_back(RawHistoryToken::end(*(Side == PairSide::Left ?
          Word.Namespace->leftReference() : Word.Namespace->rightReference())));
      Ended = true;
    }
    return true;
  };
  for (auto ID : Word.Symbols) {
    if (ID.Value >= Word.Namespace->tokens().size()) { R.Reason = "unknown pair symbol"; return R; }
    const auto &T = Word.Namespace->tokens()[ID.Value];
    switch (T.Kind) {
    case PairTokenKind::Sync:
      if (Split) { R.Reason = "Sync after Fork"; return R; }
      if (!Append(T.Left, PairSide::Left) || !Append(T.Right, PairSide::Right)) return R;
      break;
    case PairTokenKind::Fork:
      if (Split || sameCall(T.Left, T.Right)) {
        R.Reason = "repeated Fork or Fork(C,C)"; return R;
      }
      Split = true;
      if (!Append(T.Left, PairSide::Left) || !Append(T.Right, PairSide::Right)) return R;
      break;
    case PairTokenKind::Left:
      if (!Split) { R.Reason = "Left before Fork"; return R; }
      if (!Append(T.Left, PairSide::Left)) return R;
      break;
    case PairTokenKind::Right:
      if (!Split) { R.Reason = "Right before Fork"; return R; }
      if (!Append(T.Right, PairSide::Right)) return R;
      break;
    }
  }
  if (!Split || !EndedLeft || !EndedRight) {
    R.Reason = "pair word must Fork exactly once and consume both endpoints";
    return R;
  }
  R.Status = PairWordStatus::Success;
  R.Histories = std::move(Pair);
  return R;
}

PairEncodeResult EncodeHistoryPair(std::shared_ptr<const PairEncodingNamespace> NS,
    const RawHistoryWord &Left, const RawHistoryWord &Right,
    const std::vector<PairSide> *SuffixSchedule) {
  PairEncodeResult R;
  if (!NS || !NS->identity().valid()) { R.Reason = "missing pair encoding namespace"; return R; }
  auto Validate = [&](const RawHistoryWord &W, const llvm::Instruction *X) {
    if (W.empty()) { R.Reason = "raw history lacks endpoint"; R.Status = PairWordStatus::MalformedWord; return false; }
    for (std::size_t I = 0; I < W.size(); ++I) {
      if (W[I].kind() == RawHistoryToken::Kind::Endpoint) {
        if (I != W.size()-1 || W[I].endpoint() != X) {
          R.Reason = "raw history has an incorrect, repeated or nonfinal endpoint";
          R.Status = PairWordStatus::MalformedWord; return false;
        }
      } else {
        if (I == W.size()-1) { R.Reason = "raw history lacks endpoint"; R.Status = PairWordStatus::MalformedWord; return false; }
        if (!W[I].nameSpace() || !W[I].nameSpace()->identity().compatible(NS->rawNamespace()->identity()) ||
            !NS->rawNamespace()->source().NFA.symbols().count(W[I].callSymbol())) {
          R.Reason = "raw history has an incompatible namespace or unknown call"; return false;
        }
      }
    }
    return true;
  };
  if (!Validate(Left, NS->leftReference()) || !Validate(Right, NS->rightReference())) return R;
  auto Word = std::make_unique<PairWord>();
  Word->Namespace = NS;
  std::size_t L = 0, W = 0;
  while (L+1 < Left.size() && W+1 < Right.size() && Left[L].callSymbol() == Right[W].callSymbol()) {
    Word->Symbols.push_back(*NS->sync(Left[L].callSymbol()));
    ++L; ++W;
  }
  auto Item = [](const RawHistoryToken &T, PairSide Side) {
    return T.kind() == RawHistoryToken::Kind::Call ? PairItem::call(T.callSymbol()) :
        (Side == PairSide::Left ? PairItem::endLeft() : PairItem::endRight());
  };
  Word->Symbols.push_back(*NS->fork(Item(Left[L++], PairSide::Left), Item(Right[W++], PairSide::Right)));
  std::vector<PairSide> DefaultSchedule;
  if (!SuffixSchedule) {
    DefaultSchedule.insert(DefaultSchedule.end(), Left.size()-L, PairSide::Left);
    DefaultSchedule.insert(DefaultSchedule.end(), Right.size()-W, PairSide::Right);
    SuffixSchedule = &DefaultSchedule;
  }
  R.Status = PairWordStatus::MalformedWord;
  for (auto Side : *SuffixSchedule) {
    if (Side == PairSide::Left && L < Left.size()) {
      Word->Symbols.push_back(*NS->left(Item(Left[L++], Side)));
    } else if (Side == PairSide::Right && W < Right.size()) {
      Word->Symbols.push_back(*NS->right(Item(Right[W++], Side)));
    } else {
      R.Reason = "suffix schedule advances an ended side or has an invalid role";
      return R;
    }
  }
  if (L != Left.size() || W != Right.size()) { R.Reason = "suffix schedule is incomplete"; return R; }
  R.Status = PairWordStatus::Success;
  R.Word = std::move(Word);
  return R;
}

} // namespace hello_module
