#ifndef HELLO_MODULE_TREE_DEPENDENCE_INTEGRATION_H
#define HELLO_MODULE_TREE_DEPENDENCE_INTEGRATION_H
#include "ConditionalHazards.h"
namespace llvm { class Module; }
namespace hello_module {
// Checks the opt-in flag internally. All new preparation/results are invocation
// locals; the supplied module-pass analyses remain read-only and are reused.
void RunConfiguredTreeAnalysis(llvm::Module &, const InstructionIdentifiers &,
    const RecursiveSCCs &, const std::vector<RecursiveControlAutomaton> &,
    const std::vector<std::vector<AccessAutomaton>> &,
    const std::vector<std::vector<RecursivePointerCall>> &);
} // namespace hello_module
#endif
