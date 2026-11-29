#ifndef HELLO_MODULE_DFA_INTERSECTION_H
#define HELLO_MODULE_DFA_INTERSECTION_H

#include "FiniteAutomaton.h"

#include <memory>
#include <utility>

namespace hello_module {
namespace automata {

// Identity token for the caller's symbol-ID interpretation. Sharing a copy is
// an explicit promise that equal IDs mean equal symbols. Equal labels alone
// do not imply compatibility. Tokens do not establish LLVM/memory semantics.
class AlphabetNamespace {
public:
  static AlphabetNamespace create(const std::string &Label);
  bool valid() const { return static_cast<bool>(Identity); }
  bool compatible(const AlphabetNamespace &Other) const;
  const std::string &label() const {
    static const std::string Missing = "<missing>";
    return Identity ? *Identity : Missing;
  }

private:
  explicit AlphabetNamespace(std::shared_ptr<const std::string> Identity)
      : Identity(std::move(Identity)) {}
  std::shared_ptr<const std::string> Identity;
};

enum class DFAOperandStatus { Valid, Unsupported, InvalidInput };

class DFAOperand {
public:
  static DFAOperand fromDFA(const DFA &Graph, const AlphabetNamespace &Namespace);
  static DFAOperand unsupported(const std::string &Reason);
  static DFAOperand invalid(const std::string &Reason);
  DFAOperandStatus status() const { return Status; }
  const std::string &reason() const { return Reason; }
  const DFA *graph() const { return Graph; }
  const AlphabetNamespace *alphabetNamespace() const { return Namespace.get(); }

private:
  DFAOperand() = default;
  DFAOperandStatus Status = DFAOperandStatus::InvalidInput;
  const DFA *Graph = nullptr; // Non-owning: must outlive the intersection call.
  std::shared_ptr<const AlphabetNamespace> Namespace;
  std::string Reason;
};

struct ProductStateTag;
using ProductStateID = ID<ProductStateTag>;

struct SelectedEntryPair {
  std::string LeftName;
  std::string RightName;
  DFAStateID LeftInitial;
  DFAStateID RightInitial;
};

enum class DFAIntersectionStatus {
  Success, Unsupported, InvalidInput, IncompatibleAlphabet
};
struct DFAIntersectionResult;

class ProductDFA {
public:
  struct State {
    DFAStateID Left;
    DFAStateID Right;
    std::map<SymbolID, ProductStateID> Transitions;
    // No merged original NFA membership: operands have separate ID spaces.
  };
  const std::vector<State> &states() const { return States; }
  const std::set<SymbolID> &symbols() const { return Symbols; }
  const std::set<ProductStateID> &acceptingStates() const { return Accepting; }
  const SelectedEntryPair &selectedEntries() const { return Entries; }
  const AlphabetNamespace &alphabetNamespace() const { return Namespace; }
  ProductStateID initialState() const { return ProductStateID(0); }
  bool accepts(const Word &Input) const;

private:
  friend DFAIntersectionResult intersectDFA(const DFAOperand &, const std::string &,
                                           const DFAOperand &, const std::string &);
  ProductDFA(const AlphabetNamespace &Namespace, SelectedEntryPair Entries)
      : Entries(std::move(Entries)), Namespace(Namespace) {}
  std::vector<State> States;
  std::set<SymbolID> Symbols;
  std::set<ProductStateID> Accepting;
  SelectedEntryPair Entries;
  AlphabetNamespace Namespace;
};

struct DFAIntersectionResult {
  DFAIntersectionStatus Status = DFAIntersectionStatus::InvalidInput;
  std::vector<std::string> Reasons;
  std::unique_ptr<ProductDFA> Graph; // Only Success has a graph, even if empty-language.
};

// Reachable synchronous product for exactly these two named entries. No
// minimization, memory-equality interpretation, or dependence inference.
DFAIntersectionResult intersectDFA(const DFAOperand &Left, const std::string &LeftEntry,
                                   const DFAOperand &Right, const std::string &RightEntry);

} // namespace automata
} // namespace hello_module

#endif // HELLO_MODULE_DFA_INTERSECTION_H
