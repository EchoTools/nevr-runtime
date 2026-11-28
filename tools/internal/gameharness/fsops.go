package gameharness

import (
	"fmt"
	"io"
	"io/fs"
	"os"
	"path/filepath"
	"sort"
	"strings"
	"syscall"

	"github.com/EchoTools/nevr-runtime/tools/internal/linkreach"
)

// access(2) modes the unreadable check asks for.
const (
	accessRead   = 0o4
	accessSearch = 0o1
)

// Modes of what the lifecycle makes.
const (
	dirMode      = 0o700
	signInMode   = 0o600
	holdingName  = "to-delete"
	prefixName   = ".wineprefix"
	signInPrefix = ".credentials.json"
)

// unreadableSkips names the paths a walk may leave out when this account cannot read them, and records each one it left out. A
// nil one allows none: every unreadable path fails the walk, naming it.
type unreadableSkips struct {
	allowed map[string]bool // relative names, with / separators
	skipped []string        // absolute paths, in the order they were first left out
	rels    map[string]bool // the relative names of skipped
}

// leftOut is the relative names this walk left out, for a later walk of the same tree that may leave out only those.
func (u *unreadableSkips) leftOut() map[string]bool {
	out := map[string]bool{}
	for rel := range u.rels {
		out[rel] = true
	}
	return out
}

// skips reports whether the entry at p, rel from the walk's root, is an allowed path this account cannot read, and records it. A
// link is never left out by its name: the walk copies it as a link (AGENTS.md "Make it safe" keeps every link inside as a link).
func (u *unreadableSkips) skips(rel, p string, d fs.DirEntry) bool {
	if u == nil || !u.allowed[rel] || d.Type()&fs.ModeSymlink != 0 {
		return false
	}
	mode := uint32(accessRead)
	if d.IsDir() {
		mode |= accessSearch
	}
	if syscall.Access(p, mode) == nil {
		return false
	}
	for _, s := range u.skipped {
		if s == p {
			return true
		}
	}
	u.skipped = append(u.skipped, p)
	if u.rels == nil {
		u.rels = map[string]bool{}
	}
	u.rels[rel] = true
	return true
}

// copyTree copies src to dst: directories, regular files with their mode, and symbolic links as links (never followed). A path
// whose relative name (from src) is in skip is left out with everything under it, and so is one unreadable allows that this
// account cannot read. dst must not exist. Any other kind of file, and any other path that cannot be read, is an error that names
// it.
func copyTree(src, dst string, skip map[string]bool, unreadable *unreadableSkips) error {
	return filepath.WalkDir(src, func(p string, d fs.DirEntry, err error) error {
		if err != nil {
			return err
		}
		rel, err := filepath.Rel(src, p)
		if err != nil {
			return err
		}
		if skip[filepath.ToSlash(rel)] || unreadable.skips(filepath.ToSlash(rel), p, d) {
			if d.IsDir() {
				return filepath.SkipDir
			}
			return nil
		}
		target := filepath.Join(dst, rel)
		info, err := d.Info()
		if err != nil {
			return err
		}
		switch {
		case d.IsDir():
			return os.Mkdir(target, info.Mode().Perm()|dirMode)
		case info.Mode()&fs.ModeSymlink != 0:
			link, err := os.Readlink(p)
			if err != nil {
				return err
			}
			return os.Symlink(link, target)
		case info.Mode().IsRegular():
			return copyFile(p, target, info.Mode().Perm())
		}
		return fmt.Errorf("%s is neither a directory, a file nor a link (%s)", p, info.Mode().Type())
	})
}

// copyFile copies the regular file src to a new file dst made with mode. src is opened without following a link (O_NOFOLLOW) and
// must be a regular file once open, so a link or a directory put where a checked file was is refused, not read through.
func copyFile(src, dst string, mode fs.FileMode) error {
	in, err := os.OpenFile(src, os.O_RDONLY|syscall.O_NOFOLLOW, 0)
	if err != nil {
		return err
	}
	defer in.Close()
	if info, err := in.Stat(); err != nil || !info.Mode().IsRegular() {
		return fmt.Errorf("%s is not a regular file once open (%v)", src, err)
	}
	out, err := os.OpenFile(dst, os.O_WRONLY|os.O_CREATE|os.O_EXCL, mode)
	if err != nil {
		return err
	}
	if _, err := io.Copy(out, in); err != nil {
		out.Close()
		return err
	}
	return out.Close()
}

// treeSize is the bytes of the regular files under root, not counting the paths in skip (relative to root) nor an unreadable path
// that unreadable allows (recorded there).
func treeSize(root string, skip map[string]bool, unreadable *unreadableSkips) (int64, error) {
	var total int64
	err := filepath.WalkDir(root, func(p string, d fs.DirEntry, err error) error {
		if err != nil {
			return err
		}
		rel, _ := filepath.Rel(root, p)
		if skip[filepath.ToSlash(rel)] || unreadable.skips(filepath.ToSlash(rel), p, d) {
			if d.IsDir() {
				return filepath.SkipDir
			}
			return nil
		}
		if d.Type().IsRegular() {
			info, err := d.Info()
			if err != nil {
				return err
			}
			total += info.Size()
		}
		return nil
	})
	return total, err
}

// Parts of a copy that makeSafe handles: the game folder (without its prefix), and the prefix.
const (
	partGame   = "game"
	partPrefix = "prefix"
)

