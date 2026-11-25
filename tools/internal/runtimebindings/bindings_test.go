package runtimebindings

import (
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"

	"github.com/EchoTools/nevr-runtime/tools/internal/testkit"
)

const (
	modulePath       = "../../../cmake/NevrRuntimeBindings.cmake"
	runtimeCMakePath = "../../../src/runtime/CMakeLists.txt"
	dirMode          = 0o755
	fileMode         = 0o644

	// fixtureCMake stands in for src/runtime/CMakeLists.txt: a target named nevr_runtime (a custom target, so no language is needed),
	// the module, the collector on the bindings directory, and a report of what each binding's source holds.
	fixtureCMake = `cmake_minimum_required(VERSION 3.25)
project(fixture LANGUAGES NONE)
add_custom_target(nevr_runtime)
include("${CMAKE_SOURCE_DIR}/cmake/NevrRuntimeBindings.cmake")
nevr_runtime_collect_bindings("${CMAKE_SOURCE_DIR}/bindings")
get_property(listed GLOBAL PROPERTY NEVR_RUNTIME_BINDINGS)
get_target_property(target_includes nevr_runtime INCLUDE_DIRECTORIES)
get_target_property(target_sources nevr_runtime SOURCES)
set(report "target_includes=${target_includes}\n")
foreach(source IN LISTS listed)
  get_source_file_property(skip "${source}" SKIP_PRECOMPILE_HEADERS)
  get_source_file_property(includes "${source}" INCLUDE_DIRECTORIES)
  get_source_file_property(options "${source}" COMPILE_OPTIONS)
  get_filename_component(name "${source}" NAME)
  if("${source}" IN_LIST target_sources)
    set(in_target yes)
  else()
    set(in_target no)
  endif()
  string(APPEND report "${name} in_target=${in_target} skip=${skip} includes=${includes} options=${options}\n")
endforeach()
file(WRITE "${CMAKE_BINARY_DIR}/report.txt" "${report}")
`

	bindingCPP    = "int binding;\n"
	plainFragment = `nevr_runtime_binding("${CMAKE_CURRENT_LIST_DIR}/%s.cpp")` + "\n"
	flagFragment  = `nevr_runtime_binding("${CMAKE_CURRENT_LIST_DIR}/b.cpp" COMPILE_OPTIONS -Wno-first -Wno-second)` + "\n"
)

// writeFiles writes files (path below root -> content).
func writeFiles(t *testing.T, root string, files map[string]string) {
	t.Helper()
	for path, content := range files {
		full := filepath.Join(root, path)
		if err := os.MkdirAll(filepath.Dir(full), dirMode); err != nil {
			t.Fatal(err)
		}
		if err := os.WriteFile(full, []byte(content), fileMode); err != nil {
			t.Fatal(err)
		}
	}
}

// writeTree writes files and the fixture's own CMakeLists.txt and a copy of the real module.
func writeTree(t *testing.T, root string, files map[string]string) {
	t.Helper()
	module, err := os.ReadFile(modulePath)
	if err != nil {
		t.Fatalf("read the module under test: %v", err)
	}
	writeFiles(t, root, map[string]string{
		"CMakeLists.txt":                  fixtureCMake,
		"cmake/NevrRuntimeBindings.cmake": string(module),
	})
	writeFiles(t, root, files)
}

// configure runs cmake on the fixture and returns its combined output and whether it succeeded.
func configure(t *testing.T, root string) (string, bool) {
	t.Helper()
	build := filepath.Join(root, "build")
	cmd := exec.Command("cmake", "-S", root, "-B", build, "-G", "Ninja")
	cmd.Env = testkit.Env(t)
	out, err := cmd.CombinedOutput()
	return string(out), err == nil
}

func newFixture(t *testing.T, files map[string]string) string {
	t.Helper()
	root := t.TempDir()
	writeTree(t, root, files)
	return root
}

func report(t *testing.T, root string) string {
	t.Helper()
	data, err := os.ReadFile(filepath.Join(root, "build", "report.txt"))
	if err != nil {
		t.Fatalf("the fixture wrote no report: %v", err)
	}
	return string(data)
}

func mustRefuse(t *testing.T, files map[string]string, want ...string) {
	t.Helper()
	out, ok := configure(t, newFixture(t, files))
	if ok {
		t.Fatalf("the configure succeeded, want a FATAL_ERROR naming %q:\n%s", want, out)
	}
	if !strings.Contains(out, "CMake Error") {
		t.Errorf("the configure failed without a CMake Error:\n%s", out)
	}
	flat := strings.Join(strings.Fields(out), " ") // CMake wraps a long message
	for _, text := range want {
		if !strings.Contains(flat, text) {
			t.Errorf("the refusal does not contain %q:\n%s", text, out)
		}
	}
}

