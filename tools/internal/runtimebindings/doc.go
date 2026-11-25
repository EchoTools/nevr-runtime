// Package runtimebindings tests cmake/NevrRuntimeBindings.cmake, the module that picks up the PC bindings of the combat core
// (src/runtime/combat/bindings/, ADR 0050 section 10). Each test configures the real module in a fixture project whose target
// nevr_runtime is a custom target, so no compiler runs, and reads what CMake says: the FATAL_ERROR text of each refusal, and the
// properties a binding's source ends up with. The tests are in this package because the module has no other way to be run
// without configuring the whole runtime.
package runtimebindings
