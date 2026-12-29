// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"bytes"
	"context"
	"encoding/json"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
	"time"
)

func TestParallelSetting(t *testing.T) {
	q := sandbox(t)
	load := func() *queue {
		t.Helper()
		fresh, err := loadQueue(filepath.Dir(q.file), q.lib, q.media)
		if err != nil {
			t.Fatal(err)
		}
		return fresh
	}
	stateLimit := func() int {
		t.Helper()
		var state struct{ Parallel int }
		if err := json.Unmarshal(request(q, "GET", "/api/state", "", "admin").Body.Bytes(), &state); err != nil {
			t.Fatal(err)
		}
		return state.Parallel
	}
	if stateLimit() != 1 {
		t.Fatal("older installations must start serially")
	}
	for _, limit := range []string{"0", "-1", "4", "2.5", `"2"`, "null"} {
		if w := request(q, "POST", "/api/action", `{"action":"parallel","limit":`+limit+"}", "admin"); w.Code != 400 || stateLimit() != 1 {
			t.Fatal(limit, w.Code, w.Body)
		}
	}
	q.jobs = []job{{ID: "a", Status: "running"}, {ID: "b", Status: "running"}, {ID: "c", Status: "queued"}}
	if err := q.save(); err != nil {
		t.Fatal(err)
	}
	before, _ := os.ReadFile(q.file)
	if w := request(q, "POST", "/api/action", `{"action":"parallel","limit":3}`, "admin"); w.Code != 200 || stateLimit() != 3 {
		t.Fatal(w.Code, w.Body)
	}
	if after, err := os.ReadFile(q.file); err != nil || !bytes.Equal(before, after) {
		t.Fatal("changing the limit rewrote the queue", err)
	}
	fresh := load()
	if fresh.parallel != 3 || len(fresh.active) != 0 || fresh.jobs[0].Status != "failed" || fresh.jobs[1].Status != "failed" || fresh.jobs[2].Status != "pending" {
		t.Fatal("unexpected restart state", fresh.parallel, fresh.jobs)
	}
	if err := q.action(actionRequest{Action: "parallel", Limit: 2}); err != nil || load().parallel != 2 {
		t.Fatal("could not replace setting", err)
	}
	for _, invalid := range []string{"broken", `{"parallel":4}`, `{"parallel":0}`, `{"parallel":1.2}`} {
		if err := os.WriteFile(q.parallelFile(), []byte(invalid), 0600); err != nil || load().parallel != 1 {
			t.Fatal(invalid, err)
		}
	}
	if err := os.Remove(q.parallelFile()); err != nil {
		t.Fatal(err)
	}
	if err := os.Mkdir(q.parallelFile(), 0700); err != nil {
		t.Fatal(err)
	}
	if err := q.action(actionRequest{Action: "parallel", Limit: 3}); err == nil || !strings.Contains(err.Error(), "保存并发设置") || q.parallel != 2 {
		t.Fatal("failed save changed live setting", err, q.parallel)
	}
	if temps, _ := filepath.Glob(filepath.Join(filepath.Dir(q.file), ".queue-*")); len(temps) != 0 {
		t.Fatal("temporary preference files remain", temps)
	}
}

func waitQueue(t *testing.T, q *queue, want string) {
	t.Helper()
	deadline := time.Now().Add(time.Minute)
	for {
		q.mu.Lock()
		var statuses []string
		for _, j := range q.jobs {
			statuses = append(statuses, j.Status)
		}
		active := len(q.active)
		q.mu.Unlock()
		got := strings.Join(statuses, " ")
		if got == want && active == strings.Count(want, "running") {
			return
		}
		if time.Now().After(deadline) {
			t.Fatalf("jobs %q, active %d, want %q", got, active, want)
		}
		time.Sleep(10 * time.Millisecond)
	}
}

func TestParallelDispatch(t *testing.T) {
	q := sandbox(t)
	for _, id := range []string{"a", "b", "c", "d"} {
		q.jobs = append(q.jobs, job{ID: id, Src: "/短片/A.mp4", Status: "pending"})
	}
	// Blocking encoders keep the order deterministic even on fast machines.
	finishC := make(chan struct{})
	ctx, cancel := context.WithCancel(t.Context())
	done := make(chan struct{})
	go func() {
		defer close(done)
		q.schedule(ctx, func(ctx context.Context, j job) (string, int64, error) {
			if j.ID == "c" {
				select {
				case <-finishC:
					return "C.mp4", 123, nil
				case <-ctx.Done():
				}
			}
			<-ctx.Done()
			return "", 0, ctx.Err()
		})
	}()
	defer func() { cancel(); <-done }()
	act := func(a actionRequest) {
		t.Helper()
		if err := q.action(a); err != nil {
			t.Fatal(a, err)
		}
	}
	start := actionRequest{Action: "start"}
	act(start)
	waitQueue(t, q, "running queued queued queued")
	act(actionRequest{Action: "parallel", Limit: 2})
	waitQueue(t, q, "running running queued queued")
	act(actionRequest{Action: "parallel", Limit: 3})
	waitQueue(t, q, "running running running queued")
	act(actionRequest{Action: "parallel", Limit: 1})
	act(actionRequest{Action: "cancel", ID: "b"})
	waitQueue(t, q, "running canceled running queued")
	close(finishC)
	waitQueue(t, q, "running canceled done queued")
	if q.action(actionRequest{Action: "remove", ID: "a"}) == nil {
		t.Fatal("removed an active encoder")
	}
	act(actionRequest{Action: "parallel", Limit: 3})
	waitQueue(t, q, "running canceled done running")
	act(actionRequest{Action: "duplicate", ID: "a"})
	waitQueue(t, q, "running pending canceled done running")
	act(start)
	waitQueue(t, q, "running running canceled done running")
	// Reordering the slice must leave all active IDs cancelable.
	act(actionRequest{Action: "clear"})
	act(actionRequest{Action: "duplicate", ID: "d"})
	act(start)
	waitQueue(t, q, "running running running queued")
	act(actionRequest{Action: "stop"})
	waitQueue(t, q, "canceled canceled canceled pending")
}

