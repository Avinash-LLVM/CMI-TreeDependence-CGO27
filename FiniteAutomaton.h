#ifndef HELLO_MODULE_FINITE_AUTOMATON_H
#define HELLO_MODULE_FINITE_AUTOMATON_H

#include <cstddef>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace hello_module {
namespace automata {

// IDs are local to their owning automaton. Distinct tags prevent mixing state
// and symbol IDs, or original NFA and derived DFA state IDs.
template <typename Tag> struct ID {
  std::size_t Value;
  explicit ID(std::size_t Value) : Value(Value) {}
  bool operator==(ID Other) const { return Value == Other.Value; }
  bool operator!=(ID Other) const { return !(*this == Other); }
  bool operator<(ID Other) const { return Value < Other.Value; }
};
struct NFAStateTag;
struct DFAStateTag;
struct SymbolTag;
using NFAStateID = ID<NFAStateTag>;
using DFAStateID = ID<DFAStateTag>;
using SymbolID = ID<SymbolTag>;
using NFAStateSet = std::set<NFAStateID>;
using Word = std::vector<SymbolID>;

class NFA {
public:
  struct State {
    NFAStateSet Epsilon;
    std::map<SymbolID, NFAStateSet> Transitions;
  };

  NFAStateID addState();
  SymbolID addSymbol();
  // Register a stable caller-supplied symbol identity (including sparse IDs).
  bool addSymbol(SymbolID Symbol);
  void addEpsilon(NFAStateID From, NFAStateID To);
  void addTransition(NFAStateID From, SymbolID Symbol, NFAStateID To);
  void setAccepting(NFAStateID State, bool Accepting = true);
  // Duplicate names are rejected (false) without changing the original entry.
  bool addEntry(const std::string &Name, NFAStateID State);
  NFAStateSet epsilonClosure(const NFAStateSet &Seeds) const;

  const std::vector<State> &states() const { return States; }
  const std::set<SymbolID> &symbols() const { return Symbols; }
  const NFAStateSet &acceptingStates() const { return Accepting; }
  const std::map<std::string, NFAStateID> &entries() const { return Entries; }

private:
  // Builder arguments must belong to this NFA. Assertions check numeric bounds;
  // IDs from different instances with matching numeric values are not detected.
  void checkState(NFAStateID State) const;
  std::vector<State> States;
  std::set<SymbolID> Symbols;
  NFAStateSet Accepting;
  std::map<std::string, NFAStateID> Entries;
};

class DFA {
public:
  struct State {
    NFAStateSet Members;
    std::map<SymbolID, DFAStateID> Transitions;
  };

  const std::vector<State> &states() const { return States; }
  const std::set<SymbolID> &symbols() const { return Symbols; }
  const std::set<DFAStateID> &acceptingStates() const { return Accepting; }
  const std::map<std::string, DFAStateID> &entries() const { return Entries; }
  // An absent entry or missing transition rejects, including unknown symbols.
  bool accepts(const std::string &Entry, const Word &Input) const;
  // Copy this DFA, replacing only its accepting set; state numbering, entries,
  // transitions, symbols, and complete NFA membership are unchanged.
  DFA withAcceptingStates(const std::set<DFAStateID> &States) const;

private:
  friend DFA determinize(const NFA &Input);
  std::vector<State> States;
  std::set<SymbolID> Symbols;
  std::set<DFAStateID> Accepting;
  std::map<std::string, DFAStateID> Entries;
};

// Reachable subset construction, without minimization or an explicit sink.
// Initial subsets are interned by lexical entry name, then explored breadth
// first in ascending symbol-ID order. All original NFA members are retained.
// These operations preserve the input language; they have no LLVM semantics.
DFA determinize(const NFA &Input);

} // namespace automata
} // namespace hello_module

#endif // HELLO_MODULE_FINITE_AUTOMATON_H
