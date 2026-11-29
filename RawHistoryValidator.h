#ifndef HELLO_MODULE_RAW_HISTORY_VALIDATOR_H
#define HELLO_MODULE_RAW_HISTORY_VALIDATOR_H

#include "AccessAutomaton.h"
#include "LocalSequencing.h"

namespace hello_module {

enum class RawHistoryStatus {
  SupportedAbstractModel, Unknown, Unsupported, InvalidInput, IncompatibleNamespace
};
enum class RawHistoryMode { Prefix, Returning };
struct RawCallNamespaceResult;

// Binds original symbol IDs to an immutable original-control snapshot. Share
// this object between validators/words; equal labels or integers do not suffice.
class RawCallSymbolNamespace {
public:
  const automata::AlphabetNamespace &identity() const { return Identity; }
  const AncestryGraph &source() const { return Source; }
private:
  friend RawCallNamespaceResult MakeRawCallSymbolNamespace(
      const RecursiveControlAutomaton &, const std::string &);
  RawCallSymbolNamespace(const AncestryGraph &Source, const std::string &Label)
      : Identity(automata::AlphabetNamespace::create(Label)), Source(Source) {}
  automata::AlphabetNamespace Identity;
  AncestryGraph Source;
};
struct RawCallNamespaceResult {
  RawHistoryStatus Status = RawHistoryStatus::InvalidInput;
  std::vector<std::string> Reasons;
  std::shared_ptr<const RawCallSymbolNamespace> Namespace;
};
RawCallNamespaceResult MakeRawCallSymbolNamespace(
    const RecursiveControlAutomaton &Control, const std::string &Label);

// A tagged alphabet, not a numeric union. End(X) retains exact instruction
// identity; it cannot collide with any call ID. Forwarding remains a Call token.
class RawHistoryToken {
public:
  enum class Kind { Call, Endpoint };
  static RawHistoryToken call(std::shared_ptr<const RawCallSymbolNamespace> NS,
                               automata::SymbolID Symbol);
  static RawHistoryToken end(const llvm::Instruction &X);
  Kind kind() const { return Tag; }
  const std::shared_ptr<const RawCallSymbolNamespace> &nameSpace() const { return Namespace; }
  automata::SymbolID callSymbol() const { return Symbol; }
  const llvm::Instruction *endpoint() const { return Endpoint; }
private:
  explicit RawHistoryToken(Kind Tag) : Tag(Tag) {}
  Kind Tag;
  std::shared_ptr<const RawCallSymbolNamespace> Namespace;
  automata::SymbolID Symbol = automata::SymbolID(0);
  const llvm::Instruction *Endpoint = nullptr;
};
using RawHistoryWord = std::vector<RawHistoryToken>;
struct RawHistoryStateTag;
using RawHistoryStateID = automata::ID<RawHistoryStateTag>;
struct RawHistoryCallEdge {
  RawHistoryStateID Target;
  const llvm::CallBase *Call;
  automata::SymbolID OriginalSymbol;
  std::vector<LocalEdgeID> LocalWitness; // Caller-local prerequisite only.
};
struct RawHistoryEndEdge {
  RawHistoryStateID Target;
  std::vector<LocalEdgeID> LocalWitness;
};
struct RawHistoryState {
  const llvm::Function *Function;
  automata::DFAStateID SourceState;
  bool Ended;
  std::map<automata::SymbolID, RawHistoryCallEdge> Calls;
  llvm::Optional<RawHistoryEndEdge> End;
};
struct RawHistoryGraph {
  RawHistoryGraph(const LocalSequencingGraph &Local, const AncestryGraph &Control,
                  const AccessGraph &Access)
      : SourceLocal(Local), SourceControl(Control), SourceAccess(Access) {}
  RawHistoryMode Mode = RawHistoryMode::Prefix;
  std::string EntryName;
  const llvm::Function *EntryFunction = nullptr;
  const llvm::Instruction *Reference = nullptr;
  automata::NFAStateID BeforeReference = automata::NFAStateID(0);
  std::shared_ptr<const RawCallSymbolNamespace> Namespace;
  LocalSequencingGraph SourceLocal;
  AncestryGraph SourceControl;
  AccessGraph SourceAccess;
  std::vector<RawHistoryState> States;
  std::set<RawHistoryStateID> Accepting;
  RawHistoryStateID Initial = RawHistoryStateID(0);
  bool accepts(const RawHistoryWord &Word) const;
};
struct RawHistoryResult {
  RawHistoryStatus Status = RawHistoryStatus::InvalidInput;
  std::vector<std::string> Reasons;
  std::unique_ptr<const RawHistoryGraph> Graph;
};

// Standalone symbolic DFA over calls followed by exactly one End(X). No depth
// bound, execution enumeration, structural erasure, pair encoding, or H stage.
// Inputs must describe the same valid, unchanged module; LLVM objects outlive
// the result. Failed coverage/validation never exposes a partial graph.
RawHistoryResult BuildRawHistoryValidator(
    RawHistoryMode Mode, const LocalSequencingResult &Local,
    const RecursiveControlAutomaton &Control, const AccessAutomaton &Access,
    const std::string &SelectedEntry, const llvm::Instruction &X,
    std::shared_ptr<const RawCallSymbolNamespace> Namespace);

// Validate a Prefix graph and retain its EXACT state IDs while restricting each
// state's outgoing edges to Returning rules. States unreachable from the outer
// Returning initial state are deliberately retained: an H fork may start a
// Returning suffix at that already-reached residual (function, source DFA state).
// This does not require the shared ancestors or the outer invocation to return.
// The input must be a complete original Prefix result; failure is graphless.
RawHistoryResult BuildReturningRawHistoryResiduals(const RawHistoryResult &Prefix);

} // namespace hello_module

#endif // HELLO_MODULE_RAW_HISTORY_VALIDATOR_H
