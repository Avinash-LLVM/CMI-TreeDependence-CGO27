# Interface-stage questions

The main paper's Algorithm 1 (page 8) is the pipeline; supplementary
Algorithms 1-6 are its internal operations. Method 5 is named
`ConstructDependenceDFA` consistently here. Instruction identifier assignment
and recursive-SCC detection, incoming-site collection, and the standalone
normal-return summary helper, recursive ancestry automaton, and per-load/store
ancestry access automata are implemented and called. Structural access building
and `ConstructKDFA`, local sequencing, raw-history Prefix/Returning validators,
and `ConstructHDFA` with typed pair encoding, plus `LiftCommonLocationToPairEncoding`
and `ConstructDependenceDFA` are reusable free helpers. CheckDependence and conditional
pair planning/reporting are also implemented. TreeDependenceIntegration now composes
these helpers only behind explicit opt-in configuration. Default output remains
Hello World; all modes preserve the IR. Final hazard classification remains open.

The declarations are in [HelloModule.cpp](HelloModule.cpp); shared types are in
[HelloModuleInterfaces.h](HelloModuleInterfaces.h). LLVM pointers are non-owning
and refer to the input module. Identifiers are analysis-side data, not IR
metadata. Control, access, structural access, and common-location types are
defined. H now has a standalone concrete graph/API; the legacy pass member is
not integrated. D now also has a standalone concrete graph/API; classification
remain unimplemented; explicit configured integration is implemented below.

| Affected method | Open question |
| --- | --- |
| `AssignInstructionIdentifiers` | Resolved: number every instruction, including debug intrinsics, from zero in module/function/block/instruction order. Keep IDs in an analysis-side map reset on each module. IDs use a 64-bit unsigned integer; no special exhaustion policy is implemented. |
| `IdentifyRecursiveSCCs` | Resolved: require legacy `CallGraphWrapperPass` and use LLVM's SCC iterator. Filter synthetic nodes and declarations; multiple defined functions imply recursion, while a singleton requires a self-edge. Sort members and components by module function order. Unresolved indirect calls can hide recursion, so absence is not proof of non-recursion or independence. Still open: how to resolve indirect targets and check the paper's recursion/regularity assumptions. |
| `CollectExternalIncomingCallSites` | Resolved: scan module/function/block/instruction order with `CallBase`, collecting direct `call`/`invoke` sites from outside the SCC to any member. Store site, caller, callee, and a per-SCC ID from zero. Retain an empty collection when no sites exist. Externally initiated calls and unresolved indirect calls are not represented. LLVM 10's `getCalledFunction()` is used without resolving aliases or pointer-cast callees. These are static-site IDs, not dynamic execution identities; dynamic invocation order, repeated executions, and root identity remain open. |
| `CollectMemoryReferences` | Are references restricted to loads/stores? How are atomics, memory intrinsics, and memory effects of calls represented? |
| `CollectCandidateDependencePairs` | Implemented standalone by PlanHazardPairs: every distinct unordered load/store pair involving a store, plus every store self-pair. Two strict directions for distinct references, one for self. Unknown addresses remain included. Effect/control coverage is explicit. Production enumeration remains unintegrated. |
| `ConstructRecursiveControlAutomaton` | Implemented ancestry model: Before(I)/exit points, call-site ID symbols, per-function entries/invocation associations, summary-based continuations, and provenance-preserving determinization. Unsupported SCCs have reasons and no graph. This does not establish exact chronology or concrete feasibility; directions/addresses and execution order remain unresolved. See CONTROL_AUTOMATON_DESIGN.md. |
| `ComputeNormalReturnSummary` | Implemented separately from automaton construction: least-fixed-point supported-path return facts, SCC-wide completeness, and ordered unsupported reasons. Predicates, argument correlations, effects, exceptions, and unsupported calls remain unresolved. NoReturnFact in an incomplete result is not negative evidence. See the parent README for the supported instruction subset. |
| `ConstructAccessAutomaton` | Implemented exact Before(R) membership for LoadInst/StoreInst, copying the control DFA and metadata without mutation or minimization. Unsupported/InvalidInput are distinct from valid empty languages. This is ancestry reachability, not memory addresses/equality; general LLVM memory effects remain outside the enumeration. |
| `DescribeMemoryAccess` | Implemented LoadInst/StoreInst symbolic base identity/category plus signed constant byte offset using target DataLayout, with explicit Unknown and InvalidInput. Loaded bases/dynamic indices/PHI/select/inttoptr/address-space changes remain unsupported. This is not alias comparison, concrete/object provenance, recursive argument mapping, or K; different arguments may alias and alloca sites have separate dynamic instances. |
| `DescribeRecursivePointerArguments` | Implemented static call/actual/formal bindings with full attributes; caller-argument identity or pointer-load identity plus source-slot description is retained, including Unknown slots. Special passing/calling semantics are explicitly Unsupported. Source slots are not loaded-child addresses; loads/slots are not merged into stable edges. No recursive path composition, ancestry relabeling, or structural-location equality is established. |
| `BuildStructuralAccessAutomaton` | Standalone copy/relabel/epsilon-NFA/determinization under explicitly declared proper-tree, stable-child-link, and disjoint-node-object assumptions. Configured schema/AS/selected formals/child-field namespace and DataLayout determine mappings. Terminal byte intervals stay separate; direct child-field stores conflict. Unknown/unsupported/incompatible results have no graph. Production ancestry/access graphs are unchanged; repeated visits, dynamic order/multiplicity, and cross-invocation roots remain unresolved. |
| `ConstructKDFA` | Implemented standalone for two successful compatible structural results, selected entries, an explicit SameRoot declaration, and TreeContractCoversBothContexts=true to scope all tree assumptions jointly across both contexts. Missing joint scope is Unknown: separate traversal stability does not rule out changes between traversals. Widened half-open byte intervals handle partial overlaps; the generic synchronous product intersects structural node paths. Both source provenance chains, root context, assumptions, entries, and overlapping bytes are retained. Successful empty byte/path intersections are distinct from graphless Unknown/Unsupported/InvalidInput/IncompatibleConfiguration/ContractConflict. Read/read and self-pairs are spatial inputs, not filtered. Graph precision explicitly remains PredicateAbstractedStructuralPaths. General root relationships, ancestor/descendant roots, aliasing outside the tree contract, dynamic multiplicity, and the paper's broader address-transducer semantics remain unresolved; no dependence classification follows. |
| `ConstructHDFA` | Implemented standalone under explicit SameDynamicInvocation and checked local acyclicity: original call histories, typed Sync/Fork/Left/Right encoding, one-path first-divergence order, residual left Returning and right Prefix constraints. Shared ancestors need not return. Exact source states, endpoint roles and local witnesses are retained. Unknown coverage/context is graphless. Concrete predicates, repeated local occurrences, cross-invocation order and combined dependence analysis remain unresolved; abstract acceptance is not a dependence witness. |
| `ConstructDependenceDFA` | Implemented standalone as the reachable synchronous H/lifted-K product over one exact typed pair namespace. Canonical source validation preserves roles, entries, raw bindings and provenance before any empty-language handling. H occurrence scope stays separate from spatial root/tree assumptions. Serialization acceptance is same-word conjunction; given-history acceptance searches a COMMON legal serialization in the product. Successful empty relations remain distinct from graphless failures. No read/write filtering, candidate enumeration or classification. |
| `LiftCommonLocationToPairEncoding` | Implemented standalone under the first-lift shared-mapping restriction, with exact pair/raw provenance, original K metadata and one pending child. Serialization acceptance is distinct from existential acceptance of a supplied history pair. K remains unchanged; wider unequal shared mappings remain unresolved; standalone H/lift composition into D is implemented. |
| `CheckDependence` | Implemented standalone finite reachability on a validated complete D: CandidateFound with decoded abstract certificate, NoCandidate after exhaustion, or explicit failure. Neither success is an unconditional hazard/independence label. Production selection/integration and final hazard interpretation remain unresolved. |

`DependenceResult` explicitly includes `Unknown`. Future dependence consumers
must preserve uncertainty: unsupported ancestry SCCs now have reasons and no
graph, and reachability on an incomplete model must not prove independence.
The ancestry alphabet remains static call-site instruction IDs. The separate
structural builder uses configured canonical child-field symbols under declared
tree assumptions; standalone K additionally requires a declared common root.
Chronological history, solvers, general root/address mapping, and binary
execution-relation encodings remain unresolved.

## Implemented local eligibility and path queries

`LocalSequencing.h/.cpp` implements only the standalone local layer.
`BuildLocalSequencingSummary(S, IDs)` reuses the existing normal-return helper
and requires complete coverage before exposing any SCC graph. It rejects all
intraprocedural CFG cycles, including unreachable cycles, as Unknown; call-graph
recursion is allowed. No existing production stage calls this helper.

The actual graph distinguishes Before(I), Executed(I), After(I), and a synthetic
normal exit. Calls start at Executed(C); only supported possible normal returns
permit completion to After(C), followed by the call's own continuation. There
are no recursive-descent edges. A noreturn function still has an allocated exit
point, but no normal-return edge can reach it. Instruction, edge, successor,
call/callee and continuation provenance are retained.

