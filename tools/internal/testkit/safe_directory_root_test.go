package testkit

import "testing"

// #2813: the scope comes from SafeDirectoryRootEnv when the command's environment has it, so a go test child whose own
// work root is its scratch folder still scopes safe.directory to the real work root.
func TestSafeDirectoryTakesItsScopeFromTheSafeDirectoryRootWhenItIsSet(t *testing.T) {
	t.Parallel()
	vars := map[string]string{SafeDirectoryRootEnv: "/real/work", "NEVR_RUNTIME_WORK_ROOT": "/scratch/work"}
	got, ok := SafeDirectory(func(k string) string { return vars[k] })
	if !ok || got != "/real/work/*" {
		t.Errorf("SafeDirectory = %q, %v; want /real/work/*, true: the scope is the real work root, not the scratch folder", got, ok)
	}
}

// Without SafeDirectoryRootEnv the scope is unchanged: the command's own work root, as before.
func TestSafeDirectoryWithoutTheSafeDirectoryRootStillUsesTheWorkRoot(t *testing.T) {
	t.Parallel()
	vars := map[string]string{"NEVR_RUNTIME_WORK_ROOT": "/scratch/work"}
	got, ok := SafeDirectory(func(k string) string { return vars[k] })
	if !ok || got != "/scratch/work/*" {
		t.Errorf("SafeDirectory = %q, %v; want /scratch/work/*, true", got, ok)
	}
}

// The filesystem root is refused as the scope whichever variable names it: "/*" is every path.
func TestSafeDirectoryNeverScopesTheFilesystemRootFromTheSafeDirectoryRoot(t *testing.T) {
	t.Parallel()
	for _, root := range []string{"/", "//"} {
		vars := map[string]string{SafeDirectoryRootEnv: root, "NEVR_RUNTIME_WORK_ROOT": "/scratch/work"}
		if got, ok := SafeDirectory(func(k string) string { return vars[k] }); ok {
			t.Errorf("SafeDirectory with %s=%q = %q, true; the scope is every path", SafeDirectoryRootEnv, root, got)
		}
	}
}
