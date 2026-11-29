#ifndef HELLO_MODULE_PAIR_WORD_SEARCH_H
#define HELLO_MODULE_PAIR_WORD_SEARCH_H

#include "PairHistoryEncoding.h"
#include <algorithm>
#include <tuple>

namespace hello_module {
namespace detail {
// Finite search for a common legal serialization of two supplied words. The
// caller's transition function decides acceptance (lift or H/lift product).
// Position increases at every suffix step, including forwarding and endpoints;
// this is not a recursion-depth bound or enumeration of unrelated histories.
// Result provides Status, Reason, Accepted and Witness (the accepted encoding).
template <class Result, class StateID, class Transition, class Acceptance>
Result SearchPairSerializations(std::shared_ptr<const PairEncodingNamespace> Encoding,
    const RawHistoryWord &Left, const RawHistoryWord &Right, StateID Initial,
    Transition Step, Acceptance Accepts) {
  Result R;
  // Reuse exact endpoint/raw-namespace checks, but do NOT use acceptance of this
  // default serialization as a pair answer. Only its fixed Sync/Fork prefix is
  // common to all legal shuffles.
  auto Default = EncodeHistoryPair(Encoding, Left, Right);
  if (!Default.Word) {
    R.Status = Default.Status;
    R.Reason = Default.Reason;
    return R;
  }
  R.Status = PairWordStatus::Success;
  R.Accepted = false;
  std::vector<PairSymbolID> Fixed;
  std::size_t Common = 0;
  auto State = Initial;
  for (auto Symbol : Default.Word->Symbols) {
    Fixed.push_back(Symbol);
    auto Next = Step(State, Symbol);
    if (!Next) return R;
    State = *Next;
    if (Encoding->tokens()[Symbol.Value].Kind == PairTokenKind::Fork) break;
    ++Common;
  }
  struct Position {
    std::size_t Left, Right;
    StateID State;
    std::size_t Previous;
    llvm::Optional<PairSymbolID> Via;
  };
  using Key = std::tuple<std::size_t, std::size_t, StateID>;
  std::vector<Position> Work{{Common+1, Common+1, State, 0, llvm::None}};
  std::set<Key> Seen{{Common+1, Common+1, State}};
  for (std::size_t I = 0; I < Work.size(); ++I) {
    const auto P = Work[I];
    if (P.Left == Left.size() && P.Right == Right.size() && Accepts(P.State)) {
      std::vector<PairSymbolID> Suffix;
      for (auto Back = I; Work[Back].Via; Back = Work[Back].Previous) Suffix.push_back(*Work[Back].Via);
      std::reverse(Suffix.begin(), Suffix.end());
      Fixed.insert(Fixed.end(), Suffix.begin(), Suffix.end());
      R.Witness.reset(new PairWord{Encoding, std::move(Fixed)});
      R.Accepted = true;
      return R;
    }
    for (auto Side : {PairSide::Left, PairSide::Right}) {
      const auto &Track = Side == PairSide::Left ? Left : Right;
      auto At = Side == PairSide::Left ? P.Left : P.Right;
      if (At == Track.size()) continue;
      const auto &T = Track[At];
      auto Item = T.kind() == RawHistoryToken::Kind::Call ? PairItem::call(T.callSymbol()) :
          (Side == PairSide::Left ? PairItem::endLeft() : PairItem::endRight());
      auto Symbol = Side == PairSide::Left ? Encoding->left(Item) : Encoding->right(Item);
      if (!Symbol) {
        R.Status = PairWordStatus::InvalidInput;
        R.Accepted = llvm::None;
        R.Reason = "missing pair token interpretation for validated raw item";
        return R;
      }
      auto Next = Step(P.State, *Symbol);
      if (!Next) continue;
      auto L = P.Left + (Side == PairSide::Left), W = P.Right + (Side == PairSide::Right);
      if (Seen.emplace(L, W, *Next).second)
        Work.push_back({L, W, *Next, I, *Symbol});
    }
  }
  return R;
}
} // namespace detail
} // namespace hello_module
#endif
