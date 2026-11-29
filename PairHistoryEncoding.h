#ifndef HELLO_MODULE_PAIR_HISTORY_ENCODING_H
#define HELLO_MODULE_PAIR_HISTORY_ENCODING_H

#include "RawHistoryValidator.h"

namespace hello_module {

struct PairSymbolTag;
using PairSymbolID = automata::ID<PairSymbolTag>;
enum class PairSide { Left, Right };
enum class PairItemKind { Call, EndLeft, EndRight };
struct PairItem {
  PairItemKind Kind;
  automata::SymbolID Call;
  static PairItem call(automata::SymbolID C) { return {PairItemKind::Call, C}; }
  static PairItem endLeft() { return {PairItemKind::EndLeft, automata::SymbolID(0)}; }
  static PairItem endRight() { return {PairItemKind::EndRight, automata::SymbolID(0)}; }
};
enum class PairTokenKind { Sync, Fork, Left, Right };
struct PairToken {
  PairTokenKind Kind;
  // Sync uses equal call items; one-sided tokens use only their named item.
  PairItem Left;
  PairItem Right;
};
struct PairNamespaceResult;
class PairEncodingNamespace {
public:
  const automata::AlphabetNamespace &identity() const { return Identity; }
  const std::shared_ptr<const RawCallSymbolNamespace> &rawNamespace() const { return Raw; }
  const llvm::Instruction *leftReference() const { return R; }
  const llvm::Instruction *rightReference() const { return W; }
  automata::NFAStateID leftBefore() const { return BeforeR; }
  automata::NFAStateID rightBefore() const { return BeforeW; }
  const std::vector<PairToken> &tokens() const { return Tokens; }
  llvm::Optional<PairSymbolID> sync(automata::SymbolID C) const;
  llvm::Optional<PairSymbolID> fork(PairItem L, PairItem R) const;
  llvm::Optional<PairSymbolID> left(PairItem I) const;
  llvm::Optional<PairSymbolID> right(PairItem I) const;
private:
  friend PairNamespaceResult MakePairEncodingNamespace(
      std::shared_ptr<const RawCallSymbolNamespace>, const llvm::Instruction &,
      const llvm::Instruction &, const std::string &);
  PairEncodingNamespace(std::shared_ptr<const RawCallSymbolNamespace> Raw,
      const llvm::Instruction &R, const llvm::Instruction &W,
      automata::NFAStateID BeforeR, automata::NFAStateID BeforeW, const std::string &Label);
  llvm::Optional<PairSymbolID> find(PairToken T) const;
  automata::AlphabetNamespace Identity;
  std::shared_ptr<const RawCallSymbolNamespace> Raw;
  const llvm::Instruction *R;
  const llvm::Instruction *W;
  automata::NFAStateID BeforeR, BeforeW;
  std::vector<PairToken> Tokens;
};
struct PairNamespaceResult {
  RawHistoryStatus Status = RawHistoryStatus::InvalidInput;
  std::vector<std::string> Reasons;
  std::shared_ptr<const PairEncodingNamespace> Namespace;
};
PairNamespaceResult MakePairEncodingNamespace(
    std::shared_ptr<const RawCallSymbolNamespace> Calls,
    const llvm::Instruction &R, const llvm::Instruction &W, const std::string &Label);

struct PairWord {
  std::shared_ptr<const PairEncodingNamespace> Namespace;
  std::vector<PairSymbolID> Symbols;
};
enum class PairWordStatus { Success, InvalidInput, MalformedWord };
struct DecodedHistoryPair {
  RawHistoryWord Left;
  RawHistoryWord Right;
};
struct PairDecodeResult {
  PairWordStatus Status = PairWordStatus::InvalidInput;
  std::string Reason;
  std::unique_ptr<DecodedHistoryPair> Histories;
};
struct PairEncodeResult {
  PairWordStatus Status = PairWordStatus::InvalidInput;
  std::string Reason;
  std::unique_ptr<PairWord> Word;
};
// Grammar/domain decoding only: no order, reachability, or return assertion.
PairDecodeResult DecodePairWord(const PairWord &Word);
// Null schedule serializes all remaining left items, then all right items.
// An explicit schedule must consume exactly the residual items, including ends.
PairEncodeResult EncodeHistoryPair(std::shared_ptr<const PairEncodingNamespace> NS,
    const RawHistoryWord &Left, const RawHistoryWord &Right,
    const std::vector<PairSide> *SuffixSchedule = nullptr);

} // namespace hello_module
#endif
