# HelloModule (LLVM 10.0.1)

This legacy `llvm::ModulePass` registers as `hello-module` and prints
`Hello World` once per module to stderr. It returns false and preserves all
analyses. The test module defines two functions.

## Opt-in configured invocation analysis

Without `-hello-module-analyze`, the default output remains exactly
`Hello World\n`. With analysis enabled, the pass composes the existing free
helpers and conditional reporter for ONE arbitrary but fixed invocation of the
selected recursive entry. It still leaves IR unchanged, returns false and
preserves all analyses. Existing graph-dump flags remain separately opt-in.

Build the plugin using the existing LLVM 10.0.1 build:

```bash
bash custom-passes/HelloModule/build.sh
```

The demo must be promoted **outside** this pass. If the fixtures do not already
exist, first build the baseline C demo and then its separate mem2reg fixture:

```bash
bash custom-passes/HelloModule/tests/run_tree_demo.sh
bash custom-passes/HelloModule/tests/promote_tree_demo.sh
```

The promotion script uses `build/bin/opt -mem2reg -verify` on
`tests/build/tree_demo.bc`, writing `tests/build/tree_demo.promoted.bc`, then
llvm-dis and verification. It preserves the original O0 fixture. The pass does
not run mem2reg, O3, or any IR transformation. O0 pointer spills remain unsupported
where address decomposition reaches a load; they are never guessed away.

Exact commands from the repository root for the separately promoted fixture:

```bash
build/bin/opt -load custom-passes/HelloModule/HelloModule.so \
  -hello-module -hello-module-analyze \
  -hello-module-entry=tree_increment \
  -hello-module-node-type=struct.Node \
  -hello-module-node-formal=tree_increment:0 \
  -hello-module-child-fields=1,2 -hello-module-assume-stable-tree \
  -verify -S custom-passes/HelloModule/tests/build/tree_demo.promoted.bc \
  -o custom-passes/HelloModule/tests/build/tree_increment.analysis.ll

build/bin/opt -load custom-passes/HelloModule/HelloModule.so \
  -hello-module -hello-module-analyze \
  -hello-module-entry=tree_sum \
  -hello-module-node-type=struct.Node \
  -hello-module-node-formal=tree_sum:0 \
  -hello-module-child-fields=1,2 -hello-module-assume-stable-tree \
  -verify -S custom-passes/HelloModule/tests/build/tree_demo.promoted.bc \
  -o custom-passes/HelloModule/tests/build/tree_sum.analysis.ll
```

All configuration is explicit. `node-type` is the exact LLVM struct name without
`%`. `node-formal` is repeatable `function:zero-based-parameter-index`; provide
exactly one mapping for EVERY function in the entry's detected recursive SCC,
including mutual-recursion members. Extra/duplicate mappings, special passing
semantics, missing members, incompatible schema/address space, duplicate/nonpointer
child fields and unavailable fixed DataLayout are rejected. `child-fields` must
be a nonempty comma-separated list of node-pointer fields. Type names imply no
tree properties.

`-hello-module-assume-stable-tree` declares proper trees (no sharing/cycles),
stable child links throughout this analyzed invocation, and disjoint node
storage. These properties are not proved. Both roles use the selected entry's
node argument as the common root of this one invocation. Exactly one opaque
dynamic context, original-call namespace and canonical child namespace are
shared across all references and directions. Static incoming-site IDs do not
identify dynamic executions or establish cross-invocation order.

Stderr reports entry/SCC and conditions, coverage gaps, reference/pair/direction
counts, conditional pair/scope outcomes, potential RAW/WAR/WAW categories and
compact abstract certificate lengths. `requested` counts planned directions;
`processed` includes every success and explicit failure; `completed` counts only
CandidateFound/NoCandidate results. Shared failure reasons are printed once.
No complete graphs are dumped unless an existing graph diagnostic is also enabled.
Invalid configuration prints `scope Unknown configuration-invalid` and a reason;
it is an analysis diagnostic, not a fatal opt error. Check the reported outcome,
not just opt's exit status.

Promoted tree_increment requests four pairs/seven directions. In the focused
fixture the value load-before-store direction supplies a WAR candidate at the
root; the other pairs are conditional negatives. tree_sum has three references,
no write pairs and a checked ReadOnlyNoWrites result. These statements concern
only the selected conditional invocation model, not whole-module behavior,
concrete read-from relations, independence or traversal parallelizability.
Unsupported effects/control preserve coverage uncertainty, including with zero
pairs. Unresolved indirect calls, local CFG loops, special effects and existing
structural/address limitations are not broadened by integration.

```bash
python3 custom-passes/HelloModule/tests/check_tree_integration.py
```

The library APIs documented below remain available standalone; their semantics
are unchanged. They are now composed by the configured opt-in adapter. The old
bodyless private pass placeholders are not used.

Each module also receives analysis-side instruction IDs starting at zero in
function/basic-block/instruction order, including debug intrinsics. The map is
reset for each module and does not change the IR. To print IDs and instructions
to stderr, add `-hello-module-print-ids` to the `opt` invocation below. This
diagnostic is disabled by default.

After assigning IDs, the pass detects recursive SCCs using the required legacy
`CallGraphWrapperPass` analysis and LLVM's SCC iterator. It stores only defined
functions: components with multiple defined functions are recursive, and a
singleton is recursive only with a self-call edge. Internal disconnected
components are also visited. Stored results are cleared on each module.
Use `-hello-module-print-sccs` to print the component count and members to stderr;
this is disabled by default. Members and components are sorted by module function
order, independently of call-graph traversal or pointer order.

Unresolved indirect calls can hide recursion in this call graph. A function's
absence from the detected SCCs does not prove non-recursion or independence.

After SCC detection, incoming-site collection scans instructions in module order
and uses `CallBase::getCalledFunction()` to collect direct `call` and `invoke`
sites whose caller is outside the SCC and whose callee is a member. Each SCC
stores its own map keyed by call site, with caller, callee, and invocation ID
starting at zero. Collections are cleared per module. Diagnostics are optional:
add `-hello-module-print-invocations` to print sites ordered by invocation ID,
including their instruction IDs and caller/callee names. SCC numbers use the
same module ordering as `-hello-module-print-sccs`.

Invocation IDs identify **static call sites**, not dynamic executions. A call
inside a loop receives one ID even when executed repeatedly. An SCC with no
explicit outside caller stores an empty collection; it does not receive a
fabricated invocation, and emptiness does not imply independence. Externally
initiated calls and unresolved indirect calls are not represented. This stage
also does not resolve aliases or pointer-cast callees beyond LLVM 10's direct
callee query. Standalone conditional H/spatial/D relations are described below;
configured pair selection is available above; final classification remains unimplemented.

Run these commands from the llvm-10 repository root:

```bash
bash custom-passes/HelloModule/build.sh

./build/bin/opt \
  -load ./custom-passes/HelloModule/HelloModule.so \
  -hello-module -verify -S ./custom-passes/HelloModule/test.ll \
  -o ./custom-passes/HelloModule/output.ll \
  2> ./custom-passes/HelloModule/hello.stderr

printf 'Hello World\n' | cmp - ./custom-passes/HelloModule/hello.stderr
./build/bin/opt -verify -disable-output ./custom-passes/HelloModule/output.ll
```

