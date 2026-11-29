#include "DFAIntersection.h"

#include <algorithm>
#include <iterator>

namespace hello_module {
namespace automata {

AlphabetNamespace AlphabetNamespace::create(const std::string &Label) {
  return AlphabetNamespace(std::make_shared<const std::string>(Label));
}

bool AlphabetNamespace::compatible(const AlphabetNamespace &Other) const {
  return Identity && Identity == Other.Identity;
}

DFAOperand DFAOperand::fromDFA(const DFA &Graph, const AlphabetNamespace &Namespace) {
  if (!Namespace.valid())
    return invalid("alphabet namespace token is missing");
  DFAOperand Result;
  Result.Status = DFAOperandStatus::Valid;
  Result.Graph = &Graph;
  Result.Namespace = std::make_shared<const AlphabetNamespace>(Namespace);
  return Result;
}

DFAOperand DFAOperand::unsupported(const std::string &Reason) {
  DFAOperand Result;
  Result.Status = DFAOperandStatus::Unsupported;
  Result.Reason = Reason;
  return Result;
}

DFAOperand DFAOperand::invalid(const std::string &Reason) {
  DFAOperand Result;
  Result.Reason = Reason;
  return Result;
}

bool ProductDFA::accepts(const Word &Input) const {
  auto State = initialState();
  for (auto Symbol : Input) {
    const auto &Edges = States[State.Value].Transitions;
    auto Edge = Edges.find(Symbol);
    if (Edge == Edges.end())
      return false;
    State = Edge->second;
  }
  return Accepting.count(State) != 0;
}

namespace {
std::string invalidDFA(const DFA &Graph, const std::string &Entry) {
  if (!Graph.entries().count(Entry))
    return "selected named entry does not exist: " + Entry;
  for (const auto &Initial : Graph.entries())
    if (Initial.second.Value >= Graph.states().size())
      return "entry has an invalid state ID";
  for (auto Accept : Graph.acceptingStates())
    if (Accept.Value >= Graph.states().size())
      return "accepting set has an invalid state ID";
  for (const auto &State : Graph.states())
    for (const auto &Edge : State.Transitions)
      if (!Graph.symbols().count(Edge.first) || Edge.second.Value >= Graph.states().size())
        return "transition has an invalid symbol or target state";
  return "";
}
} // namespace

DFAIntersectionResult intersectDFA(const DFAOperand &Left, const std::string &LeftEntry,
                                   const DFAOperand &Right, const std::string &RightEntry) {
  DFAIntersectionResult Result;
  if (Left.status() != DFAOperandStatus::Valid || Right.status() != DFAOperandStatus::Valid) {
    Result.Status = Left.status() == DFAOperandStatus::Unsupported ||
                            Right.status() == DFAOperandStatus::Unsupported
                        ? DFAIntersectionStatus::Unsupported : DFAIntersectionStatus::InvalidInput;
    if (Left.status() != DFAOperandStatus::Valid)
      Result.Reasons.push_back("left: " + Left.reason());
    if (Right.status() != DFAOperandStatus::Valid)
      Result.Reasons.push_back("right: " + Right.reason());
    return Result;
  }
  if (!Left.graph() || !Right.graph() || !Left.alphabetNamespace() ||
      !Right.alphabetNamespace() || !Left.alphabetNamespace()->valid() ||
      !Right.alphabetNamespace()->valid()) {
    Result.Reasons.push_back("valid operand is missing its graph or namespace");
    return Result;
  }
  if (!Left.alphabetNamespace()->compatible(*Right.alphabetNamespace())) {
    Result.Status = DFAIntersectionStatus::IncompatibleAlphabet;
    Result.Reasons.push_back("alphabet namespaces differ (equal integer IDs are insufficient)");
    return Result;
  }
  const auto &L = *Left.graph();
  const auto &R = *Right.graph();
  auto LeftError = invalidDFA(L, LeftEntry);
  auto RightError = invalidDFA(R, RightEntry);
  if (!LeftError.empty() || !RightError.empty()) {
    if (!LeftError.empty())
      Result.Reasons.push_back("left: " + LeftError);
    if (!RightError.empty())
      Result.Reasons.push_back("right: " + RightError);
    return Result;
  }
  auto LI = L.entries().at(LeftEntry);
  auto RI = R.entries().at(RightEntry);
  std::unique_ptr<ProductDFA> Graph(new ProductDFA(*Left.alphabetNamespace(),
      {LeftEntry, RightEntry, LI, RI}));
  std::set_intersection(L.symbols().begin(), L.symbols().end(),
                        R.symbols().begin(), R.symbols().end(),
                        std::inserter(Graph->Symbols, Graph->Symbols.end()));
  std::map<std::pair<DFAStateID, DFAStateID>, ProductStateID> Interned;
  auto Intern = [&](DFAStateID LS, DFAStateID RS) {
    auto Pair = std::make_pair(LS, RS);
    auto Existing = Interned.find(Pair);
    if (Existing != Interned.end())
      return Existing->second;
    ProductStateID New(Graph->States.size());
    Interned.emplace(Pair, New);
    Graph->States.push_back({LS, RS, {}});
    if (L.acceptingStates().count(LS) && R.acceptingStates().count(RS))
      Graph->Accepting.insert(New);
    return New;
  };
  Intern(LI, RI);
  // Stable breadth-first state numbering, ascending matching symbol IDs.
  for (std::size_t Index = 0; Index < Graph->States.size(); ++Index) {
    auto LS = Graph->States[Index].Left;
    auto RS = Graph->States[Index].Right;
    for (const auto &Edge : L.states()[LS.Value].Transitions) {
      auto Match = R.states()[RS.Value].Transitions.find(Edge.first);
      if (Match == R.states()[RS.Value].Transitions.end())
        continue;
      auto Target = Intern(Edge.second, Match->second);
      Graph->States[Index].Transitions.emplace(Edge.first, Target);
    }
  }
  Result.Status = DFAIntersectionStatus::Success;
  Result.Graph = std::move(Graph);
  return Result;
}

} // namespace automata
} // namespace hello_module
