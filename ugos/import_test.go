// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"encoding/json"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
	"time"
)

const exampleAlias = "abcd0123456789ef_示例风景片_4K.mp4"

func incomingRequest(t *testing.T, q *queue, items ...map[string]any) (paths []string, failures []string, choices int) {
	t.Helper()
	b, _ := json.Marshal(map[string]any{"files": items})
	r := request(q, "POST", "/api/resolve", string(b), "admin")
	var got struct {
		Paths, Errors []string
		Choices       []json.RawMessage
	}
	if r.Code != 200 || json.Unmarshal(r.Body.Bytes(), &got) != nil {
		t.Fatalf("resolve failed: %d %s", r.Code, r.Body)
	}
	return got.Paths, got.Errors, len(got.Choices)
}

func TestTranslatedHandoff(t *testing.T) {
	q := sandbox(t)
	// Reproduce a system file mapping that is not a regular directory grant.
	q.lib.grants = &grantCache{entries: []shareInfo{}, expires: time.Now().Add(time.Minute)}
	alias := filepath.Join(q.lib.shared, exampleAlias)
	if err := os.WriteFile(alias, []byte("video"), 0600); err != nil {
		t.Fatal(err)
	}
	paths, failures, n := incomingRequest(t, q, map[string]any{"path": "/shared/" + exampleAlias, "size": 5})
	if n != 0 || len(failures) > 0 || len(paths) != 1 || !strings.HasSuffix(paths[0], "/示例风景片_4K.mp4") {
		t.Fatal(paths, failures, n)
	}
	f, err := q.lib.open(paths[0], false)
	if err != nil {
		t.Fatal(err)
	}
	f.Close()
	byName, errors, choices := incomingRequest(t, q, map[string]any{"name": exampleAlias, "size": 5})
	if len(byName) != 1 || byName[0] != paths[0] || len(errors) != 0 || choices != 0 {
		t.Fatal("single-file name without parent", byName, errors, choices)
	}
	if q.checkDest(filepath.ToSlash(filepath.Dir(paths[0]))) == nil {
		t.Fatal("writable file handoff")
	}
	if err := os.Remove(alias); err != nil {
		t.Fatal(err)
	}
	if f, err := q.lib.open(paths[0], false); err == nil {
		f.Close()
		t.Fatal("expired mapping")
	}
}

func TestTranslatedLookupAndConflict(t *testing.T) {
	q := sandbox(t)
	name := "示例风景片_4K.mp4"
	for i, dir := range []string{"短片/成片", "短片"} {
		if err := os.WriteFile(filepath.Join(q.lib.shared, dir, name), []byte("video"), 0600); err != nil {
			t.Fatal(err)
		}
		paths, failures, n := incomingRequest(t, q, map[string]any{"path": "/temporary/" + exampleAlias, "size": 5, "name": name})
		if len(failures) > 0 || (i == 0 && (len(paths) != 1 || paths[0] != "/短片/成片/"+name || n != 0)) || (i == 1 && (len(paths) != 0 || n != 1)) {
			t.Fatal(i, paths, failures, n)
		}
	}
	paths, failures, n := incomingRequest(t, q, map[string]any{"path": "/temporary/" + exampleAlias, "size": 8})
	if len(paths) != 0 || len(failures) != 1 || n != 0 {
		t.Fatal("mismatched size", paths, failures, n)
	}
	paths, failures, n = incomingRequest(t, q, map[string]any{"path": "/短片/成片/" + name, "size": 5})
	if len(paths) != 1 || paths[0] != "/短片/成片/"+name || len(failures) != 0 || n != 0 {
		t.Fatal(paths, failures, n)
	}
	for _, s := range []string{"/tmp/../" + exampleAlias, "https://host/" + exampleAlias, "//example.org/" + exampleAlias, "/短片/../成片/" + name} {
		paths, failures, n = incomingRequest(t, q, map[string]any{"path": s, "size": 5})
		if len(paths) != 0 || len(failures) != 1 || n != 0 {
			t.Fatal(s, paths, failures, n)
		}
	}
}

func TestExtraDirectoriesAndConfiguredExport(t *testing.T) {
	if _, err := exec.LookPath("ffmpeg"); err != nil {
		t.Skip("ffmpeg unavailable")
	}
	q := sandbox(t)
	var entries []shareInfo
	for _, d := range []string{"短片", "另一个盘", "素材库", "导出"} {
		dir := filepath.Join(q.lib.shared, d)
		if err := os.MkdirAll(dir, 0755); err != nil {
			t.Fatal(err)
		}
		key, mode := "ORANGE_EXTRA_DIRS", "ro"
		if d == "短片" {
			key = "ORANGE_SOURCE_DIR"
		}
		if d == "导出" {
			key, mode = "ORANGE_OUTPUT_DIR", "rw"
		}
		entries = append(entries, shareInfo{Key: key, Path: dir, Permission: mode, NAS: "/volume1/" + d})
	}
	q.lib.grants = &grantCache{expires: time.Now().Add(time.Minute), entries: entries}
	source := filepath.Join(q.lib.shared, "素材库", "示例风景片_4K.mp4")
	cmd := exec.Command("ffmpeg", "-v", "error", "-f", "lavfi", "-i", "testsrc2=size=160x96:rate=8", "-t", "1", "-threads", "1", "-c:v", "libx264", source)
	if b, err := cmd.CombinedOutput(); err != nil {
		t.Fatalf("fixture %v %s", err, b)
	}
	st, err := os.Stat(source)
	if err != nil {
		t.Fatal(err)
	}
	paths, failures, n := incomingRequest(t, q, map[string]any{"path": "/temporary/" + exampleAlias, "size": st.Size()})
	if len(paths) != 1 || paths[0] != "/素材库/示例风景片_4K.mp4" || n != 0 || len(failures) > 0 {
		t.Fatal(paths, failures, n)
	}
	_, failures, n = incomingRequest(t, q, map[string]any{"name": filepath.Base(source)})
	if n != 1 || len(failures) > 0 {
		t.Fatal("require confirmation when no size", n, failures)
	}
	alias := filepath.Join(q.lib.shared, exampleAlias)
	if err := os.Link(source, alias); err != nil {
		t.Fatal(err)
	}
	single, failures, n := incomingRequest(t, q, map[string]any{"path": "/shared/" + exampleAlias, "size": st.Size()})
	if n != 0 || len(failures) > 0 || len(single) != 1 || !strings.HasPrefix(single[0], openedRoot+"/") {
		t.Fatal(single, failures, n)
	}
	failures, err = q.add(t.Context(), addRequest{Paths: append(paths, single...)})
	if err != nil || len(failures) > 0 || len(q.jobs) != 2 {
		t.Fatal(err, failures)
	}
	for _, j := range q.jobs {
		if j.Dest != "/导出" {
			t.Fatal(j.Dest)
		}
	}
	local := localRoot
	if err := q.edit(editRequest{IDs: []string{q.jobs[1].ID}, Dest: &local}); err != nil {
		t.Fatal(err)
	}
	if q.jobs[1].Dest != localRoot {
		t.Fatal("manual output override lost")
	}
}
