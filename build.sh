#!/usr/bin/env bash
set -euo pipefail

pass_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
repo_root=$(cd -- "$pass_dir/../.." && pwd)
llvm_config="$repo_root/build/bin/llvm-config"
compiler=/usr/bin/g++-11

if [[ $("$llvm_config" --version) != 10.0.1 ]]; then
  echo "Expected the existing LLVM 10.0.1 build." >&2
  exit 1
fi

# Split llvm-config's flags into compiler arguments without evaluating shell code.
read -r -a llvm_flags <<< "$("$llvm_config" --cxxflags)"
"$compiler" "${llvm_flags[@]}" -fPIC -shared \
  "$pass_dir/HelloModule.cpp" "$pass_dir/FiniteAutomaton.cpp" \
  "$pass_dir/NormalReturnSummary.cpp" \
  "$pass_dir/RecursiveControlAutomaton.cpp" \
  "$pass_dir/AccessAutomaton.cpp" \
  "$pass_dir/DFAIntersection.cpp" \
  "$pass_dir/MemoryAccessDescription.cpp" \
  "$pass_dir/RecursivePointerArguments.cpp" \
  "$pass_dir/StructuralAccessAutomaton.cpp" \
  "$pass_dir/CommonLocationAutomaton.cpp" \
  "$pass_dir/LocalSequencing.cpp" \
  "$pass_dir/RawHistoryValidator.cpp" \
  "$pass_dir/PairHistoryEncoding.cpp" \
  "$pass_dir/ControlCompatibilityAutomaton.cpp" \
  "$pass_dir/LiftValidation.cpp" \
  "$pass_dir/LiftedCommonLocationAutomaton.cpp" \
  "$pass_dir/DependenceValidation.cpp" \
  "$pass_dir/DependenceAutomaton.cpp" \
  "$pass_dir/DependenceCheck.cpp" \
  "$pass_dir/ConditionalHazards.cpp" \
  "$pass_dir/TreeDependenceIntegration.cpp" \
  -o "$pass_dir/HelloModule.so"