func goodFiles() map[string]string {
	return map[string]string{
		"bindings/a.cpp":   bindingCPP,
		"bindings/a.cmake": strings.Replace(plainFragment, "%s", "a", 1),
		"bindings/b.cpp":   bindingCPP,
		"bindings/b.cmake": flagFragment,
	}
}

func TestTwoBindingsConfigureWithTheirOwnFlagsAndTouchNoSharedFile(t *testing.T) {
	t.Parallel()
	root := newFixture(t, goodFiles())
	out, ok := configure(t, root)
	if !ok {
		t.Fatalf("a binding with its fragment must configure:\n%s", out)
	}
	got := report(t, root)
	include := filepath.Join(root, "src", "combat")
	for _, want := range []string{
		"a.cpp in_target=yes skip=ON includes=" + include + " options=NOTFOUND\n",
		"b.cpp in_target=yes skip=ON includes=" + include + " options=-Wno-first;-Wno-second\n",
		// The target's own include list gains nothing: the directory is on the source, not on nevr_runtime.
		"target_includes=target_includes-NOTFOUND\n",
	} {
		if !strings.Contains(got, want) {
			t.Errorf("the report lacks %q:\n%s", want, got)
		}
	}
	if !strings.Contains(out, "nevr_runtime bindings: 2 from ") {
		t.Errorf("the configure did not log how many bindings it took:\n%s", out)
	}
}

func TestAnEmptyBindingsDirectoryConfigures(t *testing.T) {
	t.Parallel()
	root := newFixture(t, nil)
	out, ok := configure(t, root)
	if !ok {
		t.Fatalf("no binding at all must configure:\n%s", out)
	}
	if !strings.Contains(out, "nevr_runtime bindings: 0 from ") {
		t.Errorf("the configure did not log that it took no binding:\n%s", out)
	}
	if got, want := report(t, root), "target_includes=target_includes-NOTFOUND\n"; got != want {
		t.Errorf("report = %q, want %q", got, want)
	}
}

func TestAFragmentThatRegistersNothingStopsTheConfigure(t *testing.T) {
	t.Parallel()
	files := goodFiles()
	files["bindings/b.cmake"] = "# registers nothing\n"
	mustRefuse(t, files, "b.cmake appended no source to NEVR_RUNTIME_BINDINGS")
}

func TestAFragmentThatRegistersAnAlreadyRegisteredSourceAppendedNothingNew(t *testing.T) {
	t.Parallel()
	files := goodFiles()
	files["bindings/b.cmake"] = strings.Replace(plainFragment, "%s", "a", 1)
	mustRefuse(t, files, "b.cmake appended no source to NEVR_RUNTIME_BINDINGS")
}

func TestACppWithNoFragmentStopsTheConfigure(t *testing.T) {
	t.Parallel()
	files := goodFiles()
	files["bindings/orphan.cpp"] = bindingCPP
	mustRefuse(t, files, "orphan.cpp is registered by no fragment", "orphan.cmake")
}

func TestAFragmentThatRegistersASourceOutsideTheDirectoryStopsTheConfigure(t *testing.T) {
	t.Parallel()
	files := goodFiles()
	files["elsewhere/c.cpp"] = bindingCPP
	files["bindings/c.cmake"] = `nevr_runtime_binding("${CMAKE_SOURCE_DIR}/elsewhere/c.cpp")` + "\n"
	mustRefuse(t, files, "c.cmake registered ", "c.cpp, which is outside ")
}

func TestAnUnknownKeywordStopsTheConfigure(t *testing.T) {
	t.Parallel()
	files := goodFiles()
	files["bindings/b.cmake"] = `nevr_runtime_binding("${CMAKE_CURRENT_LIST_DIR}/b.cpp" FLAGS -O3)` + "\n"
	mustRefuse(t, files, "the only keyword is COMPILE_OPTIONS")
}

func TestACompileOptionsKeywordWithNoValueStopsTheConfigure(t *testing.T) {
	t.Parallel()
	files := goodFiles()
	files["bindings/b.cmake"] = `nevr_runtime_binding("${CMAKE_CURRENT_LIST_DIR}/b.cpp" COMPILE_OPTIONS)` + "\n"
	mustRefuse(t, files, "the only keyword is COMPILE_OPTIONS")
}

