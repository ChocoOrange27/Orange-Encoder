// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"encoding/json"
	"os"
	"path/filepath"
	"runtime"
	"testing"
)

func TestDestinationStatus(t *testing.T) {
	q := sandbox(t)
	q.jobs = []job{
		{ID: "a", Src: "/短片/成片/demo.mp4", Status: "pending"},
		{ID: "b", Src: "/短片/demo.mp4", Dest: "/短片/成片", Status: "pending"},
		{ID: "c", Src: "/短片/demo.mp4", Dest: "/短片/已移除", Status: "pending"},
	}
	var listing struct{ Writable *bool }
	r := request(q, "GET", "/api/list?path=/短片/成片", "", "admin")
	if err := json.Unmarshal(r.Body.Bytes(), &listing); err != nil || listing.Writable == nil || !*listing.Writable {
		t.Errorf("writable child: %s", r.Body)
	}
	checkDestinations(t, q, true, true, false)
	if q.action(actionRequest{Action: "start"}) == nil || q.jobs[0].Status != "pending" {
		t.Error("start must reject a missing destination without changing the queue")
	}
}

func checkDestinations(t *testing.T, q *queue, want ...bool) {
	t.Helper()
	var s struct {
		Jobs []struct{ OutputWritable *bool }
	}
	r := request(q, "GET", "/api/state", "", "admin")
	if err := json.Unmarshal(r.Body.Bytes(), &s); err != nil || len(s.Jobs) != len(want) {
		t.Fatal("unexpected state", err, r.Body)
	}
	for i, job := range s.Jobs {
		if job.OutputWritable == nil || *job.OutputWritable != want[i] {
			t.Errorf("job %d: wrong output permission, expected %v", i, want[i])
		}
	}
}

func TestMixedDirectoryPermissions(t *testing.T) {
	if runtime.GOOS != "linux" || os.Getuid() == 0 {
		t.Skip("requires unprivileged Linux user")
	}
	q := sandbox(t)
	root := filepath.Join(q.lib.shared, "短片")
	child := filepath.Join(root, "成片")
	chmod := func(name string, mode os.FileMode) {
		t.Helper()
		if err := os.Chmod(name, mode); err != nil {
			t.Fatal(err)
		}
	}
	defer chmod(root, 0755)
	q.jobs = []job{
		{ID: "a", Src: "/短片/成片/demo.mp4", Status: "pending"},
		{ID: "b", Src: "/短片/demo.mp4", Dest: "/短片/成片", Status: "pending"},
		{ID: "c", Src: "/短片/demo.mp4", Status: "pending"},
	}
	chmod(root, 0555)
	checkDestinations(t, q, true, true, false)
	if err := q.checkDest("/短片/成片"); err != nil {
		t.Fatal(err)
	}
	chmod(root, 0755)
	chmod(child, 0555)
	checkDestinations(t, q, false, false, true)
	if q.checkDest("/短片/成片") == nil || q.action(actionRequest{Action: "start"}) == nil {
		t.Fatal("read-only destination accepted")
	}
	chmod(child, 0644)
	checkDestinations(t, q, false, false, true)
	chmod(child, 0755)
	checkDestinations(t, q, true, true, true)
	if err := q.action(actionRequest{Action: "start"}); err != nil {
		t.Fatal(err)
	}
}