// makeSafe moves out of the copy what a run must not start with (AGENTS.md "The game install", "Make it safe"). For partGame: the
// config files of _local, the files of bin/win10/plugins, and every sign-in file in the game folder (it runs before the prefix is copied in). For
// partPrefix: the nevr root's config.yaml and runtime DLL, the files of its plugins directory, and every sign-in file in the
// prefix. Each goes into holding under a flattened name; the list says where each went.
func makeSafe(copyRoot, holding, part string) ([]Move, error) {
	game := filepath.Join(copyRoot, "echovr")
	prefix := filepath.Join(game, prefixName)
	var candidates []string
	add := func(p string) { candidates = append(candidates, p) }
	walkRoot := game
	if part == partGame {
		add(filepath.Join(game, "_local", "config.yaml"))
		add(filepath.Join(game, "_local", "config.json"))
		addEntries(add, filepath.Join(game, "bin", "win10", "plugins"))
	} else {
		walkRoot = prefix
		nevrRoots, _ := filepath.Glob(filepath.Join(prefix, "drive_c", "users", "*", "AppData", "Local", "nevr", "echovr"))
		for _, nevrRoot := range nevrRoots {
			add(filepath.Join(nevrRoot, "config.yaml"))
			add(filepath.Join(nevrRoot, "nevr-runtime.dll"))
			addEntries(add, filepath.Join(nevrRoot, "plugins"))
		}
	}
	err := filepath.WalkDir(walkRoot, func(p string, d fs.DirEntry, err error) error {
		if err != nil {
			return err
		}
		if !d.IsDir() && strings.HasPrefix(d.Name(), signInPrefix) {
			add(p)
		}
		return nil
	})
	if err != nil {
		return nil, err
	}
	sort.Strings(candidates)
	var moves []Move
	seen := map[string]bool{}
	for _, p := range candidates {
		if seen[p] {
			continue
		}
		seen[p] = true
		if _, err := os.Lstat(p); err != nil {
			continue
		}
		if err := resolvesInside(copyRoot, filepath.Dir(p)); err != nil {
			return moves, fmt.Errorf("refusing to move %s: %w", p, err)
		}
		rel, _ := filepath.Rel(copyRoot, p)
		to := filepath.Join(holding, strings.ReplaceAll(filepath.ToSlash(rel), "/", "_"))
		if err := os.MkdirAll(holding, dirMode); err != nil {
			return moves, err
		}
		if err := os.Rename(p, to); err != nil {
			return moves, err
		}
		moves = append(moves, Move{From: p, To: to})
	}
	return moves, nil
}

// addEntries adds each entry of a directory, when it exists.
func addEntries(add func(string), dir string) {
	entries, err := os.ReadDir(dir)
	if err != nil {
		return
	}
	for _, e := range entries {
		add(filepath.Join(dir, e.Name()))
	}
}

// emptyHomeLinks replaces each symbolic link under drive_c/users/<user>/ of the prefix, at any depth, whose target leaves the copy
// by an empty directory, so a run writes into no home. It returns the links it replaced.
func emptyHomeLinks(copyRoot string) ([]string, error) {
	usersDir := filepath.Join(copyRoot, "echovr", prefixName, "drive_c", "users")
	users, _ := filepath.Glob(filepath.Join(usersDir, "*"))
	var replaced []string
	for _, u := range users {
		if err := resolvesInside(copyRoot, u); err != nil {
			return replaced, fmt.Errorf("a user folder of the prefix: %w", err)
		}
		// Every depth, without following a link: a known folder can sit below the profile (Templates is two levels under AppData).
		walkErr := filepath.WalkDir(u, func(p string, d fs.DirEntry, err error) error {
			if err != nil {
				return err
			}
			if d.Type()&fs.ModeSymlink == 0 {
				return nil
			}
			target, err := os.Readlink(p)
			if err != nil {
				return err
			}
			if !filepath.IsAbs(target) {
				target = filepath.Join(filepath.Dir(p), target)
			}
			if inside(copyRoot, filepath.Clean(target)) {
				return nil
			}
			if err := os.Remove(p); err != nil {
				return err
			}
			if err := os.Mkdir(p, dirMode); err != nil {
				return err
			}
			replaced = append(replaced, p)
			return nil
		})
		if walkErr != nil {
			return replaced, walkErr
		}
	}
	return replaced, nil
}

// inside reports whether p is root or under it, by path text.
func inside(root, p string) bool {
	rel, err := filepath.Rel(root, p)
	return err == nil && rel != ".." && !strings.HasPrefix(rel, ".."+string(filepath.Separator))
}

// resolvesInside returns an error unless dir, with every link in it followed, is root or under root (root itself followed too).
func resolvesInside(root, dir string) error {
	r, err := filepath.EvalSymlinks(root)
	if err != nil {
		return err
	}
	d, err := filepath.EvalSymlinks(dir)
	if err != nil {
		return err
	}
	if !inside(r, d) {
		return fmt.Errorf("its directory %s resolves to %s, outside the copy", dir, d)
	}
	return nil
}

// linksInto returns the links under root whose target, with every link followed, is under src. A copy that holds one lets a
// later step write into src.
func linksInto(root, src string) ([]string, error) {
	real, err := filepath.EvalSymlinks(src)
	if err != nil {
		return nil, err
	}
	var bad []string
	err = filepath.WalkDir(root, func(p string, d fs.DirEntry, err error) error {
		if err != nil {
			return err
		}
		if d.Type()&fs.ModeSymlink == 0 {
			return nil
		}
		// A dangling link leads where its text says: creating the file it names creates it there (#2918).
		t, err := linkreach.Reach(p)
		if err != nil {
			return fmt.Errorf("the link %s cannot be followed: %w", p, err)
		}
		if inside(real, t) {
			rel, _ := filepath.Rel(root, p)
			bad = append(bad, fmt.Sprintf("%s -> %s", rel, t))
		}
		return nil
	})
	return bad, err
}
