// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"context"
	"encoding/base64"
	"encoding/json"
	"io"
	"io/fs"
	"net"
	"net/http"
	"os"
	"path/filepath"
	"slices"
	"strings"
	"sync"
	"time"
)

const localRoot = "/@Orange"

type shareInfo struct {
	Key        string
	Mapping    string `json:"mapping_path"`
	NAS        string `json:"nas_path"`
	Path       string
	Permission string
	Source     string
}

type grantCache struct {
	socket             string
	mu                 sync.Mutex
	expires            time.Time
	entries            []shareInfo
	known, unavailable bool
}

// UGOS authenticates the service by its UID over this local socket. Never
// forward a user's token or use a client-supplied URL to discover grants.
func (c *grantCache) directories(refresh bool) ([]shareInfo, string) {
	if c == nil {
		return nil, "links"
	}
	c.mu.Lock()
	defer c.mu.Unlock()
	if refresh || !time.Now().Before(c.expires) {
		c.entries = nil
		c.unavailable = false
		c.expires = time.Now().Add(3 * time.Second)
		c.fetch()
	}
	if c.unavailable {
		return []shareInfo{}, "unavailable"
	}
	if c.entries == nil {
		return nil, "links"
	}
	return c.entries, "api"
}

func (c *grantCache) fetch() {
	// Only use the legacy discovery method when there is no system API.
	// A refused or interrupted request must not re-enable revoked mounts.
	if _, err := os.Stat(c.socket); err != nil {
		c.unavailable = c.known || !os.IsNotExist(err)
		return
	}
	c.unavailable = true
	client := &http.Client{
		Timeout:       1200 * time.Millisecond,
		CheckRedirect: func(*http.Request, []*http.Request) error { return http.ErrUseLastResponse },
		Transport: &http.Transport{DisableKeepAlives: true, DialContext: func(ctx context.Context, _, _ string) (net.Conn, error) {
			return (&net.Dialer{}).DialContext(ctx, "unix", c.socket)
		}},
	}
	resp, err := client.Get("http://localhost/v1/storage/shared-directories")
	if err != nil {
		return
	}
	defer resp.Body.Close()
	if resp.StatusCode == http.StatusNotFound && !c.known {
		c.unavailable = false
		return
	}
	var result struct {
		Code int
		Data struct{ Directories []shareInfo }
	}
	if resp.StatusCode == http.StatusOK && json.NewDecoder(io.LimitReader(resp.Body, 1<<20)).Decode(&result) == nil && result.Code == 0 {
		c.known, c.unavailable = true, false
		c.entries = result.Data.Directories
		// An explicit response with no grants must hide stale symlinks.
		if c.entries == nil {
			c.entries = []shareInfo{}
		}
	}
}

type mount struct {
	virtual, name, dir, nas    string
	origin, alias, mappedAlias string
	ro, isOutput               bool
}

func (l library) private() mount {
	return mount{virtual: localRoot, name: "应用空间", dir: l.local, origin: "应用自带"}
}

// Only accept app-visible paths from the system grant record. nas_path
// is a label and a matching key, never a path to open.
func grantRelative(shared, dir string) string {
	if !filepath.IsAbs(shared) || !filepath.IsAbs(dir) {
		return ""
	}
	rel, err := filepath.Rel(shared, dir)
	if err != nil || !validMapping(rel) {
		return ""
	}
	return rel
}

func validMapping(rel string) bool {
	return rel != "." && filepath.IsLocal(rel) && fs.ValidPath(filepath.ToSlash(rel)) &&
		!strings.ContainsAny(filepath.ToSlash(rel), "\\\x00\r\n")
}

