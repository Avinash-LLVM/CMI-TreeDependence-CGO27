#ifndef HELLO_MODULE_DEPENDENCE_VALIDATION_H
#define HELLO_MODULE_DEPENDENCE_VALIDATION_H

#include "DependenceAutomaton.h"

namespace hello_module {
namespace detail {

// Internal provenance/canonical-construction validation. This performs no pair
// selection and does not interpret successful emptiness as independence.
DependenceAutomatonStatus ValidateDependenceSources(
    const ControlCompatibilityAutomaton &H,
    const LiftedCommonLocationResult &Lift,
    std::vector<std::string> &Reasons);

} // namespace detail
} // namespace hello_module

#endif
