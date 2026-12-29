// SPDX-License-Identifier: GPL-3.0-only

package engine

import (
	"bytes"
	"context"
	"errors"
	"image/png"
	"math"
	"os"
	"os/exec"
	"path/filepath"
	"runtime"
	"strings"
	"testing"
	"time"
)

func TestPreviewVideoRate(t *testing.T) {
	const sample = `{"format":{"duration":"1.0"},"packets":[{"size":"130","flags":"K_"},{"size":"10","flags":"__"},{"size":"10","flags":"__"}]}`
	// Three fps, ten bytes per ordinary frame. The extra 120 keyframe
	// bytes are charged once per six seconds, or once per shorter movie.
	for _, tc := range []struct {
		length, rate float64
	}{{100, 400}, {2, 720}, {1, 1200}} {
		rate, duration := previewVideoRate([]byte(sample), tc.length)
		if math.Abs(rate-tc.rate) > .001 || duration != 1 {
			t.Fatal(tc, rate, duration)
		}
	}
	if rate, _ := previewVideoRate([]byte(strings.Replace(sample, "__", "K_", 1)), 100); rate != 1200 {
		t.Fatal("multiple keyframes must use the actual packet sum", rate)
	}
	for _, bad := range []string{"{}", "broken", strings.Replace(sample, "1.0", "NaN", 1), strings.Replace(sample, "130", "-1", 1)} {
		if rate, _ := previewVideoRate([]byte(bad), 100); rate != 0 {
			t.Fatal(bad, rate)
		}
	}
}

func TestPreviewWindow(t *testing.T) {
	for _, tc := range []struct {
		width, height, wantW, wantH int
	}{{3840, 2160, 1920, 1080}, {2160, 3840, 608, 1080}, {128, 72, 128, 72}} {
		w := sampleWindow(Info{Width: tc.width, Height: tc.height, Duration: 10})
		if w.width != tc.wantW || w.height != tc.wantH || w.offset != 3 || w.moment != .65 {
			t.Fatal(w)
		}
	}
}

func checkScratchEmpty(t *testing.T, dir string) {
	t.Helper()
	if left, err := os.ReadDir(dir); err != nil || len(left) != 0 {
		t.Fatal("unexpected preview files", left, err)
	}
}

func TestPreviewFile(t *testing.T) {
	src, scratch := sample(t), t.TempDir()
	before, err := os.ReadFile(src)
	if err != nil {
		t.Fatal(err)
	}
	in, err := os.Open(src)
	if err != nil {
		t.Fatal(err)
	}
	defer in.Close()
	e := Engine{Device: filepath.Join(scratch, "missing")}
	o := Options{Device: "auto", Height: 96, Quality: 1, AudioTracks: []int{1, 2}, Subtitles: []int{3}}
	p, err := e.PreviewFile(t.Context(), in, scratch, o)
	if err != nil || p.VideoRate <= 0 || p.Duration <= 0 || p.Duration > 1.5 || p.Offset != 0 ||
		p.MIME != "image/png" || p.Encoder != "libx264" || p.Fallback == "" || p.Pipeline != "CPU 解码 + CPU 编码" {
		t.Fatalf("preview failed: codec=%s rate=%v duration=%v %v", p.Encoder, p.VideoRate, p.Duration, err)
	}
	for _, data := range [][]byte{p.Original, p.Encoded} {
		image, err := png.Decode(bytes.NewReader(data))
		if err != nil || image.Bounds().Dx() != 384 || image.Bounds().Dy() != 192 {
			t.Fatal("bad comparison frame", err)
		}
	}
	if bytes.Equal(p.Original, p.Encoded) {
		t.Fatal("output did not use the scaled trial encode")
	}
	o.Quality = 5
	best, err := e.PreviewFile(t.Context(), in, scratch, o)
	if err != nil || best.VideoRate <= p.VideoRate || !bytes.Equal(best.Original, p.Original) {
		t.Fatal("quality did not change the actual rate or moved the source frame", err, best.VideoRate, p.VideoRate)
	}
	for _, opts := range []Options{{Codec: "prores", Format: "mov"}, {Codec: "copy"}, {Mode: "size", TargetMB: 1}, {Mode: "bitrate", Bitrate: 1000}, {Device: "vaapi"}} {
		if _, err := e.PreviewFile(t.Context(), in, scratch, opts); err == nil {
			t.Fatal("unexpected trial", opts)
		}
	}
	e.FFmpeg = filepath.Join(scratch, "missing-encoder")
	if _, err := e.PreviewFile(t.Context(), in, scratch, Options{}); err == nil {
		t.Fatal("ignored failure to launch encoder")
	}
	ctx, cancel := context.WithCancel(t.Context())
	cancel()
	if _, err := e.PreviewFile(ctx, in, scratch, Options{}); !errors.Is(err, context.Canceled) {
		t.Fatal(err)
	}
	checkScratchEmpty(t, scratch)
	if after, err := os.ReadFile(src); err != nil || !bytes.Equal(before, after) {
		t.Fatal("source changed")
	}
}

