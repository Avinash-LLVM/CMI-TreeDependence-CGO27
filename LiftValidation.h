#ifndef HELLO_MODULE_LIFT_VALIDATION_H
#define HELLO_MODULE_LIFT_VALIDATION_H

#include "LiftedCommonLocationAutomaton.h"

namespace hello_module {
namespace detail {
// Internal checked source binding preparation; does not apply spatial/order
// transitions. Shared-mapping restriction is checked by the lift constructor.
struct CheckedLiftSources {
  LiftStatus Status = LiftStatus::InvalidInput;
  std::vector<std::string> Reasons;
  std::unique_ptr<RawHistoryGraph> Left;
  std::unique_ptr<RawHistoryGraph> Right;
};
CheckedLiftSources ValidateLiftSources(const CommonLocationAutomaton &K,
    const RawHistoryResult &LeftPrefix, const RawHistoryResult &RightPrefix,
    std::shared_ptr<const PairEncodingNamespace> Encoding);
} // namespace detail
} // namespace hello_module
#endif
