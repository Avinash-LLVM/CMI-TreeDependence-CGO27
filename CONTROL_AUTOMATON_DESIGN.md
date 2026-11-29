# Recursive control automaton: ancestry model and design rationale

Status: the ancestry construction, normal-return helper, and determinization are
implemented. Per-load/store ancestry access automata are also implemented.
Standalone structural access and SameRoot common-location K candidates are
implemented under declared tree assumptions. H, execution ordering, production
pair enumeration, and dependence classification remain unimplemented. This
supported predicate-abstracted model
does not implement the paper's stronger concrete-feasibility or chronological
execution claims.

The recommendation is to recognize **potential root-to-activation paths**, with
instruction-level endpoint provenance. This is a control-flow overapproximation,
not an exact recognizer of chronological program executions.

## References and attribution

- [Supplementary algorithms](../../papers/Algorithms.pdf), Algorithm 1:
  `ConstructRecursiveControlAutomaton`.
- [Main paper](../../papers/Decidable%20Dependence%20Analysis.pdf), sections
  2.2-3.4 and the implementation discussion on pages 7-8. The requested
  `MainPaper.pdf` filename was absent; this is the local main paper reviewed.

Statements labeled **Paper** describe those documents. Statements labeled
**Proposal** identifies our corrections and restrictions, now implemented unless
explicitly deferred. These semantics must not be attributed to the papers as an
already specified algorithm.

## Implemented contract

`RecursiveControlAutomaton.{h,cpp}` builds an ancestry NFA and determinizes it.
The pass method receives the SCC, instruction IDs, existing normal-return
summary, and incoming records explicitly. All Before(I) states are numbered
in canonical SCC/function/block/instruction order, followed by exits in function
order. Exits have a function pointer but no instruction/block/instruction ID;
they are not accepting and have no outgoing edges. Every actual instruction
point is accepting, including unreachable points; only reachable subsets enter
the DFA. Noreturn functions have no ret-to-exit edges.

Symbols have numeric values equal to recursive call-site instruction IDs.
Generic NFA infrastructure supports explicit sparse symbol registration for
this purpose. Entry keys `function.0`, `function.1`, etc. map to actual functions
in canonical SCC order, including unnamed functions. Generic subset construction
uses lexical entry-key order and numeric symbol order. Incoming records retain
site/caller/callee/ID, entry key, and initial DFA state in invocation-ID order.

`SupportedAbstractModel` describes supported abstract-model coverage only.
Unsupported results retain normal-return helper reasons and a null graph, even
when some supported paths have positive return facts. The builder's input
precondition is that the summary, identifiers, SCC, and invocations describe the
same unchanged module. The existing helper's supported-subset verdict is reused;
no separate permissive whitelist is introduced.

`-hello-module-print-control` prints deterministic status, entry associations,
symbols/continuations, original-state provenance/edges/acceptance, and DFA
membership/edges/acceptance. It is disabled by default. No minimization is
performed: the tree DFA's single subset arises naturally when closures coincide.
This implementation does not establish structural directions, addresses,
balanced chronological execution, exact data feasibility, or dependence facts.

## What the papers specify

**Paper:** Supplementary Algorithm 1 creates basic-block states and recursive
`CallInst` states, adds labeled transitions from calls to callee entries, uses
epsilon transitions for ordinary CFG movement, computes epsilon closures,
eliminates epsilon transitions, and applies subset construction.

**Paper:** Section 2.2 describes pushdown call/return semantics. Section 3.2
introduces structural root-to-node coordinates and iteration vectors `(i,t,s)`.
Page 8 constructs access acceptance using membership of a reference's basic
block in an automaton state. The paper makes exact-feasibility and
control-language claims under its stated restrictions.

The supplementary pseudocode does not fully specify multiple entries, accepting
states, caller continuations, matching returns, or ordering of multiple calls in
one block. Its basic-block-to-call edges do not encode that order. These gaps
motivate the proposal below.

## Meaning of a word: ancestry versus chronology