Both checks must exit with status 0. The byte-for-byte stderr comparison checks
that there is exactly one greeting and no additional diagnostic output.

The build script works from any working directory. It uses the repository's
`build/bin/llvm-config --cxxflags` and `/usr/bin/g++-11`, matching the compiler
used for the existing LLVM build. Its compile command is:

```bash
/usr/bin/g++-11 $(./build/bin/llvm-config --cxxflags) -fPIC -shared \
  custom-passes/HelloModule/HelloModule.cpp \
  custom-passes/HelloModule/FiniteAutomaton.cpp \
  custom-passes/HelloModule/NormalReturnSummary.cpp \
  custom-passes/HelloModule/RecursiveControlAutomaton.cpp \
  custom-passes/HelloModule/AccessAutomaton.cpp \
  custom-passes/HelloModule/DFAIntersection.cpp \
  custom-passes/HelloModule/MemoryAccessDescription.cpp \
  custom-passes/HelloModule/RecursivePointerArguments.cpp \
  custom-passes/HelloModule/StructuralAccessAutomaton.cpp \
  custom-passes/HelloModule/CommonLocationAutomaton.cpp \
  custom-passes/HelloModule/LocalSequencing.cpp \
  custom-passes/HelloModule/RawHistoryValidator.cpp \
  custom-passes/HelloModule/PairHistoryEncoding.cpp \
  custom-passes/HelloModule/ControlCompatibilityAutomaton.cpp \
  custom-passes/HelloModule/LiftValidation.cpp \
  custom-passes/HelloModule/LiftedCommonLocationAutomaton.cpp \
  -o custom-passes/HelloModule/HelloModule.so
```

LLVM symbols resolve from the plugin-supporting `opt` executable; no LLVM static
libraries are linked into the plugin. No LLVM source changes, LLVM rebuild, or
installation is required. Generated files are `HelloModule.so`, `output.ll`,
and `hello.stderr` in this directory.

A reusable C fixture with two recursive tree traversals is documented in
[tests/README.md](tests/README.md). Run it with:

```bash
bash custom-passes/HelloModule/tests/run_tree_demo.sh
```

It tests the build/run pipeline, including exact output and LLVM verification;
it does not yet validate dependence classifications. The minimal IR smoke test
above remains available.

## Generic finite automata

[FiniteAutomaton.h](FiniteAutomaton.h) and
[FiniteAutomaton.cpp](FiniteAutomaton.cpp) provide standalone utilities in
`hello_module::automata`. The ancestry constructor now uses these generic
utilities. The utilities themselves do not interpret LLVM instructions or
establish program semantics.

`NFA` exposes `addState`, `addSymbol`, `addEpsilon`, `addTransition`,
`setAccepting`, `addEntry`, and `epsilonClosure`. `NFAStateID`, `DFAStateID`, and
`SymbolID` are distinct types. Epsilon is a separate edge kind, never a symbol.
IDs are local to an instance: callers must supply valid IDs from the correct
NFA. Assertions check numeric bounds, not cross-instance identity. Duplicate
edges are idempotent; duplicate entry names return false without replacement.

`determinize` starts from the epsilon closure of every named entry and constructs
only reachable subsets. Names are processed lexically, symbols by ascending ID,
and new subsets breadth first. All containers exposed for diagnostic traversal
have stable order for fixed state/symbol IDs, independent of edge and entry
insertion order. Source state/symbol numbering follows their creation order.

Each DFA state retains its complete original NFA member set. Its accepting-state
set contains exactly the subsets intersecting the NFA accepting set. Each entry
maps to its own initial subset; identical subsets are shared. No entries means
no reachable DFA states. Missing transitions reject without materializing a
sink; an empty accepting set represents an empty language even if states exist.
`DFA::accepts` also rejects absent entry names and unknown symbols. No
minimization is performed, and unreachable original states remain in the NFA
but do not acquire DFA states merely because they exist.

These utilities preserve the supplied finite-automaton language. They make no
claims about ancestry, chronological traces, memory equality, feasibility, or
execution order. Run their standalone
tests with:

```bash
bash custom-passes/HelloModule/tests/run_finite_automaton_tests.sh
```

## Abstract normal-return summaries

[NormalReturnSummary.h](NormalReturnSummary.h) and
[NormalReturnSummary.cpp](NormalReturnSummary.cpp) provide
`ComputeNormalReturnSummary(S)`. The pass calls it for each detected recursive
SCC and clears stored results for every module. Ancestry construction uses these
summaries afterward. Add `-hello-module-print-returns` to `opt` to print deterministic
SCC completeness, per-function facts, and unsupported-instruction reasons.
The flag is disabled by default.

The least fixed point starts with no `MayReturn` facts. A search follows local
instruction order and every actual branch/switch successor. It advances past an
intra-SCC call only after its callee has a fact. A reachable `ret` adds a fact;
rounds continue until no facts change. Call-site and callee `noreturn` attributes
block normal continuation; a function declared `noreturn` gets no return fact.
Ordinary `tail` hints do not change the model; `musttail` is unsupported.

The supported control subset is ordinary non-call, non-EH, non-terminating LLVM
instructions (including PHI, memory operations, and arithmetic), debug
intrinsics, `br`, `switch`, `ret`, `unreachable`, and ordinary direct intra-SCC
calls. A direct ordinary non-intrinsic `noreturn` call outside the SCC is also a
supported normal-control barrier. No effects or exceptional behavior of that
call are inferred. Predicate/value semantics, traps, and memory effects are not
solved; a positive fact is a possible return in this abstract model, not a
guarantee of termination or return for specific arguments.

Unsupported cases include ordinary calls outside the SCC without that noreturn
barrier; unresolved indirect, alias, cast, and inline-assembly callees;
non-debug intrinsics; `musttail`, `returns_twice`, and calls with operand bundles;
`invoke`/`callbr`; EH pads; and terminators other than the four supported kinds.
These instructions stop the local search path and emit reasons. Other supported
paths can still yield positive facts. All instructions in the SCC are scanned
for unsupported constructs, including unreachable blocks, so completeness is
intentionally conservative. Reasons are ordered by SCC function/block/instruction
order, rather than hash-container iteration.

`NormalReturnSummary` separates the positive `MayReturn` set from the SCC-wide
`ReturnSummaryCompleteness::{Complete, Unsupported}` status and its reasons.
`NoReturnFact` means no fact was established: when status is `Unsupported`, it
must never be read as proof that the function cannot return. Even `Complete`
describes only this control abstraction, not exact LLVM execution feasibility
or coverage of unresolved call-graph recursion. An unsupported SCC may still
have supported-path positive facts. No dependence classification follows.

Run focused tests after generating the tree demo:

```bash
python3 custom-passes/HelloModule/tests/check_normal_returns.py
```

## Implemented recursive ancestry automaton

