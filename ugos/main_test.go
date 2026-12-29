// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"bytes"
	"context"
	"encoding/json"
	"fmt"
	"net/http/httptest"
	"orangeencoder/internal/engine"
	"os"
	"os/exec"
	"path/filepath"
	"runtime"
	"strings"
	"testing"
	"time"
)

func sandbox(t *testing.T) *queue {
	t.Helper()
	dir := t.TempDir()
	shared := filepath.Join(dir, "shared")
	if err := os.MkdirAll(filepath.Join(shared, "短片", "成片"), 0755); err != nil {
		t.Fatal(err)
	}
	q, err := loadQueue(dir, library{shared: shared}, engine.Engine{Device: filepath.Join(dir, "no-gpu")})
	if err != nil {
		t.Fatal(err)
	}
	return q
}

func request(q *queue, method, url, body, user string) *httptest.ResponseRecorder {
	req := httptest.NewRequest(method, url, strings.NewReader(body))
	req.RemoteAddr = "127.0.0.1:9999"
	if user != "" {
		req.Header.Set("Ugreen-User-ID", "1")
		req.Header.Set("Ugreen-User-Type", user)
	}
	req.Header.Set("Content-Type", "application/json")
	req.Header.Set("X-Orange", "1")
	w := httptest.NewRecorder()
	q.ServeHTTP(w, req)
	return w
}

func TestLoopbackHealth(t *testing.T) {
	q := sandbox(t)
	for _, check := range []struct {
		method, url, addr string
		want              int
	}{
		{"GET", "/api/healthz", "127.0.0.1:2378", 200},
		{"HEAD", "/api/healthz", "127.0.0.1:2378", 200},
		{"GET", "/api/healthz", "192.0.2.1:2378", 401},
		{"POST", "/api/healthz", "127.0.0.1:2378", 401},
		{"GET", "/api/state", "127.0.0.1:2378", 401},
	} {
		r := httptest.NewRequest(check.method, check.url, nil)
		r.RemoteAddr = check.addr
		w := httptest.NewRecorder()
		q.ServeHTTP(w, r)
		if w.Code != check.want || (w.Code == 200 && w.Body.String() != "ok\n") {
			t.Errorf("%+v: %d %s", check, w.Code, w.Body)
		}
	}
}

func TestAccess(t *testing.T) {
	q := sandbox(t)
	for user, code := range map[string]int{"": 401, "admin": 200, "users": 403} {
		r := request(q, "GET", "/api/state", "", user)
		if r.Code != code {
			t.Fatal(r.Code, r.Body)
		}
	}
	if request(q, "POST", "/api/action", `{"action":"start","shell":"ignored"}`, "admin").Code != 400 {
		t.Fatal("unknown fields accepted")
	}
	if request(q, "GET", "/api/list?path=/短片/成片", "", "admin").Code != 200 {
		t.Fatal("cannot list")
	}
	for _, p := range []string{"/", "/短片/../成片", "/短片//x", "短片", "/短片/.hidden", "/短片/\\folder"} {
		if _, err := q.lib.list(p); err == nil {
			t.Fatalf("allowed %q", p)
		}
	}
	if runtime.GOOS == "linux" {
		outside := t.TempDir()
		if err := os.Symlink(outside, filepath.Join(q.lib.shared, "授权")); err != nil {
			t.Fatal(err)
		}
		if _, err := q.lib.list("/授权"); err != nil {
			t.Fatal(err)
		}
		if err := os.Symlink(outside, filepath.Join(q.lib.shared, "短片", "escape")); err != nil {
			t.Fatal(err)
		}
		if _, err := q.lib.output("/短片/escape"); err == nil {
			t.Fatal("child symlink escape")
		}
	}
}

