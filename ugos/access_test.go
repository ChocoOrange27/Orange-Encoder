// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"encoding/json"
	"os"
	"path/filepath"
	"strings"
	"testing"
	"time"
)

func TestPersonalAndMultiVolumeAccess(t *testing.T) {
	q := sandbox(t)
	for _, sub := range []string{"@home", "set/second", "set/third", "private"} {
		dir := filepath.Join(q.lib.shared, sub)
		if err := os.MkdirAll(dir, 0700); err != nil {
			t.Fatal(err)
		}
		if err := os.WriteFile(filepath.Join(dir, "片段.mp4"), []byte(sub), 0600); err != nil {
			t.Fatal(err)
		}
	}
	q.lib.grants = &grantCache{expires: time.Now().Add(time.Minute), entries: []shareInfo{
		{Path: "/var/packages/app/shared/@home", Mapping: "@home", NAS: "/home/owner/影片", Permission: "ro"},
		{Key: "ORANGE_EXTRA_DIRS", Path: "/volume2/@appstore/encoder/shared/set/second", Mapping: "set/second", NAS: "/volume2/资料/影片", Permission: "rw"},
		{Key: "ORANGE_EXTRA_DIRS", Path: filepath.Join(q.lib.shared, "stale"), Mapping: "set/third", NAS: "/volume3/资料/影片", Permission: "ro"},
		{Path: filepath.Dir(q.lib.shared), Mapping: "../private", NAS: "/untrusted", Permission: "rw"},
		{Mapping: "missing", NAS: "/volume4/不在线", Permission: "rw"},
	}}
	roots := q.lib.roots()
	if len(roots) != 4 || !roots[3].Local {
		t.Fatalf("lost grants: %+v", roots)
	}
	for i, expected := range []string{"个人文件夹", "存储空间 2", "存储空间 3"} {
		g := roots[i]
		data, _ := json.Marshal(g)
		if !strings.Contains(string(data), expected) || !strings.Contains(g.Name, "影片") || g.Writable != (i == 1) {
			t.Errorf("grant %d: %s", i, data)
		}
		listing, err := q.lib.list(g.Path)
		if err != nil || len(listing.Entries) != 1 {
			t.Fatalf("inaccessible: %+v %v", listing, err)
		}
		nas := q.lib.grants.entries[i].NAS
		if alias := resolveAlias(nas+"/片段.mp4", q.lib.mounts()); alias != listing.Entries[0].Path {
			t.Error(alias)
		}
		if (q.checkDest(g.Path) == nil) != g.Writable {
			t.Fatal("permission mismatch")
		}
	}
	for _, bad := range []string{"/set", "/private", "/@home", "/stale", "/../private"} {
		if _, err := q.lib.list(bad); err == nil {
			t.Fatalf("exposed %s", bad)
		}
	}
	if r := request(q, "GET", "/api/directories", "", "users"); r.Code != 403 {
		t.Fatal(r.Code)
	}
	q.lib.grants.entries = []shareInfo{}
	if len(q.lib.roots()) != 1 {
		t.Fatal("explicitly revoked permissions resurfaced")
	}
}
