// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"errors"
	"fmt"
	"io"
	"io/fs"
	"os"
	"path"
	"path/filepath"
	"slices"
	"strings"
	"unicode/utf8"

	"orangeencoder/internal/engine"
)

// The private media folder is distinct from UGOS grants and queue data.
type library struct {
	shared, local  string
	install, cache string
	grants         *grantCache
}

type grant struct {
	Scope    string `json:"scope"`
	Name     string `json:"name"`
	Path     string `json:"path"`
	Writable bool   `json:"writable"`
	Local    bool   `json:"local,omitempty"`
}

type entry struct {
	Name string `json:"name"`
	Path string `json:"path"`
	Dir  bool   `json:"dir"`
	Size int64  `json:"size"`
}

type listing struct {
	Entries   []entry `json:"entries"`
	Writable  bool    `json:"writable"`
	Truncated bool    `json:"truncated"`
}

var errDenied = errors.New("路径无效或授权已失效，请检查应用的文件夹权限")

func visible(name string) bool {
	return utf8.ValidString(name) && name != "" && !strings.HasPrefix(name, ".") && !strings.ContainsAny(name, "\\/\x00") &&
		!strings.HasPrefix(name, "@") && name != "#recycle"
}

func (l library) roots() []grant { return l.access(false).Roots }

func (l library) resolve(v string) (*os.Root, string, error) {
	if !strings.HasPrefix(v, "/") || len(v) > 4096 || !fs.ValidPath(v[1:]) {
		return nil, "", errDenied
	}
	parts := strings.Split(v[1:], "/")
	for _, p := range parts[1:] {
		if !visible(p) || !filepath.IsLocal(p) {
			return nil, "", errDenied
		}
	}
	m, ok := l.mountFor(v)
	if !ok {
		return nil, "", errDenied
	}
	root, err := os.OpenRoot(m.dir)
	if err != nil {
		return nil, "", errDenied
	}
	rel := filepath.Join(parts[1:]...)
	if rel == "" {
		rel = "."
	}
	return root, rel, nil
}

func (l library) output(dest string) (*os.Root, error) {
	if l.readOnly(dest) {
		return nil, errDenied
	}
	root, rel, err := l.resolve(dest)
	if err != nil {
		return nil, err
	}
	if rel == "." {
		return root, nil
	}
	defer root.Close()
	out, err := root.OpenRoot(rel)
	if err != nil {
		return nil, errDenied
	}
	return out, nil
}

func (l library) open(v string, dir bool) (*os.File, error) {
	if !dir && strings.HasPrefix(v, openedRoot+"/") {
		return l.openMappedFile(v)
	}
	root, rel, err := l.resolve(v)
	if err != nil {
		return nil, err
	}
	defer root.Close()
	if !dir && (rel == "." || !engine.Supported(v)) {
		return nil, errDenied
	}
	st, err := root.Lstat(rel)
	if err != nil || st.IsDir() != dir || !dir && !st.Mode().IsRegular() {
		return nil, errDenied
	}
	f, err := root.OpenFile(rel, os.O_RDONLY|nonblock, 0)
	if err != nil {
		return nil, errDenied
	}
	actual, err := f.Stat()
	if err != nil || !os.SameFile(st, actual) {
		f.Close()
		return nil, errDenied
	}
	return f, nil
}

func (l library) list(v string) (listing, error) {
	out := listing{Entries: []entry{}}
	f, err := l.open(v, true)
	if err != nil {
		return out, err
	}
	defer f.Close()
	out.Writable = !l.readOnly(v) && dirWritable(f)
	for !out.Truncated {
		files, err := f.ReadDir(256)
		if err == io.EOF {
			break
		}
		if err != nil {
			return out, errDenied
		}
		for _, d := range files {
			if !visible(d.Name()) || d.Type()&os.ModeSymlink != 0 || !d.IsDir() && !engine.Supported(d.Name()) {
				continue
			}
			st, e := d.Info()
			if e != nil || !st.IsDir() && !st.Mode().IsRegular() {
				continue
			}
			if len(out.Entries) >= 5000 {
				out.Truncated = true
				break
			}
			out.Entries = append(out.Entries, entry{d.Name(), path.Join(v, d.Name()), st.IsDir(), st.Size()})
		}
	}
	slices.SortFunc(out.Entries, func(a, b entry) int {
		if a.Dir != b.Dir {
			if a.Dir {
				return -1
			}
			return 1
		}
		return strings.Compare(strings.ToLower(a.Name), strings.ToLower(b.Name))
	})
	return out, nil
}

// Name the verified output by its actual video stream, including remuxes.
func codecLabel(codec string) string {
	switch codec {
	case "h264":
		return "H.264"
	case "hevc":
		return "H.265"
	case "prores":
		return "ProRes"
	}
	if len(codec) == 0 || len(codec) > 24 {
		return "Video"
	}
	for _, r := range codec {
		if !(r >= 'a' && r <= 'z' || r >= 'A' && r <= 'Z' || r >= '0' && r <= '9' || r == '_') {
			return "Video"
		}
	}
	return strings.ToUpper(codec)
}

// Link the verified file under a new name atomically. Even a second
// writer racing us cannot replace the original or another job's output.
func publish(temp string, parent *os.Root, src, format, codec string) (string, error) {
	base := path.Base(src)
	base = strings.TrimSuffix(base, path.Ext(base))
	for len(base) > 210 {
		_, n := utf8.DecodeLastRuneInString(base)
		base = base[:len(base)-n]
	}
	for n := 1; n <= 9999; n++ {
		name := base + " - " + codecLabel(codec)
		if n > 1 {
			name += fmt.Sprintf(" (%d)", n)
		}
		name += "." + format
		err := parent.Link(temp, name)
		if err == nil {
			return name, nil
		}
		if !os.IsExist(err) {
			return "", errors.New("无法保存，请确认输出目录可写且支持硬链接")
		}
	}
	return "", errors.New("同名文件太多，请更换输出目录")
}