// A binding added after the first configure is taken by the next build, with no manual configure (CONFIGURE_DEPENDS on both globs).
func TestABindingAddedLaterIsPickedUpByTheNextBuild(t *testing.T) {
	t.Parallel()
	root := newFixture(t, goodFiles())
	if out, ok := configure(t, root); !ok {
		t.Fatalf("first configure:\n%s", out)
	}
	writeFiles(t, root, map[string]string{
		"bindings/late.cpp":   bindingCPP,
		"bindings/late.cmake": strings.Replace(plainFragment, "%s", "late", 1),
	})
	build := exec.Command("cmake", "--build", filepath.Join(root, "build"))
	build.Env = testkit.Env(t)
	if out, err := build.CombinedOutput(); err != nil {
		t.Fatalf("the build after adding a binding failed: %v\n%s", err, out)
	}
	if got := report(t, root); !strings.Contains(got, "late.cpp in_target=yes skip=ON") {
		t.Errorf("the build did not pick up the new binding:\n%s", got)
	}
}

// A new cpp with no fragment is caught by the same build, not only by a manual configure.
func TestACppAddedLaterWithNoFragmentFailsTheNextBuild(t *testing.T) {
	t.Parallel()
	root := newFixture(t, goodFiles())
	if out, ok := configure(t, root); !ok {
		t.Fatalf("first configure:\n%s", out)
	}
	writeFiles(t, root, map[string]string{"bindings/late.cpp": bindingCPP})
	build := exec.Command("cmake", "--build", filepath.Join(root, "build"))
	build.Env = testkit.Env(t)
	out, err := build.CombinedOutput()
	if err == nil {
		t.Fatalf("the build after adding a cpp with no fragment succeeded:\n%s", out)
	}
	if !strings.Contains(strings.Join(strings.Fields(string(out)), " "), "late.cpp is registered by no fragment") {
		t.Errorf("the build's failure does not name the file:\n%s", out)
	}
}

// The runtime's own CMakeLists.txt takes the directory up after it creates the target the bindings go into, and lists no binding itself.
func TestTheRuntimeCMakeListsPicksTheBindingsDirectoryUpAfterTheTarget(t *testing.T) {
	t.Parallel()
	data, err := os.ReadFile(runtimeCMakePath)
	if err != nil {
		t.Fatal(err)
	}
	var code []string
	for _, line := range strings.Split(string(data), "\n") {
		if !strings.HasPrefix(strings.TrimSpace(line), "#") {
			code = append(code, line)
		}
	}
	text := strings.Join(code, "\n")
	target := strings.Index(text, "add_library(nevr_runtime SHARED")
	module := strings.Index(text, `include("${CMAKE_SOURCE_DIR}/cmake/NevrRuntimeBindings.cmake")`)
	collect := strings.Index(text, `nevr_runtime_collect_bindings("${CMAKE_CURRENT_SOURCE_DIR}/combat/bindings")`)
	if target < 0 || module < 0 || collect < 0 {
		t.Fatalf("%s: add_library(nevr_runtime) at %d, the module include at %d, the collector call at %d: each must be present", runtimeCMakePath, target, module, collect)
	}
	if !(target < module && module < collect) {
		t.Errorf("%s: want add_library(nevr_runtime) (%d), then the module include (%d), then the collector call (%d)", runtimeCMakePath, target, module, collect)
	}
	if strings.Contains(strings.ReplaceAll(text, "combat/bindings\")", ""), "combat/bindings/") {
		t.Errorf("%s names a file under combat/bindings/: a binding is listed only by its own fragment", runtimeCMakePath)
	}
}

// A fragment added with no new cpp is caught by the next build too: only the fragment glob can see it.
func TestAFragmentAddedLaterThatRegistersNothingFailsTheNextBuild(t *testing.T) {
	t.Parallel()
	root := newFixture(t, goodFiles())
	if out, ok := configure(t, root); !ok {
		t.Fatalf("first configure:\n%s", out)
	}
	writeFiles(t, root, map[string]string{"bindings/late.cmake": "# registers nothing\n"})
	build := exec.Command("cmake", "--build", filepath.Join(root, "build"))
	build.Env = testkit.Env(t)
	out, err := build.CombinedOutput()
	if err == nil {
		t.Fatalf("the build after adding an empty fragment succeeded:\n%s", out)
	}
	if !strings.Contains(strings.Join(strings.Fields(string(out)), " "), "late.cmake appended no source to NEVR_RUNTIME_BINDINGS") {
		t.Errorf("the build's failure does not name the fragment:\n%s", out)
	}
}