func (l library) mapped(d shareInfo) mount {
	m := mount{nas: d.NAS, origin: "系统授权", ro: d.Permission != "rw", isOutput: d.Key == "ORANGE_OUTPUT_DIR"}
	switch d.Source {
	case "user_granted":
		m.origin = "手动授权"
	case "external_storage":
		m.origin = "外接存储"
	}
	rel := grantRelative(l.shared, d.Path)
	// Firmware may return an absolute path under a different volume or mount
	// namespace. The documented mapping_path is relative to UGAPP_SHARED_DIR.
	mapped := filepath.FromSlash(strings.TrimSuffix(d.Mapping, "/"))
	if validMapping(mapped) {
		if rel == "" {
			rel = mapped
		} else if rel != mapped {
			if _, err := os.Stat(filepath.Join(l.shared, rel)); os.IsNotExist(err) {
				if st, e := os.Stat(filepath.Join(l.shared, mapped)); e == nil && st.IsDir() {
					rel = mapped
				}
			}
		}
	}
	if rel == "" && d.Mapping == "" {
		rel = l.linkedGrant(d.NAS)
	}
	name := filepath.Base(d.NAS)
	if !visible(name) {
		name = filepath.Base(rel)
	}
	if name == "." || name == "" || name == string(filepath.Separator) {
		name = "未命名目录"
	}
	switch d.Key {
	case "ORANGE_SOURCE_DIR", "ORANGE_EXTRA_DIRS":
		m.origin = "素材目录"
	case "ORANGE_OUTPUT_DIR":
		m.origin = "输出目录"
	}
	m.name = name
	if d.Key == "ORANGE_SOURCE_DIR" || d.Key == "ORANGE_EXTRA_DIRS" || m.isOutput {
		m.name = m.origin + " · " + name
	}
	if rel == "" || !filepath.IsAbs(l.shared) {
		return m
	}
	m.dir = filepath.Join(l.shared, rel)
	m.alias = d.Path
	m.mappedAlias = "/shared/" + filepath.ToSlash(rel)
	// Keep paths in saved queues valid. Reserved names and multi-component
	// mappings get distinct keys, without exposing their parent as a grant.
	m.virtual = "/" + rel
	if filepath.Base(rel) != rel || !visible(rel) {
		m.virtual = "/@grant-" + base64.RawURLEncoding.EncodeToString([]byte(filepath.ToSlash(rel)))
	}
	return m
}

// Match an exact system-created link when the host path has no equivalent
// in this namespace. Never open the supplied NAS path, or guess by basename.
func (l library) linkedGrant(nas string) string {
	if !filepath.IsAbs(nas) || filepath.Dir(nas) == nas {
		return ""
	}
	entries, _ := os.ReadDir(l.shared)
	for _, e := range entries {
		if e.Type()&os.ModeSymlink == 0 || !validMapping(e.Name()) {
			continue
		}
		dir := filepath.Join(l.shared, e.Name())
		target, err := os.Readlink(dir)
		if err == nil && filepath.IsAbs(target) && filepath.Clean(target) == filepath.Clean(nas) {
			return e.Name()
		}
	}
	return ""
}

func (l library) catalog(refresh bool) ([]mount, string) {
	out := []mount{}
	entries, source := l.grants.directories(refresh)
	if entries != nil {
		seen := map[string]int{}
		for _, d := range entries {
			m := l.mapped(d)
			if i, ok := seen[m.virtual]; ok && m.virtual != "" {
				// Keep the more restrictive permission if duplicate records differ.
				out[i].ro = out[i].ro || m.ro
				out[i].isOutput = out[i].isOutput || m.isOutput
				continue
			}
			seen[m.virtual] = len(out)
			out = append(out, m)
		}
	} else {
		// Older systems only expose the individual grant links. Never
		// open the NAS path in a drop event, even during this fallback.
		children, err := os.ReadDir(l.shared)
		if err != nil {
			source = "unavailable"
		}
		for _, d := range children {
			if !visible(d.Name()) || !d.IsDir() && d.Type()&os.ModeSymlink == 0 {
				continue
			}
			dir := filepath.Join(l.shared, d.Name())
			nas, _ := os.Readlink(dir)
			display := d.Name()
			output := false
			for _, setting := range []struct{ key, label string }{{"ORANGE_SOURCE_DIR", "素材目录"}, {"ORANGE_OUTPUT_DIR", "输出目录"}, {"ORANGE_EXTRA_DIRS", "素材目录"}} {
				if v := os.Getenv(setting.key); v != "" && (v == nas || v == dir || d.Name() == setting.key) {
					display = setting.label + " · " + d.Name()
					output = setting.key == "ORANGE_OUTPUT_DIR"
					if nas == "" && filepath.IsAbs(v) {
						nas = v
					}
					break
				}
			}
			out = append(out, mount{virtual: "/" + d.Name(), name: display, dir: dir, nas: nas, isOutput: output, origin: "系统映射"})
		}
	}
	if l.local != "" {
		out = append(out, l.private())
	}
	return out, source
}

func (l library) mounts() []mount {
	all, _ := l.catalog(false)
	return slices.DeleteFunc(all, func(m mount) bool { return m.virtual == "" })
}

func (l library) mountFor(v string) (mount, bool) {
	key, _, _ := strings.Cut(strings.TrimPrefix(v, "/"), "/")
	if "/"+key == localRoot && l.local != "" {
		return l.private(), true
	}
	if _, source := l.grants.directories(false); source == "links" {
		if !visible(key) || !filepath.IsLocal(key) || l.shared == "" {
			return mount{}, false
		}
		return mount{virtual: "/" + key, name: key, dir: filepath.Join(l.shared, key)}, true
	}
	for _, m := range l.mounts() {
		if m.virtual == "/"+key {
			return m, true
		}
	}
	return mount{}, false
}

func (l library) readOnly(v string) bool {
	m, ok := l.mountFor(v)
	return !ok || m.ro
}
