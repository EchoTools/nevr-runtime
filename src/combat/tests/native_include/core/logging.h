#pragma once

// Test-only stand-in for src/core/logging.h, for the native unit tests. The real header includes the game's ABI header, which
// needs the Windows types; a native test that compiles the station cells binding (src/runtime/combat/bindings/station_cells.cpp)
// reaches this header only for its Log() call. The directory is put first on the include path of that one target by its .cmake
// fragment (src/combat/station/tests/station_cells_binding_test.cmake); nothing shipped includes it. The declaration is the call
// the binding makes; the test defines Log() itself.

namespace EchoVR {

enum class LogLevel { Debug, Info, Warning, Error };

}  // namespace EchoVR

void Log(EchoVR::LogLevel level, const char* format, ...);