Reach stops at Before(X). Through requires Executed(R) then Executed(W),
strictly; ThroughCall requires After(C) then Executed(W). ReturnsThrough and
ReturnsThroughCall require their execution/completion milestone and normal exit
on the SAME entry-rooted path. True results retain one connected local edge
witness. Numeric IDs identify provenance and never determine order.

A successful query has an explicit Optional<bool>; false is an absent path in
the complete predicate-abstracted local model. Unknown/Unsupported/InvalidInput
have reasons and no Boolean answer or partial witness. Missing successful graph
coverage is Unknown. Invalid endpoints/functions/identifiers remain explicit.

The standalone raw-history validators below now consume this local layer.
Pair encoding, standalone ConstructHDFA and the standalone spatial lift consume
these helpers. Inference of dynamic invocation identity/order and dependence
classification remain PROPOSED. Observed validation belongs in
LAST_EXECUTION_REPORT.md, not in the proposed H examples.

## Implemented raw-history Prefix/Returning validators

`RawHistoryValidator.h/.cpp` implements `BuildRawHistoryValidator` for one
selected named function entry and one exact LoadInst/StoreInst X. It consumes
an eligible local summary plus consistent original control/access provenance.
It remains standalone and is reused by the opt-in configured adapter.

The alphabet is tagged: `Call(namespace, originalCallSymbol)` and `End(X)` are
different token kinds. End retains the instruction pointer, not a numeric ID.
`MakeRawCallSymbolNamespace` binds original call IDs to an immutable snapshot
of their original control graph. Validators and words share that namespace;
equal namespace labels or equal integers alone do not establish compatibility.
Each call edge retains its exact CallBase and original SymbolID for future
encoding. Forwarding consumes a real call token; two sites loading the same
child remain distinct raw symbols.

A state records `(current function, source access-DFA state, ended)`, with the
mode and target fixed by the graph. The initial state uses the selected entry
and its original source DFA initial state. Reachable states are interned breadth
first, consuming original call symbols in ascending order. Each call must have
the matching caller/callee and source transition. Prefix additionally requires
`Reach(F,C)` and may descend through a nonreturning call. Returning instead
requires `ReturnsThroughCall(F,C)` and continues in Returning mode. At End(X),
the current function must contain X and the source DFA must accept by exact
Before(X) membership. Prefix requires `Reach(F,X)`; Returning requires
`ReturnsThrough(F,X)`. A global MayReturn fact cannot replace either
endpoint-containing return requirement.

Only ended states accept. They have no outgoing edges, so every accepted word
has exactly one final End(X); an empty word, wrong endpoint, repeated endpoint,
or any trailing token rejects. Missing transitions reject within a successfully
built model. The finite construction does not enumerate executions or impose a
history-depth bound; cycles can accept arbitrarily long finite call histories.
State merging preserves a language, not the identity of one history or dynamic
execution. Local prerequisite witnesses and full source local/control/access
snapshots retain the provenance behind each edge.

Before exposing a graph, the builder validates exact source correspondence.
It reconstructs canonical local and control snapshots with the existing
builders and compares their topology, identifiers, return facts, named entries,
invocations and call metadata with the supplied originals. Access transitions,
full NFA membership and exact target acceptance must match the original control
graph. This intentionally requires the existing builders' original canonical
provenance; a separately renumbered or edited graph is not interchangeable
without consistent original builder provenance. A different instruction-ID
assignment used consistently by all source builders remains valid.
Reconstruction is finite validation work, not recursive execution enumeration.

Unknown/incomplete local coverage, unsupported instructions, invalid inputs and
incompatible namespaces have explicit statuses/reasons and no usable graph.
Local CFG cycles remain Unknown; recursive call-graph cycles remain eligible.
The LLVM module must remain alive and unchanged. Neither inputs nor LLVM IR are
modified. The supported model remains predicate-abstracted: unary acceptance
does not prove a concrete execution, establish a dynamic outer occurrence,
order two instances, or provide a dependence classification.

Run the focused validator suite with
`bash custom-passes/HelloModule/tests/run_raw_history_tests.sh`. Test-oracle
bounds and captured results belong in the execution report. No bounded oracle
can establish global absence merely by truncating exploration.

## Implemented standalone H and pair encoding

`PairHistoryEncoding.h/.cpp` provides an immutable typed pair-symbol table and
encoder/decoder. `PairSymbolID` is distinct from original call SymbolID; its
namespace owns the original raw-call namespace, exact R/W and Before(R/W), and
separate left/right endpoint roles even when R=W. It is also distinct from any
canonical child-field namespace. The stable table contains Sync calls, all legal
Fork combinations except Fork(C,C), and one-sided suffix items. Table creation
is quadratic in the number of original call sites; no implicit structural
projection or numeric ordering interpretation is made.

`EncodeHistoryPair` consumes two exact terminal raw words, emits their maximal
common call prefix as Sync, then exactly one Fork. Its optional schedule selects
any complete Left/Right interleaving of the residual items; the default drains
left then right. `DecodePairWord` validates grammar and recovers the original
words. It does not test execution order or feasibility. Wrong-role endpoints,
repeated Fork/Sync after Fork, advancement after an endpoint, missing endpoints
and unknown token IDs are rejected. Namespace factory methods cannot represent
Fork(C,C) or a wrong-role endpoint. Endpoints remain distinct from call IDs.

`ControlCompatibilityAutomaton.h/.cpp` implements the standalone free function
`hello_module::ConstructHDFA`. The production pass's old member declaration is
not wired into any pipeline. `DynamicInvocationContext::sameInvocation(F, text)`
explicitly declares one arbitrary but fixed outer occurrence with entry F and
retains an opaque occurrence identity. It does not discover an occurrence from
static incoming sites, SameRoot, names or argument identities. Unresolved,
different or mismatched-entry contexts return graphless Unknown. The selected
entries, exact access endpoints and compatible shared raw namespace must match
the original checked local/control/access provenance.

The deterministic graph's Shared states retain the two separate Prefix raw
state IDs; Split retains a left Returning residual and right Prefix residual.
Raw states retain their current functions and source DFA states/membership.
Shared Sync uses Prefix reachability only. Fork applies the four rules in
Section 5 with Through/ThroughCall on ONE local path and exact source-domain
checks. Numeric state/instruction IDs do not establish order. The graph retains
local edge witnesses, both source provenance chains, context and pair namespace.
It is already deterministic over the typed table, so no subset construction or
minimization is needed. A state is not a selected execution history.

The narrow `BuildReturningRawHistoryResiduals(Prefix)` extension revalidates a
Prefix graph, preserves ALL its state IDs and source states, and restricts each
outgoing call/end edge with ReturnsThroughCall/ReturnsThrough. It deliberately
retains states unreachable from the outer Returning initial state. At a left
call divergence H starts at that call's actual callee residual; it does not
restart from the outer entry or require the entire left word to be Returning.
If the left endpoint was consumed at Fork, it is already done and requires no
Returning suffix. Shared ancestors and the whole outer invocation need not
return. This permits both observations inside a nonreturning shared subtree or
before an unavoidable nonreturning outer tail.

Only Split states with both exact endpoints consumed accept, and neither side
can advance after ending. Split transitions modify only their selected side;
all legal suffix serializations of one decoded pair have the same H answer.
Serialization order is not execution chronology. Finite reachable-state BFS
supports unbounded finite histories and forwarding cycles without depth bounds.
Unknown/incomplete/unsupported input produces reasons and no usable graph;
valid missing transitions are negative facts only in the complete stated model.

The result is `SupportedPredicateAbstractModel`: it recognizes potential ordered
instance pairs under the declared occurrence and supported control abstraction.
It is not a concrete witness or a dependence result. The standalone K lift below
is implemented, as is the standalone H/lift product D. Pair selection and
classification remain unimplemented. Tests and actual captured results are
recorded separately in LAST_EXECUTION_REPORT.md.

## Implemented standalone D: abstract ordered common-location candidates

`DependenceAutomaton.h/.cpp` implements the free `ConstructDependenceDFA(H,
Spatial)` API. `Spatial` must be a successful LiftedCommonLocationResult, never
unary K. The old unused pass declaration now names this same operand type; it
still has no body/call, and production behavior is unchanged.

`DependenceValidation.h/.cpp` reconstructs canonical H and lifted graphs from
retained current LLVM/local/control/access/structural/K snapshots. Exact pair
namespace identity and token interpretation, endpoint roles, references,
selected entries, raw source bindings, local witnesses, return residuals and
structural mappings must agree. Validation precedes construction even when
one operand is empty. Failed status/graph availability and invalid provenance
produce explicit graphless failures, never successful empty operands.

H's SameDynamicInvocation is the occurrence authority, copied separately into
`Occurrence`. SpatialSource preserves SameRoot, the joint tree contract, byte
overlap, spatial precision and K selected-entry metadata. The lift's optional
binding context may be absent; if present it must identify H's exact declared
occurrence. Root equality/static incoming-site IDs never supply this context.

D states retain separate `(HStateID, LiftStateID)` components and snapshots of
both complete sources; they do not merge source memberships. The initial state
is their selected initial pair. Breadth-first traversal in ascending pair-symbol
order adds only equal-symbol transitions present in both operands. A state
accepts iff both components accept. No minimization or depth bound is applied.
All ordering/spatial precision tags and conditional assumptions remain visible.