**Proposal:** A word consists of static intra-SCC call-site identities, initially
represented by the existing instruction IDs. They are not yet tree directions
or memory locations. A word `C1 C2 ... Cn` records the chain of outstanding
recursive calls from a selected root activation to a potential instruction
endpoint. The endpoint is represented by state provenance.

| Representation | Meaning |
| --- | --- |
| Proposed root-to-activation path | Outstanding recursive ancestry leading to an endpoint |
| Chronological execution trace | Events in execution order, including calls, returns, and completed sibling computations |

After a left recursive call returns and execution enters a right recursive call,
the right child's ancestry is `R`. A chronological trace includes the left call
and its return before the right call. Deleting return symbols would produce a
word beginning `LR`, not ancestry `R`.

**Paper versus proposal:** The paper's symbol-wise projection needs additional
justification if its input is a chronological call/return trace. Recovering
outstanding ancestry generally requires matching and removing completed calls,
not simply projecting individual symbols. This proposal defines ancestry
directly instead of claiming that the stated projection performs that operation.

The automaton retains call-site identities, static continuations, normal-return
summary availability, and endpoint locations. It does not retain completed
subtree histories, return values, dynamic return events, or complete chronological
stacks. A callee exit is never linked indiscriminately to all caller continuations.

## NFA states and provenance

**Proposal:** For each defined function `F` in the SCC, create:

1. A program-point state `Before(I)` immediately before every instruction `I`,
   including debug intrinsics and terminators.
2. A synthetic normal exit point `Exit(F)`.

`Entry(F)` is the state before the first instruction in `F`'s entry block, not a
new executable operation. State identifiers are assigned in module/function/
basic-block/instruction order, with synthetic state numbering defined
deterministically.

Record function, basic block, exact instruction identity, and instruction ID for
each instruction point. Also retain call-site-to-callee and
call-site-to-continuation maps. A synthetic exit is explicitly distinguished
from an instruction point.

No LLVM basic block is split and no instruction is inserted or changed. Splits
are represented only by analysis-side program points.

## Entry states and external invocations

**Proposal:** Construct one shared graph with a designated initial state for
every SCC member function. Do not combine entries through an epsilon-super-root.
Such a union would let an invocation targeting `A` start in `B`.

The deterministic representation exposes:

```text
InitialByFunction[F] = E({Entry(F)})
invocation ID -> outside call site -> callee F -> InitialByFunction[F]
```

Two incoming sites targeting the same function can share an initial DFA state
while retaining distinct invocation IDs outside the graph. Invocation IDs do not
become transition labels. They identify static sites, not repeated dynamic
executions of those sites.

The implementation extends the constructor declaration to receive existing
return summaries and incoming records explicitly, and stores per-function
initial states and invocation-entry associations. No arbitrary SCC entry is
chosen.

If an SCC has no collected incoming sites, retain the empty invocation
collection. The graph may still describe each member's potential behavior, but
no invocation is fabricated and no independence conclusion follows. Externally
initiated calls and unresolved indirect calls remain unrepresented by that
collection.

## Transition rules and instruction order

**Proposal:** Use the following transitions for the supported instruction subset.

| Program point | Transition |
| --- | --- |
| Ordinary non-terminating instruction | Epsilon to the next instruction |
| `br` or `switch` | Epsilon to the first instruction of each actual successor block |
| `ret` | Epsilon to `Exit(F)` |
| `unreachable` | No outgoing transition |
| Direct intra-SCC call `C` to `G` | `Before(C) --symbol(C)--> Entry(G)` |
| Same call, when `G` has a supported possible normal return | Summary epsilon edge from `Before(C)` to `Continuation[C]` |

An exit has no outgoing edge back to callers. Branch-edge provenance is retained,
but predicates are not evaluated in the first model. PHI instructions are local
epsilon steps; their value semantics and predecessor correlations are not
solved. Ordinary arithmetic, loads, and stores similarly do not constrain path
feasibility.

For an ordinary `CallInst`, `Continuation[C]` is the next instruction in that
block. Support for a call form without that normal continuation must be handled
explicitly rather than forcing this rule onto it.

For two calls in one block:

```text
Before(C1) --summary epsilon--> Continuation[C1]
    ... intervening instructions in order ...
Before(C2) --summary epsilon--> Continuation[C2]
```

There is no block-entry shortcut to `C2`. Its reachability requires passing the
first call's summary, unless an actual alternative CFG path reaches it.

The summary represents a completed callee execution. It does not mean an
unexecuted call can be skipped. In an ancestry word, calls in a completed sibling
subtree are projected out because they are no longer outstanding ancestors.

## Normal-return summary construction

**Proposal:** Compute `MayReturn(F)` as a least fixed point over the abstract CFG
for SCC members, starting with no member known to return.

For each iteration:

1. Search from `Entry(F)` using ordinary local control-flow steps.
2. Permit advancement past an intra-SCC call only when its callee already has
   `MayReturn` and the call is not explicitly non-returning.
3. If a `ret` is reachable, add `MayReturn(F)`.
4. Repeat until no new facts are added.

Use only supported call and control-transfer semantics during this search. Then
add the corresponding call-to-continuation summary edges to the ancestry NFA.
The final summary relation, not temporary construction order, defines the NFA.

This avoids treating a syntactically present but unreachable `ret` after an
unconditional recursive call as evidence of normal return. A mutually recursive
cycle without a base return never obtains a returning summary.

These summaries are existential facts in the predicate-abstracted model. A callee
may return for some abstract path without returning for the actual arguments of
a given caller. Argument correlations, returned values, and changes to memory
are not summarized. A diagnostic may retain a summary witness, but no
path-sensitive witness representation is selected here.

## Supported and unsupported instructions

**Proposal:** The smallest first implementation supports a deliberately explicit
subset. Unsupported instructions must produce an incomplete/unsupported status;
they must not silently be treated as harmless fallthrough. The implemented
result type stores Unsupported plus ordered reasons and no graph.

| Instruction or case | Proposed initial treatment |
| --- | --- |
| Ordinary local instructions, including PHI, arithmetic, comparisons, GEP, alloca, load, and store | Epsilon advancement; values, aliasing, and memory behavior are not analyzed |
| Debug intrinsics | Retain their instruction provenance; epsilon advancement |
| `br`, `switch` | Follow all actual successors; no predicate filtering |
| `ret`, `unreachable` | Apply the exit/dead-end rules above |
| Ordinary direct intra-SCC `CallInst` | Labeled descent plus a justified normal-return summary |
| Explicitly non-returning direct call | No normal continuation summary |
| Ordinary calls carrying `tail` hints | No stronger semantic claim from the hint; ordinary supported-call rules apply |
| Direct calls outside the SCC, including external declarations | Initially unsupported unless a separately defined trusted call model is available; do not assume they return or have no effects |
| Unresolved indirect calls, aliases, pointer-cast callees | Initially unsupported; no new target resolution is introduced |
| Intrinsics other than the explicitly supported debug intrinsics | Require an explicit model/whitelist; do not assume all intrinsic effects are ordinary fallthrough |
| Internal recursive `invoke` | Deferred: normal and exceptional returns/unwinding require separate rules |
| `callbr`, `indirectbr`, EH pads and EH terminators, `resume` | Deferred until their control-transfer semantics are explicitly modeled |
| `musttail`, coroutine/nonlocal-control operations, or other special call semantics | Deferred rather than silently using ordinary call rules |

Ordinary memory instructions are supported only for control-path construction;
that does not establish their dependence semantics or concurrency behavior.
Additional unusual instructions and semantic attributes must be checked against
the supported subset before claiming complete coverage.

An outside incoming `invoke` is different from an internal recursive `invoke`:
the existing invocation record can select its callee's entry, but that mapping
does not model the caller's normal/unwind continuations or assert that the
invocation returns normally. The proposed initial ancestry constructor can
therefore retain that entry association without claiming EH support internally.

## Epsilon closures, acceptance, and determinization

**Proposal:** Let `E(X)` contain `X` and every state reachable from it using zero
or more epsilon edges, including justified normal-return summary edges.