func TestPreviewFrameAlignment(t *testing.T) {
	if _, err := exec.LookPath("ffmpeg"); err != nil {
		t.Skip("ffmpeg unavailable")
	}
	if _, err := exec.LookPath("ffprobe"); err != nil {
		t.Skip("ffprobe unavailable")
	}
	// Every frame changes luminance. Even a one-frame mismatch produces a
	// much larger difference than quantizing this flat field.
	path := filepath.Join(t.TempDir(), "luma.mp4")
	cmd := exec.CommandContext(t.Context(), "ffmpeg", "-nostdin", "-v", "error", "-f", "lavfi", "-i",
		"nullsrc=s=160x96:r=12:d=5.58,geq=lum='16+mod(N*47,193)':cb=128:cr=128",
		"-threads:v", "2", "-c:v", "libx264", "-preset", "ultrafast", path)
	if log, err := cmd.CombinedOutput(); err != nil {
		t.Fatal(err, string(log))
	}
	in, err := os.Open(path)
	if err != nil {
		t.Fatal(err)
	}
	defer in.Close()
	if runtime.GOOS == "linux" {
		// A successful trial can now only use the supplied descriptor.
		if err := os.Remove(path); err != nil {
			t.Fatal(err)
		}
	}
	scratch := t.TempDir()
	for _, fps := range []float64{0, 5, 1} {
		p, err := (Engine{}).PreviewFile(t.Context(), in, scratch, Options{FPS: fps, Height: 48})
		// Deliberately seek between frames, 30% of a 67-frame clip.
		if err != nil || math.Abs(p.Offset-1.675) > .001 || p.Duration < 1 || p.Duration > 1.5 {
			t.Fatal(fps, err, p.Offset, p.Duration)
		}
		luma := func(data []byte) int {
			frame, err := png.Decode(bytes.NewReader(data))
			if err != nil {
				t.Fatal(err)
			}
			r, _, _, _ := frame.At(20, 20).RGBA()
			return int(r >> 8)
		}
		if a, b := luma(p.Original), luma(p.Encoded); a-b > 6 || b-a > 6 {
			t.Errorf("different source moments at %v fps: %d and %d", fps, a, b)
		}
	}
	checkScratchEmpty(t, scratch)
}

func TestPreviewLinuxFallbackAndCancellation(t *testing.T) {
	if runtime.GOOS != "linux" {
		t.Skip("requires Linux descriptors and a POSIX helper")
	}
	in, err := os.Open(sample(t))
	if err != nil {
		t.Fatal(err)
	}
	defer in.Close()
	scratch := t.TempDir()
	// /dev/null is accessible but cannot initialize VA-API.
	e := Engine{Device: os.DevNull}
	p, err := e.PreviewFile(t.Context(), in, scratch, Options{Device: "auto"})
	if err != nil || p.Encoder != "libx264" || p.Fallback == "" {
		t.Fatal(p.Encoder, p.Fallback, err)
	}
	e.FFmpeg = filepath.Join(t.TempDir(), "wait")
	if err := os.WriteFile(e.FFmpeg, []byte("#!/bin/sh\nexec sleep 30\n"), 0700); err != nil {
		t.Fatal(err)
	}
	ctx, cancel := context.WithTimeout(t.Context(), time.Second)
	defer cancel()
	if _, err := e.PreviewFile(ctx, in, scratch, Options{}); !errors.Is(err, context.DeadlineExceeded) {
		t.Fatal(err)
	}
	checkScratchEmpty(t, scratch)
}