func TestParallelStopWithSaveFailure(t *testing.T) {
	q := sandbox(t)
	q.jobs = []job{{ID: "a", Status: "running"}, {ID: "b", Status: "queued"}}
	ctx, cancel := context.WithCancel(t.Context())
	defer cancel()
	q.active["a"] = cancel
	if err := os.Mkdir(q.file, 0700); err != nil {
		t.Fatal(err)
	}
	if err := q.action(actionRequest{Action: "stop"}); err == nil || ctx.Err() == nil || q.jobs[1].Status != "pending" {
		t.Fatal("failed save undid stop", err, q.jobs)
	}
}

func TestParallelShutdown(t *testing.T) {
	q := sandbox(t)
	for _, id := range []string{"a", "b", "c"} {
		q.jobs = append(q.jobs, job{ID: id, Src: "/短片/A.mp4", Status: "pending"})
	}
	if err := q.action(actionRequest{Action: "parallel", Limit: 2}); err != nil {
		t.Fatal(err)
	}
	if err := q.action(actionRequest{Action: "start"}); err != nil {
		t.Fatal(err)
	}
	ctx, cancel := context.WithCancel(t.Context())
	defer cancel()
	cleaning := make(chan struct{}, 3)
	release := make(chan struct{})
	done := make(chan struct{})
	go func() {
		defer close(done)
		q.schedule(ctx, func(ctx context.Context, _ job) (string, int64, error) {
			<-ctx.Done()
			cleaning <- struct{}{}
			<-release
			return "", 0, ctx.Err()
		})
	}()
	waitQueue(t, q, "running running queued")
	cancel()
	for range 2 {
		select {
		case <-cleaning:
		case <-done:
			t.Fatal("shutdown returned before worker cleanup")
		case <-time.After(5 * time.Second):
			t.Fatal("shutdown did not cancel both encoders")
		}
	}
	close(release)
	select {
	case <-done:
	case <-time.After(5 * time.Second):
		t.Fatal("dispatcher did not exit after cleanup")
	}
	waitQueue(t, q, "canceled canceled queued")
}

func TestParallelPublish(t *testing.T) {
	for _, name := range []string{"ffmpeg", "ffprobe"} {
		if _, err := exec.LookPath(name); err != nil {
			t.Skip(name, "unavailable")
		}
	}
	q := sandbox(t)
	src := filepath.Join(q.lib.shared, "短片", "A.mp4")
	if log, err := exec.CommandContext(t.Context(), "ffmpeg", "-v", "error", "-f", "lavfi", "-i", "testsrc2=s=160x96:r=8:d=1", "-threads", "1", "-c:v", "libx264", src).CombinedOutput(); err != nil {
		t.Fatal(err, string(log))
	}
	dst := filepath.Join(q.lib.shared, "短片", "成片")
	reserved := filepath.Join(dst, "A - H.264.mp4")
	if err := os.WriteFile(reserved, []byte("existing"), 0644); err != nil {
		t.Fatal(err)
	}
	if bad, err := q.add(t.Context(), addRequest{Paths: []string{"/短片/A.mp4", "/短片/A.mp4", "/短片/A.mp4"}, Dest: "/短片/成片"}); err != nil || len(bad) != 0 {
		t.Fatal(err, bad)
	}
	ctx, cancel := context.WithCancel(t.Context())
	done := make(chan struct{})
	go func() { defer close(done); q.run(ctx) }()
	defer func() { cancel(); <-done }()
	for _, action := range []actionRequest{{Action: "parallel", Limit: 3}, {Action: "start"}} {
		if err := q.action(action); err != nil {
			t.Fatal(err)
		}
	}
	waitQueue(t, q, "done done done")
	q.mu.Lock()
	defer q.mu.Unlock()
	seen := map[string]bool{}
	for _, j := range q.jobs {
		if seen[j.Output] || j.OutputSize < 100 {
			t.Fatal("duplicate or empty output", j)
		}
		seen[j.Output] = true
	}
	if b, err := os.ReadFile(reserved); err != nil || string(b) != "existing" {
		t.Fatal("overwrote existing file", err)
	}
	if files, err := os.ReadDir(dst); err != nil || len(files) != 4 {
		t.Fatal("missing output or leaked temporary file", err, files)
	}
}