[RecursiveControlAutomaton.h](RecursiveControlAutomaton.h) and its implementation
build an ancestry NFA after instruction IDs, SCCs, invocations, and return
summaries are available. Each instruction has a Before(I) state with function,
block, instruction pointer, and ID; each function has a non-accepting synthetic
exit. Instruction points are accepting endpoints. Supported local steps use
epsilon edges. Recursive descent consumes a call-site instruction ID. A
call-to-continuation epsilon edge requires a MayReturn callee and no
call-site/callee noreturn. Exits never connect back to callers.

Every function has a designated entry, even when there are no incoming sites.
Invocation records retain their target entry and initial DFA state. The DFA
retains full NFA membership and provenance, without minimization. Unsupported
SCCs return reasons and a null graph, never a usable incomplete graph.

Words mean potential outstanding call-site ancestry in a predicate-abstracted
control model. For tree examples, L/R name distinct call-site IDs; LR describes
a right child within a left-child activation, not completion of chronological
sibling calls. Symbols are not yet structural directions or addresses.
SupportedAbstractModel does not establish exact concrete feasibility, balanced
chronological execution, execution ordering, or dependence classifications.
See [CONTROL_AUTOMATON_DESIGN.md](CONTROL_AUTOMATON_DESIGN.md) for departures
from the papers and unresolved semantic questions.

Diagnostics are deterministic and disabled by default:

```bash
./build/bin/opt -load ./custom-passes/HelloModule/HelloModule.so \
  -hello-module -hello-module-print-control -verify -disable-output \
  custom-passes/HelloModule/tests/build/tree_demo.bc
```

Run focused tests after the tree demo:

```bash
bash custom-passes/HelloModule/tests/run_ancestry_tests.sh
python3 custom-passes/HelloModule/tests/check_ancestry_diagnostics.py
```

## Per-instruction ancestry access automata

[AccessAutomaton.h](AccessAutomaton.h) and its implementation define
`ConstructAccessAutomaton`'s reusable builder. Input is a control result and an
LLVM `LoadInst` or `StoreInst` in its recorded SCC provenance. Unsupported
control input propagates Unsupported with reasons and no graph. A wrong
instruction kind, outside/missing/inconsistent provenance, or supported input
without a graph yields InvalidInput with a message and no graph. Unsupported
propagation takes precedence over reference-kind validation.

For valid input, the access graph copies the control DFA, named entries, symbols,
transitions, invocation associations, complete original-state membership, and
endpoint provenance. Only DFA acceptance changes: a state accepts exactly when
its members contain Before(R). This uses the exact instruction, not its block.
No minimization is performed; control is unchanged. Entries remain present when
there are no incoming sites. A valid unreachable instruction yields a supported
graph with an empty reachability language, not an invalid or unsupported result.

The pass enumerates only loads/stores in supported SCCs in instruction-ID order
and constructs these results without selecting reference pairs. Default output
remains Hello World. Enable deterministic diagnostics with:

```bash
./build/bin/opt -load ./custom-passes/HelloModule/HelloModule.so \
  -hello-module -hello-module-print-access -verify -disable-output \
  custom-passes/HelloModule/tests/build/tree_demo.bc
```

The result recognizes potential call-site ancestry contexts reaching an
instruction. It does not recognize addresses, establish memory equality, or
report dependence/independence. Empty reachability is only absence of a path in
the supported abstract model. This stage handles LoadInst/StoreInst only;
memory intrinsics, atomic RMW/cmpxchg, call effects, and other LLVM memory effects
are not generally enumerated. Atomic/volatile loads and stores still have those
instruction kinds, but no concurrency/ordering semantics are analyzed. LLVM
provenance pointers are non-owning and assume the module remains unchanged.

After the tree demo, run:

```bash
bash custom-passes/HelloModule/tests/run_access_tests.sh
python3 custom-passes/HelloModule/tests/check_access_diagnostics.py
```

## Standalone synchronous DFA intersection

[DFAIntersection.h](DFAIntersection.h) and its implementation provide
`automata::intersectDFA(leftOperand, leftEntry, rightOperand, rightEntry)`.
This generic utility is compiled into the plugin but is not called from its
production pipeline. The standalone `ConstructKDFA` described below reuses it
after validating structural coordinates, terminal bytes, and a declared common
root. The generic product itself supplies no memory-equality semantics.

Operands explicitly bind a DFA to an `AlphabetNamespace` token. Create one with
`AlphabetNamespace::create(label)` and share copies only when matching integer
symbol IDs mean the same symbols. Different tokens are incompatible even if
their labels/alphabets match. Labels describe a token, not its identity. The
token is a caller interpretation contract; it cannot verify a false assertion
about symbol meanings. Access DFAs from the same control graph use the same
call-site IDs, so tests deliberately bind them to one fixture token. Unrelated
modules or ID assignments must not be assumed compatible.

`DFAOperand::fromDFA` is a non-owning view for valid DFAs.
`MakeAccessDFAOperand` checks access results: unsupported/invalid status and
reasons propagate without substituting empty DFAs. Missing graphs or selected
entries are invalid; mismatched tokens yield IncompatibleAlphabet. Only Success
has a product graph. A successful graph can have no accepting states, which is
a valid empty language rather than failed input.

The reachable product starts at the explicitly selected initial-state pair.
It follows a symbol only when both operands have that transition and accepts
exactly when both components accept, including initially. Product states retain
left/right DFA IDs separately, never merging their original NFA memberships.
Selected entry names and both source initial IDs are retained. Numbering is
breadth first in ascending symbol order. No minimization or operand mutation
occurs; missing transitions reject and pair interning handles cycles. The
product alphabet is the intersection of operand symbol sets, which may be
different subsets of the shared namespace.

Views must remain valid during construction. The product owns its transitions,
acceptance, and namespace token. Original operands must be retained for later
lookup of component provenance IDs. Tokens are process-local, not a serialization
format.

Equal ancestry words can access different fields or local objects. Different
call-site words can access the same subtree, for example when separate sites
receive the same pointer. Therefore neither empty nor nonempty ancestry
intersection alone establishes a memory-dependence result. The restricted
structural `ConstructKDFA` below adds declared SameRoot/tree semantics and byte
overlap; general root/alias mapping remains unresolved. No H, execution ordering,
candidate-pair selection, or classification is added.

After generating the tree fixture, run:

```bash
bash custom-passes/HelloModule/tests/run_dfa_intersection_tests.sh
```

## Symbolic memory-address descriptions

[MemoryAccessDescription.h](MemoryAccessDescription.h) defines
`DescribeMemoryAccess(instruction, moduleDataLayout)`. It accepts LoadInst and
StoreInst, retaining kind, the original pointer operand, address space, and
access bytes when known. Other instruction kinds yield InvalidInput.
A successful description is an actual LLVM base identity/category (pointer
argument, alloca, or GlobalVariable) plus a signed constant byte offset.
This is symbolic address decomposition, not concrete addressing or complete
object provenance. No descriptor comparisons or alias decisions are performed.