`acceptsSerialization(z)` equals H(z) AND Lift(K)(z) for that SAME encoded word.
`acceptsPair(hR,hW)` reuses the internal `PairWordSearch.h` shuffle search also
used by the lift: validate exact supplied words; follow their forced maximal
Sync/Fork prefix; explore finite `(left position,right position,D state)` suffix
configurations. Acceptance is existential over a COMMON legal serialization,
not a conjunction of two independent existential queries. A returned witness is
only an accepted encoding. No other histories are enumerated and no recursion
cutoff is used. Backpressure can reject a default serialization while another
common legal serialization accepts.

The status is `SupportedAbstractCandidateRelation`, with
`PredicateAbstractedOrderedCommonLocations` precision. A successful graph may
have no accepting states. This means only that the conditional abstract relation
is empty; it is not an independence classification. Read/read pairs and ordered
different-history self-pairs remain valid construction inputs. The standalone CheckDependence below checks only relation emptiness; no
concrete feasibility claim is implemented. Configured planning/integration is
provided by the adapter described below. Source LLVM objects must remain alive and unchanged;
canonical validation intentionally rejects edited/renumbered snapshots rather
than trying to prove representation equivalence. Tests/results belong in the
execution report, not this semantic specification.

## Preserved H specification and implementation status

The complete semantic specification below is preserved from the H design.
Eligibility/local sequencing, unary validators, explicit dynamic query context,
typed pair encoding/decoder and standalone H in Sections 3–6 are implemented
as described above. Section 8's restricted standalone K lift is also implemented;
The H/lift product D and explicit configured integration are implemented;
final classification remains PROPOSED. The unary call/endpoint alphabet
and implemented pair alphabet remain distinct. The original walkthroughs below
are preserved design expectations, not a record of tests actually run. Implementation status and observed validation are recorded separately
from the preserved proposal.

## 1. Sources, existing implementation, and paper gaps

Sources read:

- Main paper: [A Decidable Dependence Analysis for Parallelizing Pointer-Chasing
  Recursive Tree Programs](</home/avinash/Desktop/llvm-10/papers/Decidable Dependence Analysis.pdf>).
  The actual local filename is `Decidable Dependence Analysis.pdf`; there is no
  `MainPaper.pdf` in the inspected papers directory. Relevant pages are 2-9,
  especially Sections 2.1-2.3, 3.1-3.4 and main Algorithm 1 on page 8.
- [Supplementary algorithms](/home/avinash/Desktop/llvm-10/papers/Algorithms.pdf),
  Algorithms 1-6, particularly Algorithm 4 on page 3 and Algorithm 5 on page 4.
  Supplement numbering restarts at 1; it is distinct from the main pipeline.
- Current control/access/structural/K interfaces and implementation, plus the
  previous design report. Its historical inspection log is not part of this
  preserved semantic specification; current local/validator status is recorded above.

### What the PDFs specify

| Source | Stated rule or claim | Consequence for this design |
| --- | --- | --- |
| Main pp. 2-4, Sections 2.1-2.2 | Calls create activations and returns resume the unique caller continuation. Control words include calls, visits, returns and sibling exploration. | This is a chronological/pushdown description, unlike our implemented outstanding-call ancestry. Explicitly distinguish them. |
| Main p. 4, Section 2.3; p. 5, Theorem 3.2 | SCC-boundedness bounds simultaneously active records per SCC by a finite constant B_S; the regularity proof uses this bound. Nearby text also discusses unbounded recursion depth. | Finite CFGs/SCC decomposition do not establish that bound. Do not silently assume it or use that theorem as a proof for arbitrary balanced traces. |
| Main p. 5, lines 493-505 | An automaton state does not identify a unique dynamic instance; the word preserves history. | A DFA state or NFA membership set is not an instance/history. |
| Main p. 6, Section 3.2 | IV=(i,t,s); projection drops program-position information; traversal order is lexicographic with proper-prefix-first. A standard convolution encoding of word pairs is mentioned. | The intended pair relation is acknowledged, but projected node paths cannot distinguish repeated visits or automatically order postorder/phase events. |
| Main p. 7, Section 3.3 | H contains jointly occurring instances respecting call structure, order and invocation context. | Independent endpoint reachability is insufficient. |
| Main p. 8, pipeline lines 841-848 | An incoming static call site C receives an invocation identifier i. | This does not identify a repeated dynamic execution of C. |
| Main pp. 7-8 | K uses common structural paths; D=H intersect K. Acceptance is discussed as a witness. | Our K also requires byte overlap and declared root/tree conditions; abstract acceptance is not a concrete witness. |
| Main p. 9, lines 945-956 and 975-983 | A recursive call site inside a loop executes repeatedly; other examples merge multiple call-site paths into states. | Rejecting CFG repetition initially is a restriction of our implementation, not an assumption already made by the paper. |

Supplementary Algorithm 4 leaves these coding questions unresolved:

1. `PathCondition`, `PathConditionAfter`, `Feasible`, `IterationVector` and
   `ExecutionOrder` have no adequate representation/algorithm/Unknown policy.
   A single state may summarize incompatible histories and predicates.
2. The loops take transitions labeled dR and dW but insert an edge labeled d,
   which is undefined. Algorithm 5 assumes H and K have identical labels.
3. Both sides advance together, with no padding, endpoint markers, one-sided
   motion, or rule for erased forwarding and unequal history lengths.
4. `IterationVector(i,R,q)` cannot recover a unique history from q. Static outer
   call-site IDs do not recover dynamic occurrences either.
5. Every invocation uses one Atr initial state; multi-entry SCC associations
   are not expressed. The initial state is later a SET despite the DFA terminology.
6. Exact endpoint membership and same-execution coexistence are not specified.
7. The final `H[R,W] <- HStates` is ambiguous if interpreted as replacing the
   graph, rather than assigning its state collection.

### Existing code, confirmed by source inspection

- Instruction IDs identify static LLVM instructions. Incoming invocation IDs
  identify static direct outside call/invoke sites, not executions of those sites.
- Control words are outstanding intra-SCC call-site ancestry. Local instructions
  and CFG edges are epsilon; continuations use possible-normal-return summaries.
  Before(I), function entries/exits, calls and continuations retain provenance.
  This graph is not a balanced chronological execution recognizer.
- Access DFAs accept by exact Before(R) membership. Structural projection copies
  an access DFA, maps each call to a child-field symbol or forwarding epsilon,
  and determinizes. Full source graphs/mappings survive, but the projected word
  itself has lost original call identities and forwarding counts.
- K is a unary common structural-path product, plus a separate half-open overlap
  byte interval. It requires compatible configurations, SameRoot and explicit
  TreeContractCoversBothContexts. It records PredicateAbstractedStructuralPaths.
  Read/read and self-pairs are retained. Successful emptiness is distinct from
  graphless uncertainty/failure. None of this establishes invocation identity.
- The legacy pass member still has its unused early declaration taking control,
  static incoming records, R and W. The standalone H API now separately supplies
  checked local/access inputs, selected entries, original namespaces, explicit
  dynamic context and pair encoding. The production pipeline does not call H.

## 2. Execution-instance identity and contexts

For one actual execution, use an instance coordinate:

    E = (alpha, h, R)
    h = c1 c2 ... cn

Here alpha is ONE dynamic outer SCC-entry occurrence; h is the ordered stack of
static recursive call-site identities leading to the activation containing R;
R is the exact LLVM instruction. h is not the chronological sequence of every
call made so far: a completed sibling call is absent from the current ancestry.
Its contribution to order is recovered from caller CFG/continuation structure.

With acyclic intraprocedural CFGs, each static instruction/call executes at most
once per activation. Therefore (alpha,h,R) identifies at most one occurrence
within a fixed execution. Across alternative executions, the same coordinate
can be feasible under different choices; the query is existential over those
choices. A coordinate alone is not an input valuation or a concrete trace.

The structural location is a separate projection mu(h). Distinct histories can
have equal projections; forwarding can make h arbitrarily long while mu(h) is
empty. A recursive occurrence c,c,c at successive depths has history ccc, not
one reused static instance. Conversely, a CFG loop can create TWO sibling
activations with the same h=c; the simple coordinate then ceases to be unique.

Proposed `ExecutionPairContext` (conceptual types, not declarations added now):

- Relation: `SameDynamicInvocation` or `UnresolvedOrDifferent` initially.
- An opaque occurrence-scope token alpha and a declaration/evidence record that
  both operands refer to that same occurrence. A useful compile-time query is
  universally scoped to an arbitrary but fixed invocation alpha, with existential
  abstract paths within it. The token is not synthesized from an integer site ID.
- The actual selected entry function and each operand's corresponding named
  entry; optional static outside-call provenance remains separate metadata.
- Sequential synchronous-call execution model; no concurrent interleaving,
  callbacks/re-entry, coroutine suspension or exceptional return semantics.

Do not enumerate dynamic alpha values. A query explicitly selects one scope.
Same occurrence must enter the same function on both tracks. Contradictory
SameDynamicInvocation entry bindings are invalid input; unresolved/different
occurrences or required cross-entry/cross-SCC chronology return Unknown in v1.

