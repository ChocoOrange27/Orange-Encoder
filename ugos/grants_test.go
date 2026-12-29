// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"encoding/json"
	"os"
	"path/filepath"
	"testing"
)

func TestApplicationSpaceAndDrop(t *testing.T) {
	q := sandbox(t)
	data := filepath.Dir(q.file)
	for _, name := range []string{"shared/短片/成片/source.mp4", "media/example.mp4"} {
		if err := os.WriteFile(filepath.Join(data, name), []byte("fixture"), 0600); err != nil {
			t.Error(err)
		}
	}
	r := request(q, "GET", "/api/list?path=/@Orange", "", "admin")
	if r.Code != 200 {
		t.Errorf("application space unavailable: %s", r.Body)
	}
	for _, path := range []string{"/@Orange/../queue.json", "/@Orange/.upload-x", "/unknown/file.mp4", "/短片/../queue.json"} {
		if f, err := q.lib.open(path, false); err == nil {
			f.Close()
			t.Fatal(path)
		}
	}
	paths := []string{"/短片/成片/source.mp4", "/短片/成片/source.mp4", "/volume1/private/source.mp4", "/短片/../private/source.mp4", "https://example.org/A.mp4", "/@Orange/example.mp4"}
	payload, _ := json.Marshal(map[string]any{"paths": paths})
	r = request(q, "POST", "/api/resolve", string(payload), "admin")
	var got struct{ Paths, Errors []string }
	if err := json.Unmarshal(r.Body.Bytes(), &got); err != nil || r.Code != 200 || len(got.Paths) != 2 || got.Paths[0] != paths[0] || got.Paths[1] != paths[5] || len(got.Errors) != 3 {
		t.Errorf("unexpected resolve result %d %s", r.Code, r.Body)
	}
	if request(q, "POST", "/api/resolve", string(payload), "users").Code != 403 {
		t.Error("unprivileged resolve")
	}
}