Same-address-space pointer bitcasts are peeled, including constant expressions.
Constant GEPs use LLVM 10 DataLayout's struct/stride and accumulateConstantOffset
APIs. Offsets remain signed APInt values at the target GEP-index width, including
widths greater than 64. Checked arithmetic rejects index truncation, individual
term/local/accumulated signed overflow, rather than silently adopting modular
offsets. Sizes use the loaded type or stored value type, not the address pointer
width. Missing/scalable/unsized layout information and conservatively bounded
large aggregate quantities yield Unknown. Empty DataLayout never falls back to
host sizes; nonempty layouts use the supplied LLVM DataLayout interpretation,
including its specified defaults, independently of the host ABI.

Loaded pointer bases, dynamic GEP indices, pointer PHIs/selects, inttoptr,
address-space casts, aliases, call-returned pointers, and other unsupported bases
remain Unknown with reasons. Describing a child-pointer slot does not resolve
the pointer subsequently loaded from that slot. Different pointer arguments may
alias. An alloca identifies a static allocation site whose instances belong to
separate dynamic activations. Bounds, allocation liveness/extent, integer-pointer
provenance, and recursive argument/path mapping are not inferred.

Optional deterministic diagnostics enumerate SCC loads/stores in instruction
order, independently of whether their control automaton is supported:

```bash
./build/bin/opt -load ./custom-passes/HelloModule/HelloModule.so \
  -hello-module -hello-module-print-memory -verify -disable-output \
  custom-passes/HelloModule/tests/build/tree_demo.bc
```

Create a separate promoted fixture and run checks after the baseline tree demo:

```bash
bash custom-passes/HelloModule/tests/promote_tree_demo.sh
bash custom-passes/HelloModule/tests/run_memory_description_tests.sh
python3 custom-passes/HelloModule/tests/check_memory_diagnostics.py
```

Promotion uses only LLVM 10 `opt -mem2reg -verify`, writing
`tests/build/tree_demo.promoted.bc` and `.ll`. Original O0 files and their tests
remain unchanged. Original tree_sum coverage is 8 described/3 Unknown; original
tree_increment is 5/4. Described O0 addresses are alloca spill/result slots;
node-field addresses remain Unknown at loaded node-pointer bases. Promoted
coverage is 3/0 and 4/0 respectively, all based on `%node` with field offsets
0 (4-byte value), 8 (8-byte left-pointer field), and 16 (8-byte right-pointer
field) for this target. These are slot addresses, not child-node identities.
These descriptions do not themselves compare locations. Standalone structural
and K helpers below add explicit configuration and root assumptions; production
pair enumeration, H, ordering, and dependence classification remain absent.

## Recursive pointer-parameter bindings

[RecursivePointerArguments.h](RecursivePointerArguments.h) defines
`DescribeRecursivePointerArguments(SCC, instructionIDs, DataLayout)`. It records
resolved intra-SCC calls in canonical instruction order, with call site/ID,
caller/callee, calling conventions, and one actual/formal binding for every fixed
pointer parameter. Formal indices include intervening scalar parameters; vararg
actuals are not fixed formals. Call/formal attributes are retained separately.
Unresolved indirect/alias/cast callees and calls outside the SCC are not covered.

Same-address-space pointer bitcasts are peeled without replacing the original
actual operand. A caller argument retains its exact identity, argument index,
and attributes. A pointer-valued load retains its own instruction/ID,
loaded-pointer address space, volatile/atomic flags, ordering/syncscope/alignment,
and the full DescribeMemoryAccess result for its source slot. That result carries
known slot category/base/offset/size/address space, or an explicit Unknown reason.
The load and binding remain recorded even when the source slot is Unknown.
Direct PHI/select/GEP and other unmodeled actual forms retain Unknown bindings.

Bindings have Described, Unknown, or Unsupported status. Special parameter
passing byval, inalloca, sret, inreg, nest, swiftself, and swifterror is explicitly
Unsupported, including when found on a forwarded caller/source-slot argument.
Those attributes are retained rather than interpreted as ordinary pointer
transfer. Non-ordinary direct intra-SCC forms (invoke/callbr, musttail, operand
bundles, returns_twice) are retained as unsupported call records/bindings, without
modeling their effects. Relevant ordinary attributes are preserved, not used to
derive extra alias or tree properties.

A loaded pointer's source slot is not the loaded child's address. An alloca
source slot is local storage, not a tree-child edge. Distinct loads from one
slot retain distinct instruction identities/IDs, including around pointer-field
stores; they may observe different values. Different slots can hold the same
pointer. There is no assumption of immutable fields, disjoint subtrees, distinct
roots, acyclic trees, stable loaded values, or dynamic invocation identity.
These records do not relabel ancestry symbols or compose structural paths.

The pass stores/clears supporting records per module, independently of control
support status. Optional deterministic diagnostics are disabled by default:

```bash
./build/bin/opt -load ./custom-passes/HelloModule/HelloModule.so \
  -hello-module -hello-module-print-pointer-args -verify -disable-output \
  custom-passes/HelloModule/tests/build/tree_demo.promoted.bc
```

All four promoted-tree recursive node bindings are pointer loads whose source
slots are based on `%node`, at offsets 8 or 16 with size 8 for this target. The
four original O0 bindings also retain pointer-load identities, but their field
source slots remain Unknown because the node bases themselves are loaded from
spills. A separate direct spill-load fixture is described as local alloca storage
at offset zero, never as a child edge.

After building the original tree demo and generating its separate promotion:

```bash
bash custom-passes/HelloModule/tests/run_recursive_pointer_argument_tests.sh
python3 custom-passes/HelloModule/tests/check_recursive_pointer_argument_diagnostics.py
```

These binding descriptions alone perform no structural-location comparison.
The standalone structural builder and SameRoot `ConstructKDFA` below consume
them under additional explicit assumptions. Standalone H and D are described
below; candidate-pair enumeration and classification remain unimplemented. LLVM pointers and
AttributeSets are non-owning/context-bound; instruction IDs must cover the same
unchanged module.

## Standalone structural access under a declared tree contract

[StructuralAccessAutomaton.h](StructuralAccessAutomaton.h) and its implementation
provide `BuildStructuralAccessAutomaton(access, control, pointerCalls, config, DL)`.
The library is composed by the opt-in configured pipeline above. Existing ancestry/access graphs and LLVM instructions are unchanged.
This builder constructs no pairs or common-location product; the separate
`ConstructKDFA` below accepts explicitly selected structural operands. No H or
dependence classification is constructed.

`TreeModelConfig` explicitly supplies:

- The common LLVM StructType node schema and node address space.
- A selected node-pointer Argument for every participating function.
- Designated child-pointer field indices.
- A shared immutable `CanonicalTreeSymbols` schema/AS/field namespace.
- Declared proper-tree (no cycles/shared children), unchanged-child-link, and
  disjoint-node-object assumptions. These are input declarations, not proofs.

Create a namespace with `CanonicalTreeSymbols::create(schema, AS, childFields,
label)` and share that same object across compatible configurations. Symbols
are assigned by ascending field index. The namespace binds schema identity,
address space, and the exact field set; mismatched configurations are rejected.
DataLayout supplies node size and field offsets/store widths; no demo names or
target byte offsets are built into the builder. Selected formals and child field
types must have the exact configured node-pointer representation/address space.