Each function entry starts at `E({Entry(F)})`. For a DFA subset `Q` and call-site
symbol `c`:

```text
delta(Q, c) = E({r | some q in Q has q --c--> r})
```

Construct subsets reachable from every designated function entry. Use stable
instruction/state and symbol ordering when assigning DFA IDs. Missing
transitions can remain absent; adding an explicit empty rejecting sink is an
optional representation choice, not an extra semantic path.

For the initial ancestry recognizer, every actual instruction point is an
accepting NFA endpoint. Synthetic exits are not instruction endpoints. A DFA
state accepts when its subset contains at least one accepting instruction point.
Acceptance means potential endpoint reachability, not completion or termination.
The empty word therefore represents potential endpoints in the root activation;
longer words represent endpoints in recursive descendants.

Retain the complete NFA-member set for every DFA state, plus the associated
function, block, instruction, call-site, continuation, and synthetic-state
annotations. Epsilon-closure and determinization must not discard that data.

The implemented access automaton accepts for a LoadInst/StoreInst `R` exactly
when its subset contains `Before(R)`, not merely some instruction in `R`'s
block. This implements our correction to supplementary Algorithm 2's block-only
test. It copies the control DFA and metadata, replacing only acceptance, without
minimization or mutation of control. It recognizes ancestry reachability, not
addresses or memory equality. Invalid input and Unsupported are explicit,
graphless statuses; a valid unreachable R instead has a supported empty language.
All function entries are retained even with no incoming sites. Only loads/stores
are enumerated; general LLVM memory effects and reference pairs are not handled.

Subset membership records alternative possible endpoints. It does not prove
that all endpoints occurred together, encode their order, or recover their path
conditions. Avoid DFA minimization initially. Later minimization must preserve
endpoint annotations, not just the recognizer's accepting language.

## Precision and restrictions

| Property | Defensible claim for this proposal |
| --- | --- |
| Static call-site identity and local instruction order | Exact for the supported abstract control model |
| Association of a call with its continuation | Exact |
| Epsilon closure and subset construction | Exactly preserve the constructed NFA language |
| Branch feasibility, argument values, and cross-call predicate correlations | Overapproximated |
| Normal-return summaries | Existential abstract-CFG facts, not proofs for specific call arguments |
| Balanced chronological calls and returns | Not represented by this DFA |
| Tree-node position, address equality, or dynamic execution ordering | Not established |

Finite static CFG states do not prove regularity of exact chronological
call/return traces for unbounded recursion. Exact control-only chronological
matching needs a pushdown model, or a stated and enforced stack bound; exact
data-dependent feasibility additionally needs restrictions or separate analyses.
Neither a finite SCC decomposition nor determinization supplies those facts.

The paper's bounded-active-record and unbounded-depth descriptions need a
precise supported-program contract. This proposal does not assert that contract
has been established for the input. Unsupported constructs or incomplete
modeling must preserve uncertainty for future consumers; an empty or partial
graph must not silently justify `Independent`.

## Walkthrough: tree_sum

The current LLVM 10 fixture has both recursive calls in `if.end`: the left call,
then arithmetic and right-child preparation, then the right call. This is an IR
order observation, not a general C evaluation-order assumption.

Let `L` name the left call site and `R` the right call site for explanation. In
the actual alphabet they would be distinct instruction IDs, not proven
structural direction symbols.

The null/base-case branch reaches a `ret` without recursion. Abstract summary
analysis therefore establishes `MayReturn(tree_sum)`.

From the root entry:

1. Epsilon movement reaches root instructions, including the value load on the
   non-null branch.
2. The labeled `L` edge enters the left-child activation.
3. The left-call summary alternatively permits local movement after the
   completed left computation.
4. Ordered epsilon steps reach the right call.
5. The labeled `R` edge enters the right-child activation.
6. A right-call summary permits the remaining local computation and return.

Potential ancestry words include:

```text
epsilon : root activation
L       : left child
R       : right child
LR      : right child of the left child
```

`LR` does not mean that the root's left call completed before its right call
began. The latter is a chronological statement and requires separate reasoning.