SameRoot is a DIFFERENT relation about root node identity. It neither supplies
alpha nor orders alpha and beta. H alone need not assume equal roots. A later
H/K combination must retain BOTH the invocation context and K's root/tree
context. In particular, K candidates between tree_sum and tree_increment do
not give H an order: these are distinct SCC-entry occurrences, outside v1's
same-occurrence scope, even though main visibly calls them in sequence. A future
caller-context analysis must establish that chronology and its dynamic scope.

An outer call inside a loop may be analyzed conditionally for one explicitly
selected same occurrence alpha. This says nothing about different iterations
alpha_j and alpha_k. Without that explicit scope, return Unknown. Same static
call-site ID cannot authorize comparing or ordering the iterations.

## 3. Supported control model and explicit exclusions

Proposed first supported scope:

1. Both reference histories start at the same selected function of one SCC and
   the same explicitly declared dynamic outer occurrence. Both R and W are exact
   LoadInst/StoreInst references with valid current source provenance.
2. Every participating function has an acyclic INTRAPROCEDURAL CFG, considering
   every ordinary CFG successor, including irreducible cycles. Do not mistake
   call-graph recursion for a local CFG loop. For the first eligibility check,
   conservatively reject any local CFG cycle, including unreachable cycles.
3. Existing normal-return completeness must be Complete, and the current
   supported instruction/call rules apply: ordinary direct intra-SCC CallInst,
   ordinary local instructions/debug intrinsics, br/switch/ret/unreachable, and
   supported noreturn barriers. Respect call AND callee noreturn attributes.
4. Calls are sequential with their unique normal continuations. EH/invoke within
   the SCC, callbr, musttail, returns_twice, operand bundles, unresolved callees,
   unsupported intrinsics and unsupported outside calls stay unsupported under
   the existing helper's rules. No assumed expansion of that subset.
5. Unbounded recursive depth and mutual recursion are allowed. Forwarding is
   retained in raw histories and supported by the pair encoding below. Proper
   tree shape does not imply termination of forwarding recursion.

CFG loops return Unknown with a repetition reason, not an empty language. This
includes loops with apparently constant trip counts: no automatic unrolling or
bounded fallback is proposed. Repeated outer occurrences with unresolved
identity/order likewise return Unknown. Missing summaries/provenance and
unsupported transfers must not provide a usable partial H.

This model describes finite prefixes containing both observed events, possibly
of a nonterminating abstract execution. It does NOT require the whole outer
invocation to return after W. It requires normal returns only where necessary
to reach a later observation outside an earlier activation. Restricting the query
to fully terminating traversals would be a different, explicitly selected mode.

## 4. Local sequencing and return-compatible histories

Implementation status: the local queries and unary Prefix/Returning rules in
this section are implemented standalone. H and the H/lift product D that consume
them are also standalone implementations. The preceding implementation notes specify the actual
Before/Executed/After points and the typed raw-token API.

Build a read-only local summary graph G_F for each function from LLVM instruction
order and real CFG successors. States are Before(I) and a normal exit. Ordinary
instructions use their actual next instruction; terminators follow supported CFG
edges. A recursive call can be crossed locally ONLY through its own continuation
when the complete existing normal-return result says its callee may return and
neither call nor callee is noreturn. These local edges summarize completion of
that call. They are distinct from descending into its callee as a history token.
A noreturn call can still contain an observed descendant before divergence;
it simply has no normal continuation. A noreturn function has no normal exit.

No comparison of instruction IDs, block allocation order or state numbers is an
execution-order test. IDs identify objects and stabilize diagnostics only.
Within a block use linked instruction positions; across blocks use a path in G_F.
For endpoints, distinguish Before(R), execution of R, and its following position.

Compute finite path queries, with milestone positions in the specified order:

- `Reach(F,x)`: entry reaches the instruction x.
- `Through(F,x,y)`: ONE local path from entry executes x and then reaches y.
- `ThroughCall(F,c,y)`: entry reaches c, the marked call normally completes at
  its associated continuation, then the same local path reaches y.
- `ReturnsThrough(F,R)`: one path entry -> R -> normal exit.
- `ReturnsThroughCall(F,c)`: one local context entry -> c -> continuation(c)
  -> normal exit, with c required to return.

A finite product of G_F with a small milestone-progress flag computes these
facts; acyclicity makes the once-per-activation interpretation clear. Store
original instruction/edge/call-continuation provenance for explanations. This
is not enumeration of complete recursive executions. Branch predicates are
abstracted as described in Section 10.

Use two unary RAW-HISTORY validators, parameterized by target reference X:

| Validator | On next call token c in current function F | On endpoint EndX |
| --- | --- | --- |
| Prefix_X(F) | Require Reach(F,c); descend to Prefix_X(callee(c)). The selected call need not return. | Require X belongs to F and entry reaches/executed X. |
| Returning_X(F) | Require ReturnsThroughCall(F,c), allowed normal return at c, and descend to Returning_X(callee(c)). | Require X belongs to F and ReturnsThrough(F,X). |

Other calls crossed while satisfying a local path need complete possible-return
summaries. The selected callee in Returning mode must ALSO satisfy its own
endpoint-containing Returning history; a global MayReturn fact alone cannot
supply that condition. Each consumed call is a token of the accepted word, so
this recursive definition has finitely many validator states (mode,function)
while accepting unbounded finite histories.

Counterexample requiring this refinement:

    A(): b: B(); W; return;
    B(): if (base) return;
         R;
         a: A();              // A and B form one recursive SCC
         unreachable;

MayReturn(B) is true through the base branch, and R is reachable. Nevertheless,
R in the marked b activation cannot be followed by that activation returning
and reaching W in its caller A. The query R[b] before W[eps] must reject.
(An inner W at history ba is a different instance and may follow R[b].)
Prefix_R may accept, but Returning_R in B must reject. Combining two independent
facts would be unsound for joint abstract occurrence. Similarly, a syntactic ret after an
unconditional recursive cycle cannot justify a continuation without a return fact.

For each side also track its unchanged source access DFA state, consuming raw
call tokens and requiring exact Before(X) acceptance at EndX. This preserves
source provenance/domain checking; it does not replace the local coexistence
and Returning checks or turn DFA membership into a history.

## 5. First-divergence ordering rule

Two histories in the same invocation have a maximal identical raw-call prefix.
While both descend through that prefix, they name the same activation at each
level. At the first differing next item, use the following rules in their last
shared activation F. The intended strict direction is LEFT/R before RIGHT/W.

| First differing next items | Required local context | Residual validators |
| --- | --- | --- |
| Calls cL and cR, with cL != cR | One path entry -> cL -> its normal continuation -> cR. | Left enters Returning_R(callee(cL)); right enters Prefix_W(callee(cR)). |
| EndR and call cR | One path executes R before reaching cR. | Left done; right Prefix_W(callee(cR)). |
| Call cL and EndW | One path completes cL, then executes W. | Left Returning_R(callee(cL)); right done. |
| EndR and EndW | One path executes R strictly before W in F. | Both done. |

If both next calls are the SAME static c, this is still shared ancestry: descend
together without deciding order. Do not split that same call into two dynamic
siblings; absence of CFG loops is what makes this valid. If R=W and histories
are equal, the endpoint pair is the SAME occurrence and fails strict order.
Self-reference queries can still succeed for different histories.

After a true divergence, the two suffix activations are different. The earlier
call subtree must contain R AND return; the later subtree only needs a prefix
through W. Independent suffix choices are valid in the chosen data-abstracted
model because all necessary shared-frame ordering/coexistence has already been
checked at the divergence. This is not independence of their data values.

This covers pre-, mid- and post-call statements without assigning L/R a temporal
order. A parent's P can precede a descendant, while the SAME parent's Q follows
that descendant. Multiple traversal phases are ordered by their actual call
positions and continuations. Postorder is not obtained by blindly sorting node
paths or treating every prefix as earlier.

## 6. Concrete H encoding and automaton

Let C be the finite namespace of original intra-SCC static call-site symbols,
qualified by the module/control snapshot. For the fixed query R,W define distinct
endpoint tokens EndR (left) and EndW (right). They carry the exact reference
identity/Before provenance; even R=W has two typed endpoint roles.

Use this finite TAGGED PAIR alphabet A_pair:

    Sync(c)                   c in C
    Fork(x,y)                 x in C union {EndR}, y in C union {EndW}
    Left(x)                   x in C union {EndR}
    Right(y)                  y in C union {EndW}

Fork(c,c) is forbidden for two identical call tokens. There is no no-op/gap token
and no all-gap transition. Endpoint markers are consumed exactly once per side.

A well-formed word consists of:

1. Zero or more Sync tokens encoding the maximal common RAW call prefix.
2. Exactly one Fork token consuming the first unequal calls, call/endpoint, or
   the two endpoints when the call histories end together.
3. Zero or more Left/Right tokens interleaving the residual suffixes, preserving
   each side's own token order, until both endpoints have been consumed.
   No token may advance a side after its endpoint. No Sync or Fork may follow
   the first Fork.