The builder maps a recursive call-site symbol to epsilon only when its selected
callee-node binding forwards the caller's selected node argument unchanged.
An ordinary, non-atomic/non-volatile pointer load from exactly a configured child
field of that argument maps to the field's canonical symbol. It validates the
source interval, pointer-load representation, address spaces, passing semantics,
and original call/load identity/ID. Same-field calls share a symbol while keeping
their distinct original call/load records. Other roots/actuals/slots stay Unknown
or Unsupported. All recorded recursive symbols must map, even if a particular
access language does not use some of them.

Relabeling starts from a COPY of the access DFA: one epsilon-NFA state per source
DFA state. Accepting states and named entries are copied. Forwarding produces
epsilon edges; same-field symbols may introduce multiple targets, so the builder
never pretends the relabeled graph is already deterministic. Existing subset
construction handles nondeterminism/epsilon cycles without minimization.
Provenance remains layered: structural DFA members -> relabeled NFA state ->
source access DFA state -> original control NFA members -> instruction metadata.
Source/structural invocation initials are both retained. Entry/invocation IDs do
not establish disjoint roots.

Each result keeps the exact reference/Before(R), signed terminal byte offset,
access width, and node size separate from the node-path language. Its complete
byte interval must fit within the configured node, and its described base must
be its function's selected node argument. This excludes O0 spill-derived or
unknown reference addresses. Value-field stores are allowed. Directly described
stores overlapping designated child field bytes yield ContractConflict, including
partial-width stores and conservatively unreachable stores. No alias/value
analysis is used to excuse a write. Unknown/indirect writes are not proved safe;
absence of detected conflicts proves neither topology stability nor tree shape.

Only `SupportedUnderTreeContract` exposes a graph. Unknown, Unsupported,
InvalidInput, InvalidConfiguration, and ContractConflict return reasons without
a usable partial graph. The successful status is conditional on the declarations
and retains the source predicate abstraction; it does not prove exact concrete
feasibility, memory equality, or safety of the whole program.

Structural words can describe repeated visits to one node (for example via
forwarding/multiple traversal phases). Dynamic multiplicity and execution order
remain unresolved. Root relationships across invocations/entries are unresolved;
different IDs do not imply different or disjoint roots. No accepted/rejected
language is converted into a dependence result.

After the baseline tree demo and separate promotion, run standalone tests:

```bash
bash custom-passes/HelloModule/tests/run_structural_access_tests.sh
```

## Standalone common-location candidates under SameRoot

[CommonLocationAutomaton.h](CommonLocationAutomaton.h) and its implementation
provide `ConstructKDFA(left, leftEntry, right, rightEntry, roots)`. This is a
restricted spatial interpretation of supplementary Algorithm 3, outside the
production pipeline. Both operands must be successful structural access results
with compatible node schemas, address spaces, canonical field namespaces,
layouts, and declared tree assumptions. Each named entry is selected explicitly.
The references need not have the same width, starting offset, function, or
instruction identity. Read/read pairs and self-pairs are accepted as inputs;
this helper does not apply dependence or pair-selection conditions.

`RootComparisonContext` defaults to `Unresolved`, which yields Unknown without
a usable graph. The initial supported relationship is an explicit `SameRoot`
declaration, retained in the result with the caller's description. It states
that the two selected entries are interpreted from a common root. Function and
formal identities, entry names, and static invocation IDs do not establish that
condition. Ancestor/descendant and other relationships between roots are not
modeled.

The caller must also explicitly set `TreeContractCoversBothContexts = true`.
This scopes all tree assumptions, including unchanged child links, jointly over
the two selected-entry contexts. SameRoot and stability separately within each
traversal do not exclude topology changes between traversals. The default false
value yields Unknown without a graph, even when SameRoot was declared. This
joint scope is an input assumption; no shared epoch or topology fact is inferred.

Terminal addresses are compared as half-open byte intervals after widening
their arithmetic. A nonempty overlap is retained separately from path symbols.
For overlapping bytes, the existing synchronous DFA product recognizes exactly
the intersection of the two selected structural path languages. Product states
keep left/right component IDs separately, and the selected entry pair is
retained. Full copies of both structural source graphs preserve the references,
configuration assumptions, invocation associations, and layered instruction/call/
load provenance. Neither source graph nor LLVM IR is changed, and no
minimization is performed.

Disjoint byte intervals produce a successful empty result: a temporary copy of
one DFA has its accepting set cleared before using the same product utility.
Its source snapshot still retains the original accepting set. Overlapping bytes
with disjoint selected path languages also produce a successful empty result.
All product states are reachable, so an empty accepting set establishes an
empty candidate language. `EmptyReason` distinguishes these two cases. Missing
entries, failed operands, incompatible configurations, and unresolved roots
instead retain explicit failure statuses/reasons without usable graphs; they
are never substituted with empty operands.

A candidate means an equal structural node path from the declared common root
and overlapping bytes within that node, conditional on proper trees without
shared children, unchanged child links, and disjoint node storage. These remain
declared input assumptions. The graph explicitly records
`Precision = PredicateAbstractedStructuralPaths`: the source path languages
remain predicate-abstracted, and
a candidate does not establish that both references occur in a concrete
execution. Repeated visits may describe one node; dynamic multiplicity and
execution order remain unresolved. Neither empty nor nonempty results are
reported as dependence or independence classifications.

After generating the original tree demo and its separate promoted fixture:

```bash
bash custom-passes/HelloModule/tests/run_common_location_tests.sh
```

The tests explicitly declare their common-root context, compare short-word
candidate acceptance with independently interpreted operand languages and byte
overlap, and exercise graphless failure propagation. Broader root relationships,
non-tree aliasing, cross-invocation execution ordering, and production pair
enumeration remain unimplemented. Standalone same-invocation H and D follow below.

## Standalone local sequencing and return queries

[LocalSequencing.h](LocalSequencing.h) provides
`BuildLocalSequencingSummary(S, instructionIDs)` and five local path queries.
The builder computes the existing normal-return analysis and requires complete
coverage of its supported ordinary instruction/call subset. It checks every
intraprocedural CFG block, including unreachable blocks, for cycles. Local CFG
repetition returns `Unknown`; recursive call-graph cycles, including mutual
recursion, remain allowed. Unsupported coverage or invalid inputs produce
reasons without a partial usable SCC graph.

Each eligible function has separate `Before(I)`, `Executed(I)`, `After(I)`, and
synthetic `NormalExit` points. Edges preserve actual instruction order, CFG
successors, and original instruction/call/continuation provenance. A call can
reach its executed point without completing. Its completion edge exists only
when normal return is possible and neither call nor callee is `noreturn`; its
local continuation is that call's own next instruction. There are no recursive
descent edges in this graph. Instruction and state numbers identify provenance;
they never determine execution order.

All queries start at the selected function's entry and require one path through
their milestones:

| Query | Milestones |
| --- | --- |
| `Reach(F, X)` | Reach `Before(X)`. |
| `Through(F, R, W)` | Execute R, then execute W strictly later; W need not complete. R=W is false. |
| `ThroughCall(F, C, W)` | Complete C normally, then execute W. |
| `ReturnsThrough(F, R)` | Execute R, then reach normal exit on that same path. |
| `ReturnsThroughCall(F, C)` | Complete C normally, then reach normal exit on that same path. |

In particular, reachable R and `MayReturn(F)` do not by themselves establish
`ReturnsThrough(F,R)`: the returning branch might never execute R. Mutually
exclusive branch arms cannot supply the two milestones of one local path.

`LocalPathQueryResult` contains a status and `Optional<bool> HasPath`. Only
`SupportedAbstractModel` supplies a Boolean; false means no such path in the
complete predicate-abstracted local model. `Unknown`, `Unsupported`, and
`InvalidInput` leave it unset, with reasons. A positive result also retains one
local edge-path witness. Summarized calls in that witness are existential
normal completions, not reconstructed callee traces or concrete input witnesses.
LLVM objects must outlive the result and remain unchanged.

The layer remains standalone and is reused by the opt-in pipeline. It leaves the default
greeting and IR behavior unchanged. The later H specification is preserved in
[DESIGN.md](DESIGN.md). The standalone raw-history validators described below
consume this layer. Standalone H and its typed pair encoding are described below.
Cross-invocation analysis and dependence classification remain unimplemented;
the standalone spatial lift is described below.

Run its focused tests with:

```bash
bash custom-passes/HelloModule/tests/run_local_sequencing_tests.sh
```

## Standalone raw-history validators

[RawHistoryValidator.h](RawHistoryValidator.h) exposes
`MakeRawCallSymbolNamespace(Control, label)` and
`BuildRawHistoryValidator(mode, Local, Control, Access, entryName, X, namespace)`.
X must be the exact LoadInst/StoreInst described by Access; the selected named
entry identifies the starting function. Check the returned status and graph
before using either result. Both `RawHistoryMode::Prefix` and `Returning` reuse
the existing eligible LocalSequencing layer and original ancestry access DFA.

Construct words with `RawHistoryToken::call(namespace, originalSymbol)` and
`RawHistoryToken::end(X)`, then use `result.Graph->accepts(word)`. The token
kinds are distinct, so endpoint and call IDs cannot collide. Every accepted
word consists of zero or more original call-site tokens followed by exactly one
End(X). Nothing may follow it. Forwarding calls remain real tokens, and two
call sites reaching the same child remain different symbols.

For example, after successful namespace and validator construction:

```cpp
hello_module::RawHistoryWord rootWord{
    hello_module::RawHistoryToken::end(X)};
hello_module::RawHistoryWord descendantWord{
    hello_module::RawHistoryToken::call(ns.Namespace, originalCallSymbol),
    hello_module::RawHistoryToken::end(X)};
bool rootAccepted = validator.Graph->accepts(rootWord);
bool descendantAccepted = validator.Graph->accepts(descendantWord);
```

Prefix requires Reach at each selected call and endpoint. A selected call need
not return. Returning requires ReturnsThroughCall at every enclosing call and
ReturnsThrough at X, ensuring each marked activation can return along an
endpoint-containing abstract execution. It never substitutes independent Reach
and global MayReturn facts. Both modes validate caller/callee threading, source
DFA transitions, and exact Before(X) membership at the endpoint.

States retain the current function, source DFA state and ended flag. Only ended
states accept, and they have no outgoing edges. Reachable-state construction is
finite and deterministic, without depth bounds, execution enumeration or
minimization; cycles recognize unbounded finite histories. The complete source
graphs and local prerequisite witnesses are copied for provenance. A state or
NFA membership set still does not identify one history or dynamic execution.

The namespace binds original symbol identities to a control-graph snapshot;
share the returned namespace object between validators and call tokens. Equal
labels and integers alone do not suffice. Canonical reconstruction with the
existing local/control builders checks original graph topology, return facts,
IDs, entries, invocations and access acceptance before exposing a validator.
Snapshot edits or independent renumbering that no longer matches original
builder provenance are rejected. Consistently assigned instruction IDs across
all source builders need not follow numeric execution order. LLVM objects must
remain alive and unchanged.

Unknown/incomplete local coverage, local CFG repetition, unsupported coverage,
invalid input and incompatible namespaces remain explicit graphless results.
They are never complete empty validators. Missing transitions in a successful
validator reject normally. The model abstracts predicates; an accepted unary
history is not a concrete witness, a dynamic outer-invocation identity, a pair
order, or a dependence result. This stage is uncalled by the production pass and
does not alter default Hello World output or LLVM IR.

Build the plugin and run the standalone focused suite with:

```bash
bash custom-passes/HelloModule/build.sh
bash custom-passes/HelloModule/tests/run_raw_history_tests.sh
```

Use the minimal plugin smoke/verification commands above separately. The focused
suite's finite trace oracles are tests only; bounds and observed results are
recorded in LAST_EXECUTION_REPORT.md. Truncated exploration is not evidence of
global absence. Standalone pair encoding, H and the spatial lift are described
below; dependence classification remains future work in [DESIGN.md](DESIGN.md).


## Standalone ordered-history H automaton

[ControlCompatibilityAutomaton.h](ControlCompatibilityAutomaton.h) exposes
`hello_module::ConstructHDFA(Local, Control, AccessR, entryR, rawCallsR,
AccessW, entryW, rawCallsW, context, pairNamespace)`. This free function is called by the opt-in adapter. Both accesses must retain exact original
load/store/control provenance, and the raw namespaces must share identity.

Construct `context` with `DynamicInvocationContext::sameInvocation(F, label)`
to explicitly declare one arbitrary but fixed dynamic outer occurrence. Both
selected entries must name that occurrence's same entry function F. The optional
descriptive label is not its identity. Unresolved/different contexts and entry
mismatches return graphless Unknown. Neither SameRoot nor static incoming IDs
establishes this context; H does not infer or compare dynamic outer occurrences.

Create the encoding using
`MakePairEncodingNamespace(rawCalls, R, W, label)` and check its status. Its
immutable token table distinguishes PairSymbolID from original call SymbolID,
and EndLeft from EndRight even if R=W. The same table/identity must accompany
H words and any future adapter; it is not a child-field alphabet.

`EncodeHistoryPair(pairNamespace, leftRawWord, rightRawWord)` emits the maximal
common call prefix as Sync, exactly one Fork, and then left/right residual
items. An optional `vector<PairSide>` specifies a complete suffix interleaving;
the default finishes the left suffix then the right. `DecodePairWord` checks
only grammar and recovers both exact raw histories/endpoints. Fork(C,C), wrong
endpoint roles, repeated Fork, Sync after Fork, missing/repeated endpoints and
advancement after an endpoint are rejected. Grammar alone establishes no order.

After checking successful results, a minimal use is:

```cpp
auto context = hello_module::DynamicInvocationContext::sameInvocation(entryFunction, "alpha");
auto encoding = hello_module::MakePairEncodingNamespace(rawCalls, R, W, "H-pair");
auto H = hello_module::ConstructHDFA(local, control, accessR, entryR, rawCalls,
    accessW, entryW, rawCalls, context, encoding.Namespace);
auto word = hello_module::EncodeHistoryPair(encoding.Namespace, historyR, historyW);
// Check H.Status/H.Graph and word.Status/word.Word before use.
bool orderedInAbstractModel = H.Graph->accepts(*word.Word);
```

