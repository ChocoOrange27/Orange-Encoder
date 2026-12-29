// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"encoding/json"
	"net"
	"net/http"
	"os"
	"path/filepath"
	"strings"
	"sync/atomic"
	"testing"
	"time"
)

func TestUGOSDirectoryAPI(t *testing.T) {
	q := sandbox(t)
	// Keep the socket path under Linux's 108-byte limit.
	temp, err := os.MkdirTemp("", "ug-")
	if err != nil {
		t.Fatal(err)
	}
	defer os.Remove(temp)
	socket := filepath.Join(temp, "api")
	ln, err := net.Listen("unix", socket)
	if err != nil {
		t.Fatal(err)
	}
	defer ln.Close()
	folder := filepath.Join(q.lib.shared, "短片", "成片")
	if err := os.WriteFile(filepath.Join(folder, "大电影.mp4"), []byte("test"), 0600); err != nil {
		t.Fatal(err)
	}
	if err := os.Mkdir(filepath.Join(q.lib.shared, "输出"), 0700); err != nil {
		t.Fatal(err)
	}
	var entries = []shareInfo{
		{Key: "ORANGE_SOURCE_DIR", Mapping: "短片/成片", NAS: "/volume1/电影", Path: folder, Permission: "ro"},
		{Key: "ORANGE_OUTPUT_DIR", Mapping: "输出", NAS: "/volume1/成片", Permission: "rw"},
		{Path: filepath.Dir(q.lib.shared), Permission: "rw"},
	}
	api := &http.Server{Handler: http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		if r.Method != "GET" || r.URL.Path != "/v1/storage/shared-directories" || r.Header.Get("Ugreen-Ttk") != "" {
			http.Error(w, "bad request", 400)
			return
		}
		json.NewEncoder(w).Encode(map[string]any{"code": 0, "data": map[string]any{"directories": entries}})
	})}
	defer api.Close()
	go api.Serve(ln)
	q.lib.grants = &grantCache{socket: socket}
	roots := q.lib.roots()
	if len(roots) != 3 || !strings.HasPrefix(roots[0].Name, "素材目录") || roots[0].Writable || !roots[1].Writable || !roots[2].Local {
		t.Fatalf("unexpected roots: %+v", roots)
	}
	v := roots[0].Path
	if q.checkDest(v) == nil || q.checkDest("/输出") != nil || q.checkDest("/短片") == nil {
		t.Error("incorrect grants")
	}
	payload, _ := json.Marshal(map[string]any{"paths": []string{"/volume1/电影/大电影.mp4", folder + "/大电影.mp4", "/volume1/电影2/大电影.mp4", "/短片/成片/大电影.mp4"}})
	r := request(q, "POST", "/api/resolve", string(payload), "admin")
	var got struct{ Paths, Errors []string }
	if json.Unmarshal(r.Body.Bytes(), &got) != nil || len(got.Paths) != 1 || len(got.Errors) != 2 || got.Paths[0] != v+"/大电影.mp4" {
		t.Fatal(r.Body)
	}
	// An explicit empty permission response must not expose stale filesystem links.
	q.lib.grants = &grantCache{expires: time.Now().Add(time.Minute), entries: []shareInfo{}}
	if roots := q.lib.roots(); len(roots) != 1 || !roots[0].Local || q.checkDest("/输出") == nil {
		t.Errorf("revoked shares visible: %+v", roots)
	}
	q.lib.grants = &grantCache{socket: filepath.Join(temp, "unsupported")}
	if q.checkDest("/输出") != nil {
		t.Error("older firmware did not discover grants")
	}
}

// A personal directory may be published as a top-level link even when
// the API's absolute path is only valid in the host namespace.
func TestPersonalLinkAndGrantRefresh(t *testing.T) {
	q := sandbox(t)
	outside := t.TempDir()
	lookupFixture(t, outside, "视频.mp4", "sample")
	link := filepath.Join(q.lib.shared, "profile")
	if err := os.Symlink(outside, link); err != nil {
		t.Fatal(err)
	}
	temp, err := os.MkdirTemp("", "ga-")
	if err != nil {
		t.Fatal(err)
	}
	defer os.Remove(temp)
	socket := filepath.Join(temp, "api")
	listener, err := net.Listen("unix", socket)
	if err != nil {
		t.Fatal(err)
	}
	defer listener.Close()
	var calls atomic.Int32
	srv := &http.Server{Handler: http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		switch calls.Add(1) {
		case 1:
			entries := []shareInfo{
				{Source: "user_granted", Permission: "ro", Path: "/var/packages/old/shared/profile", NAS: outside},
				{Source: "user_granted", Permission: "rw", Mapping: "removed", NAS: "/volume2/未挂载"},
				{Source: "user_granted", Permission: "ro", Mapping: "../bad", NAS: "/volume1/无映射"},
			}
			json.NewEncoder(w).Encode(map[string]any{"code": 0, "data": map[string]any{"directories": entries}})
		case 2:
			w.Write([]byte(`{"code":0,"data":{"directories":[]}}`))
		default:
			w.WriteHeader(403)
		}
	})}
	defer srv.Close()
	go srv.Serve(listener)
	q.lib.grants = &grantCache{socket: socket}
	check := func() accessReport {
		r := request(q, "GET", "/api/directories", "", "admin")
		var got accessReport
		if r.Code != 200 || json.Unmarshal(r.Body.Bytes(), &got) != nil {
			t.Fatal(r.Body)
		}
		return got
	}
	one := check()
	if one.Source != "api" || len(one.Roots) != 2 || one.Roots[0].Path != "/profile" || one.Roots[0].Writable || len(one.Folders) != 4 || one.Folders[0].Origin != "手动授权" || one.Folders[1].Issue == "" || one.Folders[2].Issue == "" {
		t.Fatalf("bad report: %+v", one)
	}
	if f, err := q.lib.open("/profile/视频.mp4", false); err != nil {
		t.Fatal(err)
	} else {
		f.Close()
	}
	if r := request(q, "GET", "/api/state", "", "admin"); strings.Contains(r.Body.String(), outside) {
		t.Fatal("location in ordinary state")
	}
	if report := check(); report.Source != "api" || len(report.Roots) != 1 {
		t.Fatal(report)
	}
	if report := check(); report.Source != "unavailable" || len(report.Roots) != 1 {
		t.Fatal(report)
	}
	if f, err := q.lib.open("/profile/视频.mp4", false); err == nil {
		f.Close()
		t.Fatal("stale link became accessible after denial")
	}
}