Decode Sync(c) to c on both tracks; Fork consumes its two items; Left/Right consume
only their respective item. Remove terminal markers to obtain (hR,hW). A word
therefore identifies exactly one pair of histories/endpoints. Several suffix
interleavings can encode the same pair. Accepted PAIRS use existential encoded-
word semantics. This deliberate choice is NOT standard end-padded convolution
and is NOT a chronological schedule: a Right token appearing before a Left token
in the serialized suffix does not say the W event happened first.

### States and initial configuration

For a fixed query/context, semantic states contain:

    phase = Shared | Split
    Shared: current common function F
    Split: left Returning_R/current-function or Done;
           right Prefix_W/current-function or Done
    qR, qW = separate original raw access-DFA states
    endedR, endedW

Selected entry functions/names, references, dynamic scope alpha, precision tag,
source graphs and encoding namespace remain immutable result metadata, rather
than being inferred from state numbers. A query has one designated initial
configuration: Shared(entryFunction), source qR/qW from the selected entries,
neither endpoint ended. It is not initially accepting, even when unary K accepts
epsilon. Several explicitly selected query contexts would have distinct named
entries; do not implicitly form a Cartesian product of static incoming IDs.

### Transitions

- Shared + Sync(c): require Reach(F,c), validate both source DFA c transitions,
  then update both raw states and move Shared to callee(c). No call return is
  required because both observations are inside this call subtree.
- Shared + Fork(x,y): apply exactly the matching row of Section 5, validate/update
  both raw DFA states for call items, validate Before(R/W) for endpoint items,
  then create the prescribed Split modes/Done flags.
- Split + Left(call c): apply Returning_R's call rule and update ONLY qR.
  Split + Right(call c): apply Prefix_W's call rule and update ONLY qW.
- Split + Left(EndR) / Right(EndW): apply that side's endpoint rule, verify its
  original access acceptance, then mark the side Done. Other side unchanged.
- Missing local facts, invalid grammar or missing raw DFA edges reject that word
  in a COMPLETE supported model. Missing analysis coverage instead fails the
  construction with Unknown/Unsupported, not a missing-edge approximation.

Acceptance: after exactly one Fork, both sides are Done and all required local,
Returning, raw-domain and strict-order checks succeeded. No unfinished history
is accepting. A finite set of states/symbols suffices: function/control sets,
validator modes, DFA states and endpoint flags are finite; history length is in
the input word, not a counter stored in the state.

The semantic transition system can be built as an NFA using existing utilities
and determinized if necessary. Retain each deterministic state's full semantic
state membership and both source-state provenance chains, but never treat that
membership as a chosen history. Use stable typed-symbol enumeration for output;
no minimization is needed. H's numeric SymbolIDs live in a NEW shared pair-
encoding namespace, distinct from original call and canonical child namespaces.

### Why this abstraction has a finite justification

Under the stated loop-free local model, induction on the two histories shows:
common call prefixes denote a common activation; the first divergence selects
one finite local context; Returning constrains every earlier outstanding frame
that must unwind; Prefix constrains the later suffix. Replacing other local
calls by COMPLETE existential normal-return summaries is justified in the
predicate-forgotten model. Conversely, an actual abstract execution prefix with
R before W induces exactly one of these divergence cases and valid suffixes.

This construction is now implemented for ordered pairs in that abstract model,
not a proof that all unbounded balanced chronological traces are regular. The
finite argument is specific to two instance histories, local acyclicity, the
shared-prefix decomposition and the chosen abstraction. Implementation should
validate these invariants before making even an abstract-model completeness claim.

## 7. Preserving histories after structural projection

Do NOT run H on only the structural DFA's state IDs/memberships. Use each
StructuralAccessGraph's retained SourceAccessDFA, Mappings, SourceControlPoints,
reference provenance, entries/invocations, plus the original control graph and
current LLVM local CFG. Those are the evidence needed to reconstruct the
original call alphabet and local summary graph.

For c1 and c2 loading the same child, mu(c1)=mu(c2)=L, but c1 != c2 in H.
Fork(c1,c2), not a single L token, preserves their distinction. For forwarding
f, mu(f)=epsilon, but Sync(f), Left(f) or Right(f) remain real tokens in A_pair.
Even if all these histories reach one deterministic state or membership set,
their pair WORDS remain different and decode to different instances.

A transition may have multiple local path/return explanations. Store their
provenance or a justified existential summary; never reconstruct a unique
PathCondition from the destination DFA state. If later predicates need more
history, they require a separate explicitly defined abstraction/domain.

## 8. Exact adaptation of unary K to the pair encoding

### Implemented adapter status and APIs

`LiftedCommonLocationAutomaton.h/.cpp` and internal `LiftValidation.h/.cpp`
implement this section's restricted spatial adapter. The primary overload takes
successful K, the exact left/right Prefix results and the PairEncodingNamespace
used by H. It requires no dynamic-invocation declaration: that is an H ordering
condition, not a spatial one. A convenience overload takes H as a binding carrier,
propagates failed H input explicitly, and extracts only its Prefix snapshots and
encoding. A successful empty H can yield a nonempty spatial lift. Neither H
transitions/acceptance nor Returning constraints are used for spatial pruning.

Validation reconstructs canonical Prefix sources, freshly describes recursive
pointer bindings under the current DataLayout, rebuilds each structural source
under its original configuration, and reconstructs K with its original entries
and root/tree declarations. It compares complete source state membership,
provenance, field layout, mappings/load metadata, terminal intervals, product
component IDs, selected entries, precision and overlap. Independently edited or
renumbered snapshots are not accepted as original builder provenance. Existing
ConstructKDFA is unchanged and does not acquire the adapter's mapping restriction.

The implementation conservatively checks equal projections for ALL original SCC
call symbols, including unreachable ones, before any empty-language handling.
A legitimate mapping mismatch returns Unknown with no graph, even if K itself
is successful and empty. It does not require identical NodeFormals identities
when the resulting projections agree. Failed upstream results retain explicit
status/reasons and no partial graph; valid empty K remains a successful empty
lift once validation and this restriction pass.

Lift states retain pair grammar phase, separate raw Prefix state IDs (and hence
current function/source-access DFA state and endpoint flags), the original K
product state, and one pending child. All original structural/K/raw graphs,
SameRoot, joint tree assumptions, byte overlap, precision and selected entries
are copied unchanged. The finite graph is deterministic over the exact shared
pair table, without minimization or a history-depth bound. Construction follows
the transition rules below. The initial state is never accepting merely because
K accepts epsilon; both typed endpoint roles must be consumed.

`acceptsSerialization(word)` answers only for that encoding. `acceptsPair(left,
right)` validates the two supplied exact raw words, follows their forced maximal
Sync/Fork prefix, then performs finite search over positions in those words and
lifted states to find a legal accepting suffix shuffle. It returns an explicit
status, optional Boolean, and one witness encoding when accepted. It imposes no
recursion bound and enumerates no other histories. One rejected arbitrary
schedule is never substituted for a negative pair answer. The binding H context,
when supplied, is retained only as provenance; no order/dependence conclusion is
introduced. The standalone H/lift product D is implemented; pair enumeration,
classification remain unimplemented; explicit configured integration is implemented below. Actual tests and bounds belong in LAST_EXECUTION_REPORT.md.


For each side let mu_X(c) be its retained mapping to one canonical child symbol
or epsilon. Its endpoint marker maps to epsilon. Existing K recognizes a unary
language L(K) of common node paths and separately retains the overlap bytes,
SameRoot and joint tree-contract assumptions.

The intended lifted spatial relation, restricted to valid source histories, is:

    decode(z) = (hR,hW)
    mu_R(hR) = mu_W(hW) = p
    p in L(K)

No ordering belongs in this lifting. The byte interval and all root/tree/precision
conditions are copied unchanged from K. It does not reinterpret an empty K or
invent a dynamic invocation relation.

### Additional first-lift restriction

The forced shared raw prefix must be structurally balanced: require
mu_R(c)=mu_W(c) for every call symbol allowed in Shared/Sync, conservatively all
shared SCC calls. A common selected node formal per participating function is a
simple sufficient configuration rule; explicitly compare the mappings too.

Existing standalone K does NOT require equal NodeFormals maps. Do not change it.
Pure control H can also remain valid without this restriction. But the FIRST
K-lift/combined representation returns graphless Unknown if this restriction
cannot be established. It must not return empty or silently strengthen K.

Reason: if the same raw c means child a on one side and epsilon on the other,
and raw d has the reverse meanings, shared history c^n d^n can have equal final
projections but unbounded intermediate lag. A forced Sync prefix plus a one-slot
buffer would otherwise discard valid pairs. Consistent mappings avoid that gap.

### Lifted state, transitions and acceptance

Construct a new automaton over EXACTLY A_pair, sharing H's encoding token/table.
Its state includes the well-formedness phase/endpoint flags, separate original
raw access states for endpoint-domain checks, existing K product state k, and:

    pending = None | Left(childSymbol) | Right(childSymbol)

Initial k is the selected unary K initial product state; pending=None; neither
side has ended; grammar is Shared. K's original component IDs/source provenance
and selected entry pair remain retained, not merged into H's provenance.

- Sync(c): equal epsilon mappings leave k unchanged. Equal child d advances k
  using its existing d transition. The prefix has no pending symbol. Validate
  the raw source-domain transitions on both sides.
