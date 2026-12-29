// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"bytes"
	"context"
	"encoding/json"
	"orangeencoder/internal/engine"
	"os"
	"os/exec"
	"path/filepath"
	"testing"
)

func TestPreviewAPI(t *testing.T) {
	q := sandbox(t)
	if _, err := exec.LookPath("ffmpeg"); err != nil {
		t.Skip("No ffmpeg")
	}
	src := filepath.Join(q.lib.shared, "短片", "测试.mp4")
	if b, err := exec.Command("ffmpeg", "-v", "error", "-f", "lavfi", "-i", "testsrc2=s=240x128:r=15:d=3", "-c:v", "libx264", "-threads", "1", src).CombinedOutput(); err != nil {
		t.Fatal(err, string(b))
	}
	if bad, err := q.add(context.Background(), addRequest{Paths: []string{"/短片/测试.mp4", "/短片/测试.mp4"}}); err != nil || len(bad) > 0 {
		t.Fatal(err, bad)
	}
	one, two := q.jobs[0], q.jobs[1]
	if one.PreviewKey == "" || two.PreviewKey != one.PreviewKey {
		t.Fatal("missing source identity")
	}
	req := previewRequest{ID: one.ID, Options: one.Options, Quality: 4}
	send := func(action string, want int) []byte {
		t.Helper()
		b, _ := json.Marshal(req)
		w := request(q, "POST", "/api/preview"+action, string(b), "admin")
		if w.Code != want {
			t.Fatalf("%s: %d %.250s", action, w.Code, w.Body.String())
		}
		return w.Body.Bytes()
	}
	if request(q, "POST", "/api/preview", "{}", "users").Code != 403 || request(q, "POST", "/api/preview", `{"path":"/tmp/unsafe"}`, "admin").Code != 400 {
		t.Fatal("untrusted preview")
	}
	before, _ := os.ReadFile(q.file)
	var p engine.Preview
	if err := json.Unmarshal(send("", 200), &p); err != nil || p.VideoRate <= 0 || len(p.Original) == 0 || len(p.Encoded) == 0 {
		t.Fatal(err, p.VideoRate)
	}
	if after, _ := os.ReadFile(q.file); !bytes.Equal(before, after) {
		t.Fatal("preview wrote to queue")
	}
	if entries, _ := os.ReadDir(q.lib.local); len(entries) != 0 {
		t.Fatal(entries)
	}
	req.Quality = 6
	send("", 400)
	req.Quality = 4
	req.Options.Height = 360
	send("", 400)
	req.Options = one.Options
	q.active[two.ID] = func() {}
	send("", 400)
	delete(q.active, two.ID)
	req.BatchIDs = []string{one.ID, "stale"}
	send("/apply", 400)
	if q.jobs[0].Options.Quality != 3 {
		t.Fatal("partial edit")
	}
	req.BatchIDs = []string{one.ID, two.ID}
	send("/apply", 200)
	if q.jobs[1].Options.Quality != 4 || q.jobs[0].Independent {
		t.Fatal(q.jobs)
	}
	send("/apply", 400)
	req.BatchIDs = nil
	req.Options = q.jobs[0].Options
	req.Quality = 2
	send("/apply", 200)
	if !q.jobs[0].Independent || q.jobs[0].Options.Quality != 2 || q.jobs[1].Options.Quality != 4 {
		t.Fatal(q.jobs)
	}
	req.Options = q.jobs[0].Options
	if err := os.Remove(src); err != nil {
		t.Fatal(err)
	}
	send("", 400)
	send("/apply", 400)
}

func TestOutputCodecName(t *testing.T) {
	for codec, name := range map[string]string{"h264": "H.264", "hevc": "H.265", "prores": "ProRes", "av1": "AV1", "vp9": "VP9", "mpeg2video": "MPEG2VIDEO", "../x": "Video"} {
		if codecLabel(codec) != name {
			t.Errorf("%s = %s", codec, codecLabel(codec))
		}
	}
}