For the fixed C demo, non-null nodes occur at `epsilon`, `L`, `R`, `LL`, and `LR`.
The proposed constructor is not specialized to those stack allocations. It
admits possible deeper chains and null activations, and cannot determine which
activations actually execute a node-value load without predicate/value analysis.

The two outside `main -> tree_sum` call sites select the same function-entry
state but retain different static invocation IDs. The separate `tree_increment`
SCC has its own graph and invocation collection. This design makes no conclusion
about interactions between those invocations or traversals.

## Walkthrough: mutual recursion

Consider the illustrative pair:

```c
void A(int n) { if (n > 0) B(n - 1); }
void B(int n) { if (n > 0) A(n - 1); }
```

Here `B` is understood to have a prior declaration. Let `a` be `A`'s call to `B`
and `b` be `B`'s call to `A`.

- An outside site targeting `A` selects `InitialByFunction[A]`.
- An outside site targeting `B` selects `InitialByFunction[B]`.
- From `A`, potential ancestry words alternate: `epsilon`, `a`, `ab`, `aba`, ...
- From `B`, they alternate: `epsilon`, `b`, `ba`, `bab`, ...

Both functions have a non-recursive branch to return, so both obtain normal
return summaries. Their caller continuations are reachable through summaries;
the actual value of `n` and its decrease are not tracked.

For our existing unconditional mutual-recursion fixture, each `ret` occurs after
a call to the other function, and neither function has a base return. The least
fixed point grants neither function a normal-return summary. Labeled descent
remains possible, but the post-call `ret` endpoints are unreachable. Merely
having a `ret` instruction in a function must not establish `MayReturn`.

## Departures from supplementary Algorithm 1

Every conceptual departure is listed below. The ancestry changes are now
implemented, including instruction-level access acceptance. None should
be presented as a literal transcription of the paper.

1. **Word semantics:** Define potential outstanding ancestry explicitly instead
   of conflating it with chronological control traces or proven tree paths.
2. **State granularity:** Replace basic-block-plus-call states with instruction
   program points and explicit synthetic normal exits.
3. **Multiple entries:** Replace the unspecified single SCC entry with a
   per-function initial-state map and outside invocation-to-callee association.
4. **Alphabet:** Use distinct static call-site IDs initially; defer semantic
   tree-direction mapping and any chronological event alphabet.
5. **Local order:** Remove block-entry fan-out to all recursive calls. Follow
   instruction order and actual terminator successors.
6. **Continuations:** Record the continuation of each call and add only
   justified call-to-continuation summary edges, not generic CFG bypass edges.
7. **Returns:** Add a least-fixed-point normal-return analysis. Do not add
   unrestricted callee-exit-to-caller edges or claim balanced trace recognition.
8. **Acceptance:** Supply the missing endpoint acceptance rule explicitly;
   acceptance does not mean successful whole-program termination.
9. **Normalization:** Express closure and subset construction directly with
   sets of original states and per-entry subsets, avoiding the pseudocode's
   unclear use of an epsilon-closure set as an ordinary single NFA state.
10. **Provenance:** Preserve full original-state membership and instruction
    annotations through determinization. Defer minimization.
11. **Supported subset:** Restrict initial control/call support and record
    unsupported status rather than asserting the pseudocode covers all LLVM
    behavior. Internal recursive `invoke`/unwinding is deferred.
12. **Precision contract:** Claim language equivalence only to the constructed
    abstract NFA, not exact concrete feasibility or general unbounded balanced
    call/return semantics.
13. **Access acceptance:** Replace supplementary Algorithm 2's block-only
    membership test with exact instruction-point membership. This is now
    implemented for loads/stores; it does not establish address languages.

The common retained operations are labeled recursive descent, ordinary epsilon
movement, epsilon closure, and subset construction. Their mathematical
normalization does not strengthen the semantics of the graph they normalize.

## Information for later K and H construction

**Paper:** `K` represents common-location candidates, while `H` represents
compatible ordered execution-instance pairs. The pipeline intersects them.

