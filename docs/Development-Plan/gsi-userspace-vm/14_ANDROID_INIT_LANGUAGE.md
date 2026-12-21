# Android Init RC Language and Trigger Semantics

## Purpose
Specify parsing and analysis of Android init configuration. The parser preserves semantics and diagnoses; it does not replace init with a hard-coded service order.

## Syntax
Support version-aware parsing of action sections (on triggers), service declarations, import directives and section-specific options. Preserve source path, line, declaration order and command order. Tokenization must honor the target release's quoting, escaping and continuation rules. Unknown commands/options are reported with source locations.

## Imports
Resolve imports within the Guest filesystem namespace using target-version behavior. Prevent host path resolution, traversal and cycles. Distinguish missing required and optional imports. Record deterministic import order.

## Triggers
Represent triggers as typed predicates/events, including property predicates, event triggers and combined expressions as supported by the target release. Preserve action declaration and command ordering. Model repeated property evaluation and one-shot/event behavior according to the selected init semantics profile.

## Services
Record executable/arguments, class, user/group, capabilities, disabled/oneshot/critical flags, restart policy, sockets, file descriptors, namespaces, seclabel, interfaces and options supported by that Android version. Guest capability declarations never grant host capabilities; unsupported privileged behavior is denied or reported.

## Commands and execution boundary
Use an explicit command registry with version support, argument validation, side-effect classification and runtime handler availability. Separate parser (syntax), semantic analyzer (imports/triggers/service graph), policy checker (host safety) and runtime executor (approved Guest operations only). Never execute an RC command against host filesystem or host init.

## Tests and output
Golden syntax tests per target release, quote/escape handling, malformed sections, unknown options, import cycles, traversal, trigger combinations, declaration ordering and policy rejection. Compare against corresponding AOSP init behavior where available. Emit InitPlan with provenance, service declarations, trigger graph, commands, dependencies, unsupported commands and policy decisions. A plan is not proof of a running init implementation.