H's deterministic Shared/Fork/Split graph uses the exact local Through or
ThroughCall query at the first divergence. Shared Sync calls require only
Prefix reachability. Returning applies only to the earlier divergent subtree
that must unwind; the later suffix uses Prefix. Shared ancestors and the outer
invocation need not return. Statements before, between and after calls are
ordered by their actual CFG/continuations, never numeric IDs or structural paths.

`BuildReturningRawHistoryResiduals(Prefix)` validates the Prefix snapshot and
retains its state IDs, current functions and source DFA states while restricting
outgoing edges to Returning rules. H can therefore begin a Returning suffix at
the callee state reached by Fork, even if that state cannot be reached from an
outer-entry Returning validator. No restart or whole-left-history Returning
requirement is imposed. Exact source memberships, both state IDs and local
witnesses are preserved; merged states still do not identify unique histories.

Only both-ended Split states accept. Legal suffix interleavings of the same
history pair have the same H answer; serialization order is not execution
chronology. Construction has no production depth bound or minimization.
Eligible mutual/forwarding recursion is allowed; local CFG loops and existing
unsupported control retain graphless uncertainty. Failed inputs never supply
empty complete operands. LLVM objects must remain alive and unchanged.

The result is conditional predicate-abstracted ordering, not a concrete witness,
spatial overlap, or dependence result. Pair-table setup is quadratic in call
symbols; source revalidation/copies and reachable product construction may grow
with SCC size. The standalone K lift and D product below are available; pair enumeration
and classification remain absent.

```bash
bash custom-passes/HelloModule/build.sh
bash custom-passes/HelloModule/tests/run_hdfa_tests.sh
bash custom-passes/HelloModule/tests/run_raw_history_tests.sh
```

Observed results and test-oracle bounds are in LAST_EXECUTION_REPORT.md. The
minimal smoke/verification commands near the top of this file remain unchanged.


## Standalone spatial lift to pair words

[LiftedCommonLocationAutomaton.h](LiftedCommonLocationAutomaton.h) provides:

```cpp
auto lifted = hello_module::LiftCommonLocationToPairEncoding(
    K, leftPrefixResult, rightPrefixResult, pairNamespace);
// Convenience overload: extracts H's exact Prefix bindings and pair namespace.
auto fromH = hello_module::LiftCommonLocationToPairEncoding(K, H);
```

Check `Status` and `Graph` before use. The primary API needs the exact original
Prefix source bindings and pair table used by H, not an invocation-order claim.
The H overload propagates unavailable bindings but never uses H ordering,
acceptance or Returning constraints to prune the spatial relation. Successful
empty H may have nonempty spatial overlap.

Validation checks canonical raw/structural provenance, current pointer-load and
field mappings, configurations/namespaces, entries and exact references. The
original K product, SameRoot declaration, joint tree assumptions, overlap bytes,
precision and selected-entry metadata are retained. K itself is unchanged.
The adapter additionally requires equal child/epsilon mappings for every
original SCC call symbol, conservatively including unreachable calls. A mismatch
returns graphless Unknown even when K is valid or empty. Different selected
formal identities alone do not imply different mappings.

Each lifted state records pair phase, both raw-domain states/end flags, the
original K state and at most one unmatched child. Forwarding and endpoint items
remain real pair tokens but contribute epsilon spatially. Equal contributions
advance K once; opposite-side matching clears a pending child. A mismatching
child or a second child on the pending side rejects that serialization. Both
endpoints, no pending child and an accepting original K state are required.
The empty pair word never represents a completed root-node candidate.

Use the APIs according to their meanings:

```cpp
bool thisEncoding = lifted.Graph->acceptsSerialization(pairWord);
auto pairAnswer = lifted.Graph->acceptsPair(leftRawWord, rightRawWord);
// Check pairAnswer.Status and pairAnswer.Accepted before reading its Boolean.
// When true, pairAnswer.Witness is one accepted legal serialization.
```

A rejected arbitrary encoding does not establish absence of the pair. The exact
pair query explores legal shuffles of the supplied finite words with a visited
(position-left, position-right, lifted-state) search, without bounding recursion
or enumerating other histories. H is invariant across legal shuffles; this
spatial adapter may reject some while accepting others for the same equal-path
pair. The shared-mapping restriction is necessary for the first adapter's
existential-serialization construction.

```bash
bash custom-passes/HelloModule/build.sh
bash custom-passes/HelloModule/tests/run_lift_common_location_tests.sh
```

The existing tree contract is declared, not proved. Results preserve predicate
abstraction and do not establish concrete feasibility or dependence. LLVM
objects must remain alive and unchanged. Graph/provenance reconstruction and
reachable products can grow with input size; no minimization is performed.
The standalone D product below is implemented; candidate-pair enumeration,
final classification remains unimplemented; configured integration is available above. Captured tests, bounds and commands are in LAST_EXECUTION_REPORT.md.


## Standalone H/lifted-K product

[DependenceAutomaton.h](DependenceAutomaton.h) provides:

```cpp
auto D = hello_module::ConstructDependenceDFA(H, liftedK);
// Require SupportedAbstractCandidateRelation and a non-null Graph before use.
bool thisWord = D.Graph->acceptsSerialization(pairWord);
auto thisPair = D.Graph->acceptsPair(leftRawWord, rightRawWord);
// Check Status and Accepted. Witness is one common accepted serialization.
```

Inputs require the exact same pair namespace, endpoint roles/references, entries
and raw source bindings. Canonical graph/provenance validation runs even for
empty operands. Unknown/unsupported/invalid inputs have no usable graph;
a successful graph may have an empty language. Separate H/lift component IDs
retain complete source provenance. H's SameDynamicInvocation remains separate
from K's SameRoot, joint tree contract, predicate abstraction and byte overlap.
An optional spatial binding context cannot invent occurrence scope.

The product advances both components on identical typed pair tokens and accepts
only when both accept. A serialization query tests the same word in both.
The supplied-history query searches for a COMMON legal suffix shuffle in the
product; rejection of the default serialization does not reject the pair.
There is no production recursion-depth bound or unrelated history enumeration.

Results are abstract ordered common-location candidates under the declared
conditions, not concrete execution/dependence witnesses or independence results.
Read/read and self-reference inputs are retained; strict H rejects the same
occurrence while allowing ordered distinct histories. The standalone
CheckDependence layer below checks emptiness; configured planning/integration is available above; final classification remains unimplemented. LLVM/source graphs
remain unchanged; their referenced LLVM objects must remain alive and unchanged.

```bash
bash custom-passes/HelloModule/build.sh
bash custom-passes/HelloModule/tests/run_dependence_tests.sh
bash custom-passes/HelloModule/tests/run_lift_common_location_tests.sh
```

The lift suite covers the shared supplied-word shuffle helper after its extraction.
Captured results and oracle bounds are in LAST_EXECUTION_REPORT.md.