func TestQueueActions(t *testing.T) {
	q := sandbox(t)
	q.jobs = []job{{ID: "1", Src: "/短片/A.mp4", Status: "pending"}}
	for _, a := range []string{"duplicate", "start", "stop", "cancel", "retry"} {
		if a == "retry" {
			q.jobs[0].Diagnostic = "old failure"
		}
		if err := q.action(actionRequest{Action: a, ID: "1"}); err != nil {
			t.Fatal(a, err)
		}
	}
	if len(q.jobs) != 2 || q.jobs[0].Diagnostic != "" || q.jobs[0].Status != "pending" || !q.jobs[1].Independent || q.jobs[1].Status != "pending" {
		t.Fatal(q.jobs)
	}
	yes := true
	if q.edit(editRequest{IDs: []string{"1", "missing"}, Independent: &yes}) == nil || q.jobs[0].Independent {
		t.Fatal("non-atomic edit")
	}
	q.jobs[0].Status = "running"
	q.jobs[1].Status = "queued"
	if err := q.save(); err != nil {
		t.Fatal(err)
	}
	restored, err := loadQueue(filepath.Dir(q.file), q.lib, q.media)
	if err != nil || restored.jobs[0].Status != "failed" || restored.jobs[1].Status != "pending" {
		t.Fatal(restored, err)
	}
}

func TestEncodeQueue(t *testing.T) {
	if _, err := exec.LookPath("ffmpeg"); err != nil {
		t.Skip("ffmpeg unavailable")
	}
	q := sandbox(t)
	input := filepath.Join(q.lib.shared, "短片", "示例.mp4")
	cmd := exec.Command("ffmpeg", "-loglevel", "error", "-f", "lavfi", "-i", "testsrc2=size=160x96:rate=8", "-f", "lavfi", "-i", "sine=frequency=462", "-t", "1", "-threads", "1", "-c:v", "libx264", "-c:a", "aac", input)
	if b, err := cmd.CombinedOutput(); err != nil {
		t.Fatalf("fixture %v %s", err, b)
	}
	before, _ := os.ReadFile(input)
	dir := filepath.Join(q.lib.shared, "短片", "成片")
	reserved := filepath.Join(dir, "示例 - H.264.mp4")
	if err := os.WriteFile(reserved, []byte("existing"), 0644); err != nil {
		t.Fatal(err)
	}
	call := func(method, url, body string) []byte {
		t.Helper()
		w := request(q, method, "/api/"+url, body, "admin")
		if w.Code != 200 {
			t.Fatalf("%s %d %s", url, w.Code, w.Body)
		}
		return w.Body.Bytes()
	}
	for _, device := range []string{"vaapi", "cpu", "auto"} {
		b := call("POST", "add", fmt.Sprintf(`{"paths":["/短片/示例.mp4"],"dest":"/短片/成片","options":{"device":"%s"}}`, device))
		if !bytes.Contains(b, []byte(`"errors":[]`)) {
			t.Fatal(string(b))
		}
	}
	if b := call("GET", "thumb?id="+q.jobs[0].ID, ""); len(b) < 100 || b[0] != 255 {
		t.Fatal("thumbnail")
	}
	ctx, cancel := context.WithCancel(context.Background())
	done := make(chan struct{})
	go func() { defer close(done); q.run(ctx) }()
	defer func() { cancel(); <-done }()
	call("POST", "action", `{"action":"start"}`)
	until := time.Now().Add(time.Minute * 3)
	var state struct {
		Jobs    []job
		Running bool
	}
	for {
		if err := json.Unmarshal(call("GET", "state", ""), &state); err != nil {
			t.Fatal(err)
		}
		if !state.Running {
			break
		}
		if time.Now().After(until) {
			t.Fatal("timeout")
		}
		time.Sleep(100 * time.Millisecond)
	}
	j := state.Jobs
	if len(j) != 3 || j[0].Status != "failed" || !strings.Contains(j[0].Error, "核显") || j[1].Status != "done" || j[2].Status != "done" || j[2].Progress.Fallback == "" || j[1].OutputSize < 100 || j[1].Output == j[2].Output {
		t.Fatalf("%+v", j)
	}
	if j[1].Output != "/短片/成片/示例 - H.264 (2).mp4" || j[2].Output != "/短片/成片/示例 - H.264 (3).mp4" {
		t.Fatalf("codec naming: %v", j)
	}
	if b, _ := os.ReadFile(reserved); string(b) != "existing" {
		t.Fatal("overwritten")
	}
	if b, _ := os.ReadFile(input); !bytes.Equal(b, before) {
		t.Fatal("source changed")
	}
	if files, _ := os.ReadDir(dir); len(files) != 3 {
		t.Fatal("temporary files remain", files)
	}
	call("POST", "action", `{"action":"clear"}`)
	if files, _ := os.ReadDir(dir); len(files) != 3 {
		t.Fatal("clear removed exports")
	}
}