- Fork(x,y): endpoints/forwarding contribute nothing structurally. If both items
  contribute equal child d, advance k on d. Different child symbols reject.
  If only one contributes a child, store that side/symbol in pending; neither
  contributes means no change. Apply grammar/domain/end checks.
- Tail token with epsilon structural contribution: preserve k and pending, while
  still consuming the actual history/endpoint token and updating its side.
- Tail child from side S with pending=None: set pending=S(d); do not advance k.
- Tail child d from the OPPOSITE pending side: require equality with the pending
  child, advance k on d, and clear pending.
- A second child from the same pending side, or a mismatching opposite child,
  rejects THAT SERIALIZATION. A missing K edge also rejects it.
- Accept only after both valid endpoints, pending=None, and k accepting in the
  ORIGINAL K. Root-path epsilon uses an endpoint-bearing encoded word such as
  Fork(EndR,EndW), not an empty H word.

Forwarding runs can be arbitrarily long: every forwarding token remains in the
pair word but creates no structural backlog. At Fork there is at most one
unmatched child. After Fork the two H suffix validators are independent. For
any equal-projection pair, choose a suffix interleaving that consumes the other
side's forwarding run and matching child before another child from the pending
side. Such an interleaving always exists when the final projected words agree.
H acceptance is invariant under these suffix interleavings. Therefore:

    exists z: z accepted by H and Lift(K), decode(z)=(hR,hW)

holds exactly for the supported abstract ordered pairs whose spatial coordinates
satisfy the supplied K. Some other serializations of that same pair may fail
Lift(K); a failed arbitrary serialization is NOT proof that the pair is rejected.
A pair-query/debug API must search existentially or use a matching-child serializer.

H and Lift(K) are ordinary finite automata on one finite encoded alphabet. Their
implemented reachable synchronous product retains strongly typed H/lift IDs and
pair symbols without converting them to the generic unary-symbol API. This is a justified encoding
adaptation, not an unqualified intersection of arbitrary rational transducers,
and not a direct product between H pair symbols and K child symbols. Keep the
underlying two relations and all separate assumptions visible in the combined
result. No dependence classification is implied by this design.

### Why ordinary synchronous history padding is insufficient here

With child call a and forwarding call f, mu(a)=A and mu(f)=epsilon. In ordinary
synchronous convolution, the regular slice (a,f)^n (f,a)^m has equal projected
paths exactly when n=m. That slice requires unbounded matching. Appending
endpoint markers does not solve it. Therefore a naive finite padded-history
DFA plus erasure is not a general solution. The tagged shared-prefix/Fork/
asynchronous-suffix encoding, its consistent shared mappings, and existential
serialization semantics are deliberate departures addressing this issue.

## 9. Walkthroughs and expected finite ordered pairs

These are hand-derived design examples and proposed test expectations. They
were NOT executed. Notation X[h] means instruction X at raw ancestry h within
one fixed alpha; epsilon denotes the outer activation. All listed strict pairs
are in trace order, never inferred from numeric IDs. Conditional branches and
finite tree choices stated in each example define the illustrative trace.

### A. Pre/mid/post around left and right calls

    visit(n): if (!n) return
              P(n)
              l: visit(n.left)
              M(n)
              r: visit(n.right)
              Q(n)
              return

For a root with two leaf children and null grandchildren, the endpoint trace is:

    P[eps], P[l], M[l], Q[l], M[eps], P[r], M[r], Q[r], Q[eps]

The full expected ordered set for these nine instances is every (T_i,T_j) with
i<j: 36 pairs; no diagonal or reverse pair. In particular:

- P[eps] precedes every child event and M[eps]/Q[eps].
- Q[l] precedes M[eps], every right-child event and Q[eps].
- M[eps] precedes P[r], M[r], Q[r] and Q[eps].
- Q[r] precedes Q[eps], although eps is a prefix of r as a node path.

P[eps] before P[l] uses Fork(EndP_left,l), then Right(EndP_right).
Q[l] before M[eps] uses Fork(l,EndM), then Left(EndQ) in Returning mode.
Q[l] before P[r] uses Fork(l,r), then endpoint suffixes; the left call must
return. Q[eps] before P[l] is rejected by the local continuation order.

If P/M/Q access the same byte interval of their current node, lifted K keeps
only same-node spatial pairs: P<M, P<Q, M<Q at each of the three nodes (9 pairs
from this trace). This is an explanatory ordered-spatial subset, not a dependence
classification. H alone also preserves the valid cross-node ordering pairs.

### B. Two distinct calls on the same child

Replace l/r above with a:visit(n.left) and b:visit(n.left). With one leaf child:

    P[eps], P[a], M[a], Q[a], M[eps], P[b], M[b], Q[b], Q[eps]

Again the trace's 36 forward pairs are the ordered set. For the two dynamic
occurrences of static P, H accepts (P[a],P[b]) and rejects its reverse.
Fork(a,b) preserves a!=b; mu(a)=mu(b)=L lets Lift(K) advance on L.
Similarly (Q[a],P[b]) is accepted if the first call returns, despite both events
having the SAME structural node path L. Projected state IDs cannot recover this
phase distinction. If a has no possible endpoint-containing normal return,
the later b/M[eps]/Q[eps] cases are rejected in the complete abstract model.

### C. Mutually exclusive branches

    if (choice) R(n); else W(n);
    c: visit(n.left);
    return;

Within one activation, the alternatives are R[eps] or W[eps], never both. Thus
(R[eps],W[eps]) and its reverse are rejected, even if unary access languages and
K independently accept eps and overlapping bytes. The same-frame local path
query cannot pass through both arms of the diamond.

Different activations may choose different branches. A finite trace R[eps],W[c]
is possible when the root takes the first arm and its child the second; its one
forward pair is accepted. Do not globally equate conditions in different frames.

For two SEPARATE correlated tests `if (b) R; if (!b) W`, the predicate-forgotten
CFG has a path through both. V1 retains an abstract candidate even if a stronger
scalar proof would rule it out. Unknown predicate feasibility is not false.

### D. Forwarding recursion, unequal histories and postorder

    F(n): P(n)
          if (stop) return
          f: F(n)             // unchanged selected node formal
          Q(n)
          return

A depth-two returning example (stop only in the third activation) has trace:

    P[eps], P[f], P[ff], Q[f], Q[eps]

All 10 forward pairs among these five events are expected; reverse/diagonal
pairs are not. All node projections are eps. In particular P[eps]<P[ff],
P[ff]<Q[f], Q[f]<Q[eps], and P[f]<P[ff] are retained. Different histories
of the same static P are NOT the same dynamic instance.

Encoding P[eps]<P[ff]:

    Fork(EndP_left,f), Right(f), Right(EndP_right)

The two history lengths are 0 and 2. No padding assumption or counter is needed;
all forwarding/end tokens stutter the unary K state, but remain distinct in H.
Q[f]<Q[eps] uses Fork(f,EndQ_right), Left(EndQ_left); Returning verifies the
left endpoint can finish before the outer Q. A mutually recursive forwarding
cycle uses its distinct call tokens in exactly the same way.

Without any base-return alternative, a pre-call P prefix may still occur at
arbitrary depths, but Q after an unconditional nonreturning cycle cannot occur.
The complete return summary blocks that continuation. Tree shape alone does
not supply a return fact. The report's finite trace does not claim the abstract
model accepts only these five instances across all choices/executions.

### E. A loop repeating one recursive call

Suppose a leaf executes T and returns, while its parent executes:

    for j = 0,1:
        B(n)
        c: visit(n.left)
        A(n)

