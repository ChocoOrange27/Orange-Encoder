// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"encoding/base64"
	"io/fs"
	"os"
	"path"
	"path/filepath"
	"regexp"
	"strings"
)

const openedRoot = "/@Opened"

// UGOS can hand off a single video using a generated filename rather than
// a directory grant. Only consider the observed 16-hex prefix for aliases.
// Never strip it from a normal, directly selected library file.
var mappedPrefix = regexp.MustCompile("^[0-9a-fA-F]{16}_")

func originalName(filename string) string {
	if mappedPrefix.MatchString(filename) && transferName(filename[17:]) {
		return filename[17:]
	}
	return filename
}

// The virtual reference identifies exactly one video. It is not a directory
// grant, cannot be used for output, and is revalidated on every open.
func (l library) handoffRoots() []string {
	return []string{l.shared, l.cache, l.install}
}

func (l library) mappedSource(raw string) string {
	alias := path.Base(raw)
	name := originalName(alias)
	if name == alias {
		return ""
	}
	for idx, dir := range l.handoffRoots() {
		if !filepath.IsAbs(dir) || filepath.Dir(dir) == dir {
			continue
		}
		prefix := filepath.ToSlash(filepath.Clean(dir)) + "/"
		rel, ok := strings.CutPrefix(raw, prefix)
		if idx == 0 && !ok {
			rel, ok = strings.CutPrefix(raw, "/shared/")
		}
		if !ok {
			continue
		}
		return openedRoot + "/" + base64.RawURLEncoding.EncodeToString(append([]byte{byte(idx)}, rel...)) + "/" + name
	}
	return ""
}

func (l library) openMappedFile(v string) (*os.File, error) {
	tail, ok := strings.CutPrefix(v, openedRoot+"/")
	encoded, display, hasName := strings.Cut(tail, "/")
	if !ok || !hasName || len(v) > 6200 || !transferName(display) {
		return nil, errDenied
	}
	b, err := base64.RawURLEncoding.DecodeString(encoded)
	roots := l.handoffRoots()
	if err != nil || len(b) < 2 || int(b[0]) >= len(roots) {
		return nil, errDenied
	}
	kind, rel := b[0], string(b[1:])
	dir := roots[kind]
	alias := path.Base(rel)
	if !filepath.IsAbs(dir) || filepath.Dir(dir) == dir || !fs.ValidPath(rel) || !filepath.IsLocal(rel) || strings.ContainsAny(rel, "\\\x00") || !mappedPrefix.MatchString(alias) || originalName(alias) != display {
		return nil, errDenied
	}
	// Do not treat the app's own data, code, or log as an incoming mount.
	top, _, nested := strings.Cut(rel, "/")
	if kind == 2 {
		switch top {
		case "data", "log", "shared", "cache", "bin", "lib", "www":
			return nil, errDenied
		}
	}
	// Within shared, full directory grants must still go through l.open.
	// A direct file mapping is allowed at the top level or inside a dedicated
	// handoff directory. Do not follow a folder symlink to another location.
	if kind == 0 && nested {
		if st, e := os.Lstat(filepath.Join(dir, top)); e != nil || !st.IsDir() {
			return nil, errDenied
		}
	}
	root, err := os.OpenRoot(dir)
	if err != nil {
		return nil, errDenied
	}
	defer root.Close()
	rel = filepath.FromSlash(rel)
	st, err := root.Lstat(rel)
	if err != nil {
		return nil, errDenied
	}
	var f *os.File
	if kind == 0 && !nested && st.Mode()&os.ModeSymlink != 0 {
		// As with folder grants, UGOS creates these links in the shared root.
		// Follow only the exact single-file link, never any child of its target.
		link := filepath.Join(dir, rel)
		st, err = os.Stat(link)
		if err != nil || !st.Mode().IsRegular() {
			return nil, errDenied
		}
		f, err = os.OpenFile(link, os.O_RDONLY|nonblock, 0)
	} else {
		if !st.Mode().IsRegular() {
			return nil, errDenied
		}
		f, err = root.OpenFile(rel, os.O_RDONLY|nonblock, 0)
	}
	if err != nil {
		return nil, errDenied
	}
	current, err := f.Stat()
	if err != nil || !os.SameFile(st, current) || !current.Mode().IsRegular() {
		f.Close()
		return nil, errDenied
	}
	return f, nil
}
