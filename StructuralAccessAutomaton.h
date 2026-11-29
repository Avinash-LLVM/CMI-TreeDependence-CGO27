#ifndef HELLO_MODULE_STRUCTURAL_ACCESS_AUTOMATON_H
#define HELLO_MODULE_STRUCTURAL_ACCESS_AUTOMATON_H

#include "AccessAutomaton.h"
#include "RecursivePointerArguments.h"

namespace llvm { class StructType; }

namespace hello_module {

// Immutable schema/AS/field-to-symbol interpretation shared by configurations.
// Fresh factories have distinct namespaces; share the returned object explicitly.
class CanonicalTreeSymbols {
public:
  static std::shared_ptr<const CanonicalTreeSymbols> create(
      llvm::StructType *Schema, unsigned AddressSpace,
      const std::vector<unsigned> &ChildFields, const std::string &Label);
  llvm::StructType *schema() const { return Schema; }
  unsigned addressSpace() const { return AddressSpace; }
  const std::map<unsigned, automata::SymbolID> &fields() const { return Fields; }
  const automata::AlphabetNamespace &nameSpace() const { return Namespace; }
private:
  CanonicalTreeSymbols(llvm::StructType *Schema, unsigned AddressSpace,
                       const std::vector<unsigned> &Fields, const std::string &Label);
  llvm::StructType *Schema;
  unsigned AddressSpace;
  std::map<unsigned, automata::SymbolID> Fields;
  automata::AlphabetNamespace Namespace;
};

struct TreeInputAssumptions {
  bool ProperTreeNoCyclesOrSharing = false;
  bool ChildLinksUnchangedDuringTraversal = false;
  bool NodeObjectsDisjoint = false;
};

struct TreeModelConfig {
  llvm::StructType *NodeSchema = nullptr;
  unsigned NodeAddressSpace = 0;
  std::map<const llvm::Function *, const llvm::Argument *> NodeFormals;
  std::vector<unsigned> ChildFields;
  std::shared_ptr<const CanonicalTreeSymbols> Symbols;
  TreeInputAssumptions DeclaredAssumptions;
};

enum class StructuralAccessStatus {
  SupportedUnderTreeContract, Unknown, Unsupported, InvalidInput,
  InvalidConfiguration, ContractConflict
};

struct ChildFieldLayout {
  unsigned Index;
  std::uint64_t Offset;
  std::uint64_t Bytes;
  automata::SymbolID Symbol;
};

struct StructuralCallMapping {
  automata::SymbolID SourceSymbol;
  llvm::Optional<automata::SymbolID> StructuralSymbol; // None = forwarding epsilon.
  RecursivePointerCall Provenance; // Keeps original call, load, binding, attributes.
  unsigned SelectedFormalIndex;
};

struct StructuralInvocationEntry {
  InvocationEntry Source;
  automata::DFAStateID StructuralInitial;
};

struct StructuralReferenceInterval {
  const llvm::Instruction *Reference = nullptr;
  automata::NFAStateID BeforeReference = automata::NFAStateID(0); // Original control NFA.
  MemoryAccessDescription Address;
  std::uint64_t NodeBytes = 0;
};

struct StructuralAccessGraph {
  TreeModelConfig Config; // Declared assumptions, never claimed as proved.
  std::vector<ChildFieldLayout> Fields;
  std::vector<StructuralCallMapping> Mappings;
  automata::DFA SourceAccessDFA;
  std::vector<ControlPoint> SourceControlPoints;
  std::vector<ControlEntry> Entries;
  std::vector<StructuralInvocationEntry> Invocations;
  automata::NFA RelabeledNFA;
  automata::DFA DFA;
  // Structural DFA Members -> relabeled NFA ID -> source access DFA ID ->
  // original control NFA Members -> SourceControlPoints. Do not flatten this.
  std::vector<automata::DFAStateID> SourceStateForNFA;
  StructuralReferenceInterval Terminal;
};

struct StructuralAccessResult {
  StructuralAccessStatus Status = StructuralAccessStatus::InvalidInput;
  std::vector<std::string> Reasons;
  std::unique_ptr<StructuralAccessGraph> Graph;
};

// Standalone only. Inputs/provenance must describe the same unchanged module.
// No partial graph on failure. Root relationships/multiplicity/order unresolved.
StructuralAccessResult BuildStructuralAccessAutomaton(
    const AccessAutomaton &Access, const RecursiveControlAutomaton &Control,
    const std::vector<RecursivePointerCall> &PointerCalls,
    const TreeModelConfig &Config, const llvm::DataLayout &DL);

} // namespace hello_module

#endif // HELLO_MODULE_STRUCTURAL_ACCESS_AUTOMATON_H