**Proposal:** This graph supplies useful inputs, but is not by itself either
relation and must not be treated as a proof of their semantic conditions.

| Retained information | Possible later use | Separate analysis still needed |
| --- | --- | --- |
| Instruction and access endpoint identity | Select potential access languages for `K`; identify statements for `H` | Which instructions are memory references and which candidate pairs include writes |
| Call-site ancestry words and callee identities | Describe abstract recursive contexts | Map call operands to structural directions/root identities; handle repeated call-site executions and non-tree structures |
| Per-function initial states and static outside invocation records | Preserve which entry each collected site targets | Dynamic invocation multiplicity, inter-invocation order, external/indirect entry coverage |
| Exact local instruction order and continuation association | Supply local sequencing information to `H` | Whole-execution order, sibling-subtree completion, coexistence, correlated branch feasibility, return values |
| Original-state subsets and branch/summary provenance | Retain alternative potential endpoints and abstract reachability evidence | Path-specific predicates and histories; subset membership alone does not establish joint occurrence |
| Normal-return summary availability | Explain abstract reachability after calls | Argument-sensitive termination/return behavior, exceptional unwinding, effects on values and memory |

For `K`, equality or intersection of call-site words is not yet memory equality.
An additional standalone structural-access builder now projects a COPY of a
supported access DFA under an explicit TreeModelConfig and declared tree
contract. Proper trees, unchanged designated child links, and disjoint node
storage are assumptions, not inferred helper properties. Configured selected
node forwarding becomes epsilon; ordinary configured child-field loads become
canonical field symbols. It builds an epsilon-NFA before determinization to
handle merged-symbol nondeterminism and forwarding cycles. Full layered source
provenance and separate terminal reference offset/width are retained. Direct
child-field writes conflict, but absence of detected writes does not prove shape
or topology stability. The production pipeline remains unchanged. Repeated node
visits, dynamic multiplicity/order, and root relationships across invocations are
unresolved; differing entry/invocation IDs do not establish disjoint roots. This
conditional projection alone does not compare locations. A separate standalone
`ConstructKDFA` now uses two such structural results under the additional
SameRoot declaration described below. It performs no dependence classification.
DescribeRecursivePointerArguments now separately records fixed pointer-parameter
actual/formal bindings at resolved intra-SCC calls. Caller arguments preserve
identity/index; pointer loads preserve instruction/ID, slot descriptions, address
spaces, and volatile/atomic metadata even with Unknown slots. Special parameter
passing is explicitly Unsupported. These records do not relabel the ancestry
alphabet or compose structural paths. A load's slot is not the child's address,
an alloca slot is local storage, and distinct loads are not merged into a stable
child edge. Different slots may contain the same pointer; no immutable fields,
disjoint subtrees, distinct roots, acyclic trees, or dynamic invocation identities
are assumed.
DescribeMemoryAccess now separately decomposes supported load/store pointers
into an LLVM argument/alloca/global base plus signed constant byte offset, using
the module DataLayout. Unsupported expressions yield Unknown. It performs no
descriptor comparisons or recursive argument/path mapping, so it does not by
itself supply ConstructKDFA common-location semantics. Different pointer
arguments may alias; static alloca sites have separate dynamic activation instances.
Promoting the tree's pointer spills exposes `%node` plus field offsets, while
describing a child-pointer field never resolves its loaded pointer as a new base.
The standalone synchronous product utility is implemented and reused by the
restricted structural `ConstructKDFA`; neither is called by the production
dependence pipeline. The generic product alone supplies no memory semantics.
It requires explicit named entries and compatible alphabet-namespace tokens.
Product states retain separate component DFA IDs, not merged NFA memberships.
Checked access adapters preserve unsupported/invalid statuses. Equal ancestry
words can access different fields/local objects; different call-site words can
access the same subtree. Neither empty nor nonempty ancestry intersection alone
establishes a memory-dependence result.
Different call sites can reach the same location, and one repeated site can
reach many locations. General root relationships, aliasing outside the declared
tree contract, and the paper's broader address-transducer discussion still
require separate semantics.

