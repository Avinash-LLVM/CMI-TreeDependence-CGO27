#include "FiniteAutomaton.h"

#include <cassert>

namespace hello_module {
namespace automata {

void NFA::checkState(NFAStateID State) const {
  assert(State.Value < States.size() && "Invalid NFA state ID");
}

NFAStateID NFA::addState() {
  NFAStateID Result(States.size());
  States.emplace_back();
  return Result;
}

SymbolID NFA::addSymbol() {
  std::size_t Candidate = 0;
  while (Symbols.count(SymbolID(Candidate)))
    ++Candidate;
  SymbolID Result(Candidate);
  Symbols.insert(Result);
  return Result;
}

bool NFA::addSymbol(SymbolID Symbol) { return Symbols.insert(Symbol).second; }

void NFA::addEpsilon(NFAStateID From, NFAStateID To) {
  checkState(From);
  checkState(To);
  States[From.Value].Epsilon.insert(To);
}

void NFA::addTransition(NFAStateID From, SymbolID Symbol, NFAStateID To) {
  checkState(From);
  checkState(To);
  assert(Symbols.count(Symbol) && "Invalid symbol ID");
  States[From.Value].Transitions[Symbol].insert(To);
}

void NFA::setAccepting(NFAStateID State, bool IsAccepting) {
  checkState(State);
  if (IsAccepting)
    Accepting.insert(State);
  else
    Accepting.erase(State);
}

bool NFA::addEntry(const std::string &Name, NFAStateID State) {
  checkState(State);
  return Entries.emplace(Name, State).second;
}

NFAStateSet NFA::epsilonClosure(const NFAStateSet &Seeds) const {
  NFAStateSet Closure = Seeds;
  NFAStateSet Pending = Seeds;
  for (auto State : Seeds)
    checkState(State);
  while (!Pending.empty()) {
    auto State = *Pending.begin();
    Pending.erase(Pending.begin());
    for (auto Target : States[State.Value].Epsilon)
      if (Closure.insert(Target).second)
        Pending.insert(Target);
  }
  return Closure;
}

bool DFA::accepts(const std::string &Entry, const Word &Input) const {
  auto Initial = Entries.find(Entry);
  if (Initial == Entries.end())
    return false;
  auto Current = Initial->second;
  for (auto Symbol : Input) {
    const auto &Edges = States[Current.Value].Transitions;
    auto Edge = Edges.find(Symbol);
    if (Edge == Edges.end())
      return false;
    Current = Edge->second;
  }
  return Accepting.count(Current) != 0;
}

DFA DFA::withAcceptingStates(const std::set<DFAStateID> &States) const {
  for (auto State : States)
    assert(State.Value < this->States.size() && "Invalid DFA accepting state");
  DFA Result = *this;
  Result.Accepting = States;
  return Result;
}

DFA determinize(const NFA &Input) {
  DFA Result;
  Result.Symbols = Input.symbols();
  std::map<NFAStateSet, DFAStateID> Interned;
  auto Intern = [&](const NFAStateSet &Members) {
    auto Existing = Interned.find(Members);
    if (Existing != Interned.end())
      return Existing->second;
    DFAStateID NewID(Result.States.size());
    Interned.emplace(Members, NewID);
    Result.States.push_back({Members, {}});
    for (auto Member : Members)
      if (Input.acceptingStates().count(Member)) {
        Result.Accepting.insert(NewID);
        break;
      }
    return NewID;
  };

  for (const auto &Entry : Input.entries())
    Result.Entries.emplace(
        Entry.first, Intern(Input.epsilonClosure({Entry.second})));

  // New subsets append to States, giving a stable breadth-first worklist.
  for (std::size_t Index = 0; Index < Result.States.size(); ++Index) {
    for (auto Symbol : Input.symbols()) {
      NFAStateSet Targets;
      for (auto Member : Result.States[Index].Members) {
        const auto &Edges = Input.states()[Member.Value].Transitions;
        auto Edge = Edges.find(Symbol);
        if (Edge != Edges.end())
          Targets.insert(Edge->second.begin(), Edge->second.end());
      }
      if (Targets.empty())
        continue; // Missing transition rejects; no empty sink is materialized.
      auto Target = Intern(Input.epsilonClosure(Targets));
      // Intern may reallocate States: do not keep references across that call.
      Result.States[Index].Transitions.emplace(Symbol, Target);
    }
  }
  return Result;
}

} // namespace automata
} // namespace hello_module