## Standalone relation emptiness check

[DependenceCheck.h](DependenceCheck.h) provides `CheckDependence(D)`.
Check Status before consuming a result: CandidateFound supplies an abstract
encoded/decoded certificate; NoCandidate means exhaustion of the complete
conditional finite relation; all uncertain/invalid inputs remain explicit
failures. Both successes retain the full D scope/provenance snapshot. No
read/write filtering or unconditional Dependent/Independent interpretation is
performed. This helper is reused by the opt-in pipeline.

```bash
bash custom-passes/HelloModule/build.sh
bash custom-passes/HelloModule/tests/run_dependence_check_tests.sh
```

The checker reuses canonical source validation and checks the complete D product
before a visited-worklist search. Cycles require no history/depth bound. Source
LLVM objects must stay alive and unchanged; canonical validation rejects modified
or renumbered snapshots. Results retain all tree/root/invocation declarations
and predicate abstraction. Final classification and broader integration remain future work.


## Standalone candidate planning and conditional reporting

[ConditionalHazards.h](ConditionalHazards.h) exposes:

```cpp
auto plan = hello_module::PlanHazardPairs(scc, instructionIDs);
// Check plan.Plan; inspect plan.Plan->Gaps and requested pairs/directions.
auto report = hello_module::ReportConditionalHazards(plan, intendedScope, checks);
```

Supply one explicit HazardQueryScope (entry, same dynamic occurrence, common root,
joint tree assumptions/configuration, raw namespace) and DirectionalCheck records
for planned before/after roles. The layer consumes existing CheckDependence
results; it does not run missing queries or integrate the pass. Results must use
that same opaque occurrence object and raw/structural namespaces; equal labels
are insufficient. Configurations and certificates are revalidated.

Every store self-pair is included. Distinct store-involving pairs need both strict
directions. All loads/stores remain listed, including unknown addresses and
atomic/volatile references; unmodeled effects/control appear as coverage gaps.
Ordinary modeled recursion is represented by SCC member bodies. No ordinary
read/read query is planned.

PotentialConflict retains each valid direction/certificate and optional RAW/WAR/
WAW category. These are abstract conditional possibilities, not proven read-from
relations. Missing/non-success directions stay Unknown without a candidate.
NoCandidateUnderModel requires all matching negatives; the scope also requires
complete coverage. Fully covered no-write scopes use ReadOnlyNoWrites. Neither
means unconditional independence or parallelizability. Check lower-level results
and coverage gaps rather than dropping unsupported references.

```bash
bash custom-passes/HelloModule/build.sh
# Generate these only if the baseline/promoted fixtures are not already present:
bash custom-passes/HelloModule/tests/run_tree_demo.sh
bash custom-passes/HelloModule/tests/promote_tree_demo.sh
bash custom-passes/HelloModule/tests/run_conditional_hazards_tests.sh
```

Existing production Hello World behavior and automaton semantics remain unchanged.
Observed commands/results and limitations are in LAST_EXECUTION_REPORT.md.


## Final functional C-to-executable validation

```bash
python3 custom-passes/HelloModule/tests/validate_end_to_end.py
```

Each run creates a fresh timestamped `tests/build/final-functional-*` directory
and records every actual command, exit status and stdout/stderr. The script reuses
the plugin only when recorded successful build input hashes cover every current
source/header/build script and the plugin binary hash matches; otherwise it runs
`bash custom-passes/HelloModule/build.sh` once. It never rebuilds LLVM.

The complete toolchain below uses `OUT` as a new output directory. Run from the
repository root after building the plugin if no verified build is available:

```bash
OUT=custom-passes/HelloModule/tests/build/manual-final-functional
mkdir -p "$OUT"
build/bin/clang -std=c11 -Wall -Wextra -g -O0 -Xclang -disable-O0-optnone \
  -emit-llvm -c custom-passes/HelloModule/tests/tree_demo.c -o "$OUT/tree.O0.bc"
build/bin/llvm-dis "$OUT/tree.O0.bc" -o "$OUT/tree.O0.ll"
build/bin/opt -mem2reg -verify "$OUT/tree.O0.bc" -o "$OUT/tree.promoted.bc"
build/bin/opt -verify -disable-output "$OUT/tree.promoted.bc"
build/bin/llvm-dis "$OUT/tree.promoted.bc" -o "$OUT/tree.promoted.ll"
for ENTRY in tree_increment tree_sum; do
  build/bin/opt -load custom-passes/HelloModule/HelloModule.so -hello-module \
    -hello-module-analyze -hello-module-entry="$ENTRY" \
    -hello-module-node-type=struct.Node -hello-module-node-formal="$ENTRY:0" \
    -hello-module-child-fields=1,2 -hello-module-assume-stable-tree \
    -verify "$OUT/tree.promoted.bc" -o "$OUT/$ENTRY.analysis.bc" \
    2> "$OUT/$ENTRY.stderr"
  build/bin/opt -verify -disable-output "$OUT/$ENTRY.analysis.bc"
  build/bin/llvm-dis "$OUT/$ENTRY.analysis.bc" -o "$OUT/$ENTRY.analysis.ll"
done
# Optimization is separate and AFTER the analysis-enabled output.
build/bin/opt -O3 "$OUT/tree_increment.analysis.bc" -o "$OUT/tree.O3.bc"
build/bin/opt -verify -disable-output "$OUT/tree.O3.bc"
build/bin/llvm-dis "$OUT/tree.O3.bc" -o "$OUT/tree.O3.ll"
build/bin/llc -filetype=obj -relocation-model=pic "$OUT/tree.O3.bc" -o "$OUT/tree.o"
gcc "$OUT/tree.o" -o "$OUT/tree"
"$OUT/tree"
```

Expected executable output is `sum before: 15` and `sum after: 20`, exit 0.
The automated script additionally checks diagnostics and normalized IR equality
(ignoring only the printed ModuleID filename), runs the representative public-CLI
matrix and stops with preserved evidence on any failure. Use a fresh OUT directory
to preserve evidence. O3 can eliminate or change recursive structure: its output
is for code generation, not presumed eligible for the same analyzer configuration.
No preprocessing or optimization occurs inside HelloModule.

The matrix uses existing `conditional_hazards.ll`: `quiet` has a value-field store
and disjoint-field load with unreachable recursion, so no ordered equal-location
pair exists in that supported conditional scope; `hazards` visits the same child
twice, permitting a WAW store self-pair across distinct occurrences. A generated
external-call variant remains explicitly unsupported; fresh unpromoted O0
increment remains Unknown where pointer-spill loads prevent address decomposition.

All results retain declared tree/root/invocation conditions and predicate
abstraction. A load/store conflict within one node activation does not establish
whether different traversal branches can run in parallel. Conditional negatives
are not unconditional independence; candidate certificates are not concrete
witnesses. Tree assumptions are not proved. Unsupported effects/control, local
CFG loops, unresolved calls, general pointer mappings and cross-invocation ordering
remain outside current support. This is representative functional validation,
not full benchmark coverage, a stress/performance campaign or broader support.