**Implemented restriction/proposal, not a rule established by the papers:**
`ConstructKDFA` now accepts two successful structural access results, one named
entry from each, and an explicit `RootComparisonContext`. Only a caller-declared
`SameRoot` relationship is supported; an unresolved relationship is Unknown with
no graph. Function/formal identity, entry names, and static invocation IDs do
not infer root equality or disjointness. Ancestor/descendant root relationships
are deferred. Node schema, address space, canonical field namespace, layout, and
the declared proper-tree/stable-link/disjoint-node assumptions must be compatible.
The context must also explicitly set `TreeContractCoversBothContexts = true`,
declaring that these assumptions hold jointly over both selected-entry contexts.
SameRoot and separately stable traversals cannot exclude changed links between
the traversals. Missing joint scope is graphless Unknown; the constructor never
infers a common epoch or cross-context topology stability.

The constructor compares widened half-open terminal byte intervals, retaining
their overlap separately from the path alphabet. For overlapping bytes it reuses
the reachable synchronous product on the selected structural entries. A product
word represents equal structural paths from the declared root plus overlapping
bytes in the resulting node. Widths and starting offsets may differ. Read/read
and self-pairs remain valid spatial comparisons; no dependence-specific filter
is applied.

Disjoint intervals produce a successful empty language by clearing acceptance
on a temporary operand copy before using the generic product. Disjoint path
languages likewise produce a successful empty language. These successes are
distinct from graphless Unknown, Unsupported, InvalidInput,
IncompatibleConfiguration, and ContractConflict results. The result retains
the root declaration, both full source graph snapshots and assumptions, selected
entry pair, separate product component IDs, and overlapping bytes. No source
graph is relabeled or mutated, and no minimization is performed.

This is a conditional common-location candidate construction, not concrete
joint feasibility or execution order. The graph explicitly records
`Precision = PredicateAbstractedStructuralPaths`. Proper-tree declarations
and their joint scope are not verified; neither
absence of detected topology writes nor successful construction proves the
contract. Repeated visits to one structural path retain no dynamic count or
ordering. No result is labeled dependent or independent. The production pipeline
does not enumerate pairs or invoke K.

For `H`, lexicographic ordering of ancestry words is not automatically program
execution order. Preorder, postorder, phase changes, calls in loops, and returns
all need explicit treatment. A prefix relationship alone does not decide whether
a parent's particular instruction executes before or after its descendant.
Call/continuation metadata is useful evidence, not a substitute for that analysis.

The unary ancestry language and a binary paired-execution relation will also
need a common encoding before a later intersection is meaningful. Pair-symbol
encoding, padding for unequal word lengths, and history representation remain
unselected. Existing `Unknown` support must carry unsupported or unresolved
semantics rather than silently converting them to independence.

## Smallest defensible first implementation and open decisions

Implemented ancestry scope is the corrected multi-entry epsilon-NFA,
normal-return summaries, and determinization with instruction provenance and
explicit supported/unsupported status. Separate standalone structural and K
helpers add conditional node-path/byte-overlap candidates under a declared tree
contract and common root. There are no concrete-feasibility, chronological-trace,
or dependence claims.

The current implementation resolves former decisions as follows:

1. Ancestry rather than chronology defines words.
2. Call-site instruction IDs form the ancestry alphabet; standalone structural
   mapping uses configured canonical child-field symbols under declared inputs.
3. The return helper defines supported coverage; unsupported SCCs have no graph.
4. Named per-function entries, endpoint provenance, and deterministic original
   state numbering are implemented as described above.
5. Instruction membership defines per-load/store ancestry access acceptance.
   Standalone K uses structural paths, separate byte overlap, and declared
   SameRoot; H, pair enumeration, and dependence classification are deferred.
6. Existential normal-return summaries justify local continuation edges only
   within this predicate-abstracted model.

Dynamic invocation identities, return-value reasoning, correlated feasibility,
balanced chronological behavior, general structural-address/root mapping, execution order,
and a binary-relation encoding remain separate unresolved semantic work. The
paper's program restrictions have not been established for arbitrary inputs.