The hand-derived finite trace is:

    B[eps,0], T[c#0], A[eps,0], B[eps,1], T[c#1], A[eps,1]

There are 15 forward pairs. In particular T[c#0]<T[c#1] visits the SAME child
at two distinct dynamic call executions. B and A also repeat in the same frame.
Our existing ancestry c and static reference ID collapse these occurrences;
replacing c#0/c#1 by c would lose identity and could lose self-dependences later.

V1 must return graphless Unknown(CFGRepetition) for this SCC, regardless of this
example's small bound. Do not choose one iteration, merge the occurrences, or
use bounded exploration as a production fallback. A future extension needs
local event/loop-occurrence histories and a new proved encoding/order model.

Similarly, repeated outer calls have alpha_0 and alpha_1, not a shared static
invocation ID. A concrete sequential trace may establish all earlier invocation
events before later ones, but v1's H cannot infer it from the existing records.
It returns Unknown for the cross-occurrence query. A separately scoped query
inside one arbitrary fixed alpha_j remains eligible.

## 10. Precision, feasibility and uncertainty

Exact finite operations in the proposed model:

- Decoding the two raw call histories/endpoints and retaining their identities.
- The once-per-activation property under checked local CFG acyclicity.
- Local instruction/CFG sequencing, unique normal continuations, and absence of
  a path through mutually exclusive arms of ONE branch in ONE activation.
- Normal-return least-fixed-point facts within the existing complete abstract
  call model, augmented by endpoint-containing Returning history constraints.
- Pair-language operations and structural matching under the explicit mapping
  restriction; K's unary language and separate overlap bytes remain unchanged.

Overapproximations/conditions:

- Branch/data predicates, argument/value correlations, pointer nullness, effects
  on later guards, concrete termination and actual tree contents are not solved.
- A local CFG edge is considered possible according to the same predicate-
  abstracted rules as the source analysis. Different calls may choose different
  abstract branches; shared frames must nevertheless follow ONE joint CFG path.
- SameDynamicInvocation is an explicit query condition, separate from SameRoot.
  Tree shape, joint topology stability and disjoint node objects remain declared
  assumptions for K, never properties proved by H.

Do NOT implement the paper's Feasible as a Boolean solver wrapper that maps
unknown/timeout to false. V1 has no scalar solver: unproved predicates remain
possible. If an optional later oracle is used, require ProvedImpossible /
MayBePossible (including Unknown) with evidence; only a sound impossibility
proof may prune. A resource limit or missing coverage must return Unknown with
reasons, not silently remove paths or emit an empty complete graph.

An accepted encoded word is an ABSTRACT ordered pair with spatial conditions
if combined with K. It is not an input, concrete memory execution, or dependence
witness. A rejected word might only be an invalid serialization; a pair query
uses existential serialization. Successful empty H or lifted intersection is
an empty relation in the COMPLETE stated conditional model, not an automatic
independence report. No dependence classification API is part of this stage.

## 11. Proposed interface changes and implementation sequence

Original conceptual interfaces (the concrete H API is now in
ControlCompatibilityAutomaton.h and the standalone lift API is in
LiftedCommonLocationAutomaton.h):

    ConstructHDFA(Control, AccessR, selectedEntryR,
                  AccessW, selectedEntryW,
                  CompleteReturnSummary, ExecutionPairContext,
                  PairEncodingNamespace)
        -> OrderedInstanceAutomatonResult

    LiftCommonLocationToPairEncoding(K, PairEncodingNamespace,
                                     verified raw-source mapping/domain bindings)
        -> LiftedSpatialAutomatonResult

- H result: SupportedPredicateAbstractModel / Unknown / Unsupported / InvalidInput,
  reasons, optional graph, exact refs/entries/context, local order/return provenance,
  separate source DFA states, explicit precision and checked restrictions.
- Lift result additionally preserves K's status distinctions, SameRoot/tree
  assumptions/byte overlap/source component IDs, and reports Unknown for the
  first adapter's incompatible shared-history mappings. Never invent a graph
  from failed upstream input.
- Encoding namespace owns the typed token table, call-identity namespace, R/W
  endpoint roles and source snapshot identity. H and the lift share the SAME
  table/token; identical integers in unrelated namespaces are not sufficient.
- Source LLVM objects must remain alive/unchanged. Validate selected entries,
  function associations and terminal provenance against current graphs.
- First use standalone tests only. No static incoming-site Cartesian-product
  enumeration, candidate-pair generation or production pipeline integration.

Implementation sequence and current status:

1. Local eligibility and G_F/milestone queries are implemented. Explicit dynamic
   pair context checks are implemented; context inference remains unresolved.
2. Unary Prefix/Returning validators and state-preserving Returning residuals
   are implemented. Typed pair encoding/decoding is separate from the raw API.
3. Shared/Fork/Split H is implemented standalone with deterministic numbering
   and local/source provenance; no production integration is performed.
4. The narrowly specified standalone K lift is implemented, retaining spatial
   metadata and existential serialization semantics.
5. Standalone D is implemented as the H/lifted-K product. Standalone
   CheckDependence checks relation emptiness with explicit conditional results.
   Pair enumeration, final hazard classification and production integration
   remain unimplemented.

Do not first implement Algorithm 4 literally and patch the undefined helpers
later: that would already choose an incorrect history/instance representation.

## 12. Proposed focused tests and independent oracles

This preserved checklist covers H and K-lifting tests; it is not
an execution log. Actual implemented tests and results are recorded separately. Fixtures
should use explicitly sequenced LLVM IR; for the tree demo, inspect the emitted
IR rather than infer operand evaluation
order from C's `+` expression. The current pass analyzes LLVM instruction order.

| Test | Independently expected result |
| --- | --- |
| Pre/mid/post three-node example | The nine-event trace in 9A gives exactly its 36 forward pairs; no diagonal/reverse. Same-node spatial subset has 9 pairs if all terminal intervals overlap. |
| Two same-child sites/phases | Trace 9B; P[a]<P[b] and Q[a]<P[b] retain distinct call histories but equal projected L. Reverses reject. |
| Diamond branches | R[eps] and W[eps] cannot coexist; across different activations branch outcomes may differ. |
| Repeated correlated guard | Candidate may remain under predicate abstraction; do not assert a concrete witness or silently prune unknown correlation. |
| Forwarding depth two | Trace 9D: 10 forward pairs; root K epsilon combines with nonempty pair encodings and unequal history lengths. |
| Mutual forwarding | Manually specify A/B local orders and a finite base-return trace; verify selected function threading, call identities and returns. |
| Endpoint-versus-global-return counterexample | MayReturn(B) and reachable R do not permit R[b] before caller W[eps] when no R-containing B execution returns. |
| Noreturn first call | Earlier pre-call events may occur; continuation/mid/second-call/post events cannot be justified. |
| Loop with repeated site/reference | Trace 9E explains 15 concrete forward pairs; constructor returns graphless Unknown rather than collapsing them. |
| Repeated outer calls | SameRoot/static ID is insufficient; cross-occurrence H Unknown. Explicit same-occurrence scope is retained. |
| Same static reference/equal history | Strict H rejects identical occurrence; different forwarding or repeated-phase histories may be ordered. |
| K partial/disjoint bytes and empty path | Keep existing K outcomes/overlap metadata; no new width-equality or read/write filter. Failed upstream inputs remain failures. |
| Mapping mismatch in forced Sync | Existing K can stay successful, but first lift returns graphless Unknown. Test the c/d complementary-erasure counterexample. |
| Serialization invariance | H accepts/rejects all well-formed suffix interleavings alike. Some fail the spatial buffer schedule, but every equal-projection eligible pair has a matching-child serialization. |
| IDs/layout enumeration scrambled | Reordering instruction-ID/state-number allocation cannot reverse order; CFG/linked positions, not numbers, determine answers. |
| Empty K root word | Fork(EndR,EndW) or forwarding-bearing pair words retain unary eps; H initial state itself is not a completed pair. |

Use an independent explicit recursive interpreter with actual activation records,
return continuations and event logs for small hand-chosen fixtures/inputs. Expected
pairs come from event positions in those logs, not from H's local summaries or
automaton state IDs. A separate independent decoder maps pair words to histories;
a byte/path oracle checks spatial equality separately. For abstract branch tests,
use an independent nondeterministic small-step interpreter with finite traces.

Bounded enumeration is ONLY a test oracle. Record truncation; never infer global
nonexistence from reaching a recursion/step bound. Compare all pairs for known
finite traces and carefully justified finite fixture domains, and test selected
negative pairs whose impossibility follows from explicit local structure. Do
not demand equality with concrete bounded traces when the production predicate
abstraction intentionally admits additional choices/instances. Test construction
immutability and source IR preservation later; no such execution is claimed here.

## 13. Departures, decisions and remaining open work

Departures from supplementary Algorithm 4 (items 1–6 and 8–10 are implemented
within standalone H; item 7 is now implemented as the restricted spatial lift):

1. Enrich (i,t,s) to dynamic scope plus original call history plus exact endpoint;
   retain structural t separately. Existing static site IDs keep their meaning.
2. Use selected per-function entries and one explicit dynamic query scope, not
   all pairs of static incoming records treated as dynamic invocation pairs.
3. Derive order from local paths and call/return continuations at the first
   history divergence, replacing unconditional structural lexicographic order.
4. Add endpoint-containing return constraints; do not use global MayReturn as
   a substitute for co-occurrence with a return.
5. Replace undefined d and lockstep transitions with the explicit tagged alphabet,
   endpoint protocol, one-sided suffix transitions and existential decoding.
6. Retain distinct histories after many-to-one structural projection; no unique
   IterationVector or PathCondition is reconstructed from a merged DFA state.
7. Lift K to the common pair encoding with explicit byte/root metadata and the
   shared-mapping restriction; do not intersect incomparable alphabets directly.
8. Use a declared predicate abstraction/Unknown policy instead of an unspecified
   Boolean feasibility decision; accepted abstract pairs are not concrete witnesses.
9. Disclose and check local-CFG-loop and outer-context restrictions. These exclude
   examples the paper intends to handle, including repeated loop calls.
10. Return an actual automaton with preserved states/transitions/entries/acceptance,
    not the ambiguous final replacement by a state set. No minimization needed.

The local-loop restriction, unary/residual validators, explicit same-occurrence
scope, tagged asynchronous pair encoding and H rules are now implemented under
the requested standalone scope. The K-lifting shared-mapping restriction and
spatial adapter and H/lift product D are also implemented standalone. These are corrections/restrictions relative to
the paper, not claims that the PDFs already specified the implementation. The
original design was read-only; status notes record the later implementation.

Remaining work outside the proposed first implementation:

- A sound dynamic caller-context/occurrence/order analysis for different outer
  invocations, loops in callers, callbacks and multiple SCC-entry phases.
- A richer identity/ordering language for intra-activation CFG repetitions;
  static ancestry plus endpoint is insufficient there.
- A proven wider lift when the two selected-formal mappings disagree along a
  shared raw history, or when structural steps emit longer/noncanonical paths.
- A chosen scalar/pointer predicate domain and proof/timeout policy if greater
  concrete feasibility precision is desired. No solver is selected here.
- Whether a later API additionally offers fully-returning-traversal scope, and
  how to reconstruct useful abstract certificates without presenting them as
  concrete input witnesses.
- Resource budgets and diagnostics for automaton growth; budget exhaustion must
  remain explicit Unknown. Production candidate selection, H/K integration into
  a dependence pipeline, concurrency semantics and dependence classification
  are still future work.



## Implemented standalone CheckDependence: conditional relation emptiness

`DependenceCheck.h/.cpp` provides the free `CheckDependence(D)` API. It accepts
only a completed D result. It propagates upstream status/reasons and uses
ConstructDependenceDFA's existing canonical H/lift validation, then compares the
entire supplied product (scope, precision, initial state, component IDs,
transitions and accepting set) with reconstruction. Missing/partial/inconsistent
snapshots have explicit failure and no successful scope or certificate. This
intentionally requires canonical builder provenance, not arbitrary equivalent
renumberings. LLVM source objects must stay alive and unchanged.

After validation, a breadth-first worklist starts at D.Initial, tracks visited
states and records each newly reached state's predecessor and pair symbol.
Accepting-state discovery stops the search and reconstructs an encoded word,
state path and decoded exact raw histories. Exhausting the finite reachable
worklist yields NoCandidate. Cycles terminate through visited tracking; there
is no recursion-depth/history-length cutoff. Ordered transition maps make the
certificate deterministic. The checker does not select reference pairs.

Successful results retain a full immutable D snapshot in Scope for BOTH
CandidateFound and NoCandidate, including references/roles, selected entries,
H's occurrence scope, K's root and joint tree declarations, all precision and
source provenance. CandidateFound additionally retains an
AbstractCandidateCertificate (encoded word, decoded histories, path) and the
search predecessor map. It is an abstract conditional candidate certificate,
not a concrete execution or proven dependence witness. NoCandidate states only
emptiness in the complete supported conditional model. It does not establish
unconditional independence or parallelizability. Read/read candidates and
ordered different-history self-reference candidates remain available.

This follows supplementary Algorithm 6's initial/worklist/visited/accepting-state
reachability operation. The paper's final Dependent/Independent reporting is
intentionally replaced by explicit conditional CandidateFound/NoCandidate and
non-success statuses. No mapping to the older DependenceResult enum is made.
The legacy private pass CheckDependence declaration remains bodyless and uncalled;
the standalone API is separate. Final hazard classification, production pair
enumeration and integration remain unimplemented. No changes to H, K, the lift
or D semantics were made. Validation and observed tests are in the execution
report; the preserved H specification and its restrictions remain in force.


## Implemented standalone pair planning and conditional hazard reporting

`ConditionalHazards.h/.cpp` provides `PlanHazardPairs(SCC, IDs)` and
`ReportConditionalHazards(plan, intendedScope, directionalChecks)`. These helpers
remain standalone APIs and are reused by explicit opt-in pass integration.
Final hazard interpretation remains unimplemented. Prior-stage statements that D/Check do not filter writes
remain true: filtering occurs only in this new planner, with no lower-level
semantic changes.

Planning requires unique defined SCC members from one module and a complete,
unique instruction-ID map for that module (including debug instructions, with
no foreign entries). It canonicalizes member order by module order and scans
function/block/instruction order. Every LoadInst/StoreInst is retained without
consulting address success. Distinct unordered pairs need at least one store;
each store also has a self-pair. Distinct pairs request both strict directions;
self-pairs request one. Read/read pairs need no write-hazard query. Numeric IDs
are provenance only, never execution order. There is no dynamic-occurrence
pair enumeration; each query describes unbounded finite histories through D.

Coverage scans all member instructions, including unreachable ones. Atomic and
volatile loads/stores remain planned references AND get explicit coverage gaps.
Atomic RMW/cmpxchg, fences, memory intrinsics and other unmodeled effects receive
instruction-associated gaps. Non-debug external/unresolved/special calls are
conservatively uncovered. Ordinary direct intra-SCC calls are covered by their
scanned bodies, not rejected for generic mayReadOrWriteMemory flags. Existing
local sequencing eligibility contributes unsupported/incomplete control and
CFG-cycle gaps; pointer-binding support records special passing semantics.
Unknown address decomposition is not a reason to drop an instruction or pair;
its eventual failed directional analysis must be supplied as uncertainty.

The intended scope explicitly fixes entry, opaque SameDynamicInvocation identity,
SameRoot/joint tree declarations, exact TreeModelConfig and original raw-call
namespace. Tree schema/address space, selected formals and structural namespace
must match. The reporter rescans the supplied SCC/IDs instead of trusting edited
pair lists or removed coverage gaps, and retains that fresh plan. Scope checks
also apply to no-write results. Each supplied successful Check result must match
its exact before/after roles, entry, occurrence, raw provenance and compatible
root/tree configuration. Pair namespaces naturally differ for reversed endpoint
roles; the common raw/structural namespaces must stay consistent.

Successful Check inputs are revalidated using CheckDependence on the retained D
snapshot. Candidate words, paths, predecessor records and decoded histories are
checked; forged NoCandidate results on nonempty D are rejected. The reporter does
not construct missing directional analyses. Supplied result records retain their
original statuses/reasons and certificates. Missing, duplicate, failed or
mismatched directions carry explicit uncertainty. Unexpected extra results block
a complete negative scope conclusion.

Any valid candidate establishes PotentialConflict for its pair and scope even
when another direction is missing or coverage is incomplete. Each candidate
retains direction and abstract certificate. Optional categories are RAW for
store-before-load, WAR for load-before-store, WAW for store-before-store. These
are possible conflict categories, not proven read-from relations. Without a
candidate, a pair receives NoCandidateUnderModel only when every required
direction has one matching successful NoCandidate result; otherwise Unknown.

Scope NoCandidateUnderModel additionally requires complete effect/control coverage
and all pairs negative for the intended scope. A pair-level negative may therefore
coexist with scope Unknown and explicit coverage gaps. A fully covered no-write
scope receives ReadOnlyNoWrites, not independence. CoverageComplete and gap
records remain visible even with candidates. All tree/root/occurrence declarations,
precision and predicate abstraction are retained. No result claims unconditional
independence, concrete dependence, or traversal parallelizability. LLVM inputs
must remain alive and unchanged. Canonical revalidation can be costly; a resource
budget/solver policy and production integration are still future work.


## Implemented opt-in legacy-pass integration

`TreeDependenceIntegration.h/.cpp` registers the six explicit options documented
in README.md. HelloModule calls the adapter after its existing per-module setup;
the adapter returns immediately unless `hello-module-analyze` is enabled. No
lower-level semantics change. Fully qualified free APIs avoid the old unused
bodyless pass-member declarations. The pass continues returning false with
setPreservesAll and its existing CallGraphWrapperPass dependency.

Configuration selects one entry in an already discovered recursive SCC. The
adapter validates named schema and fixed layout via FixedAllocationBytes and
LLVM DataLayout, all member node-formal selections and common address space,
ordinary parameter passing, and configured child-field type/size. Duplicates,
missing members/assumptions, unknown entries or unsupported layouts print an
explicit configuration-invalid Unknown before any complete conclusion. The
assumption flag is a declaration of the proper/stable/disjoint tree contract,
not a type-name inference. A nonempty child list is required by this first CLI.

The selected SCC reuses pass IDs, control/access results and recursive pointer
bindings. Local sequencing and pair plan are prepared once. A shared raw-call
namespace, canonical structural configuration and ONE SameDynamicInvocation
object apply to every direction. SameRoot refers to the selected node formal of
that single entry activation, a visible query condition. Incoming static call
records are preserved by existing sources but never invented or used as dynamic
identity. Each reference's structural result is prepared once; each planned
direction constructs the role-specific pair namespace, H, K, lifted K, D and
Check via the free APIs. Non-success statuses/reasons are recorded for every
request, including unavailable control and structural sources.

The reporter is called even for zero store pairs or unsupported preparation.
Coverage gaps and conditional semantics are unchanged. Requested/processed/
completed counts distinguish failures from successful emptiness. Diagnostics
retain each directional result and candidate category plus compact abstract
certificate lengths, and deduplicate shared upstream reasons. No entire graphs
are printed by the new option. Invalid configuration is diagnostic Unknown with
normal opt exit behavior, never a successful negative or no-write result.

All added state is local to one adapter invocation; existing pass caches are
cleared per module as before. No transformations, internal promotion, automatic
configuration inference, cross-invocation or whole-module conclusion are added.
The separate mem2reg fixture is prepared externally. Repeated pass invocations
must have identical diagnostics and preserve normalized verified IR. Focused
integration checks are implemented; the broader final end-to-end campaign is
explicitly deferred. Earlier preserved proposal text about standalone staging
is historical; this status section records the completed configured composition.
