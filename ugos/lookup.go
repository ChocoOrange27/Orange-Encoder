// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"context"
	"io"
	"os"
	"path/filepath"
	"slices"
	"strings"
	"time"

	"orangeencoder/internal/engine"
)

type videoMatch struct {
	Path string `json:"path"`
	Size int64  `json:"size"`
}

type lookupLimits struct{ dirs, entries, matches int }

// A file manager may supply a basename without the original NAS path.
// A single hit is only unique if every accessible branch was checked.
func (l library) lookupVideos(ctx context.Context, names []string) (map[string][]videoMatch, bool) {
	ctx, cancel := context.WithTimeout(ctx, 5*time.Second)
	defer cancel()
	return l.lookupBounded(ctx, names, lookupLimits{dirs: 2048, entries: 50000, matches: 512})
}

func (l library) lookupBounded(ctx context.Context, names []string, budget lookupLimits) (map[string][]videoMatch, bool) {
	matches := make(map[string][]videoMatch)
	if ctx.Err() != nil || len(names) > 2*maxJobs {
		return matches, true
	}
	for _, name := range names {
		if len(name) <= 255 && visible(name) && filepath.IsLocal(name) && engine.Supported(name) {
			matches[name] = []videoMatch{}
		}
	}
	if len(matches) == 0 {
		return matches, false
	}
	incomplete := false
	var dirs []string
	seen := make(map[string]bool)
	enqueue := func(v string) {
		if seen[v] {
			return
		}
		if len(v) > 4096 || len(dirs) >= budget.dirs {
			incomplete = true
			return
		}
		seen[v] = true
		dirs = append(dirs, v)
	}
	for _, m := range l.mounts() {
		if ctx.Err() != nil {
			return matches, true
		}
		if m.virtual != localRoot && m.dir != l.local {
			enqueue(m.virtual)
		}
	}
	// Grant roots may themselves be UGOS-created symlinks. Descendant links
	// are excluded, and each open is confined by the normal os.Root checks.
	var private os.FileInfo
	if l.local != "" {
		private, _ = os.Stat(l.local)
	}
	for i := 0; i < len(dirs); i++ {
		if ctx.Err() != nil {
			return matches, true
		}
		dir := dirs[i]
		f, err := l.open(dir, true)
		if err != nil {
			incomplete = true
			continue
		}
		if private != nil {
			st, err := f.Stat()
			if err != nil || os.SameFile(st, private) {
				f.Close()
				if err != nil {
					incomplete = true
				}
				continue
			}
		}
		// One directory handle and one small batch at a time, independent
		// of the number of files stored in any one NAS directory.
		for {
			if ctx.Err() != nil {
				f.Close()
				return matches, true
			}
			entries, readErr := f.ReadDir(128)
			for _, entry := range entries {
				if ctx.Err() != nil || budget.entries == 0 {
					f.Close()
					return matches, true
				}
				budget.entries--
				name := entry.Name()
				if !visible(name) || !filepath.IsLocal(name) || entry.Type()&os.ModeSymlink != 0 {
					continue
				}
				if entry.IsDir() {
					enqueue(dir + "/" + name)
					continue
				}
				if _, ok := matches[name]; !ok || !entry.Type().IsRegular() {
					continue
				}
				v := dir + "/" + name
				if seen[v] {
					continue
				}
				if budget.matches == 0 {
					f.Close()
					return matches, true
				}
				source, err := l.open(v, false)
				if err != nil {
					incomplete = true
					continue
				}
				st, err := source.Stat()
				source.Close()
				if err != nil || !st.Mode().IsRegular() {
					incomplete = true
					continue
				}
				seen[v] = true
				budget.matches--
				matches[name] = append(matches[name], videoMatch{Path: v, Size: st.Size()})
			}
			if readErr != nil {
				if readErr != io.EOF {
					incomplete = true
				}
				break
			}
		}
		f.Close()
	}
	for _, items := range matches {
		slices.SortFunc(items, func(a, b videoMatch) int { return strings.Compare(a.Path, b.Path) })
	}
	return matches, incomplete || ctx.Err() != nil
}
