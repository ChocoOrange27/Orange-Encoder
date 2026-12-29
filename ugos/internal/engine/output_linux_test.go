// SPDX-License-Identifier: GPL-3.0-only
package engine

import (
	"bytes"
	"os"
	"os/exec"
	"path/filepath"
	"testing"
)

// Model an app that may create a file but cannot reopen it through procfs.
// A regular file handle remains seekable. Decode the result, since a broken
// MP4 second pass can leave valid-looking metadata over corrupt frame data.
func TestReservedOutputWithoutReopen(t *testing.T) {
	if os.Geteuid() == 0 {
		t.Skip("requires unprivileged user")
	}
	src := sample(t)
	before, err := os.ReadFile(src)
	if err != nil {
		t.Fatal(err)
	}
	for _, codec := range []string{"h264", "av1"} {
		t.Run(codec, func(t *testing.T) {
			dir := t.TempDir()
			in, err := os.Open(src)
			if err != nil {
				t.Fatal(err)
			}
			defer in.Close()
			out, err := os.OpenFile(filepath.Join(dir, "输出.part"), os.O_RDWR|os.O_CREATE|os.O_EXCL, 0000)
			if err != nil {
				t.Fatal(err)
			}
			defer out.Close()
			if f, err := os.OpenFile(out.Name(), os.O_RDWR, 0); err == nil {
				f.Close()
				t.Fatal("fixture allows a second open")
			}
			r, err := (Engine{}).EncodeFile(t.Context(), in, out, Options{Format: "mp4", Codec: codec, Quality: 4}, nil)
			if err != nil {
				t.Fatal(err)
			}
			if r.Info.Codec != codec || r.Info.Size < 100 {
				t.Fatal(r.Info)
			}
			if _, err = out.Seek(0, 0); err != nil {
				t.Fatal(err)
			}
			decode := exec.CommandContext(t.Context(), "ffmpeg", "-v", "error", "-xerror", "-threads", "2", "-fd", "0", "-i", "fd:", "-f", "null", "-")
			decode.Stdin = out
			if data, err := decode.CombinedOutput(); err != nil {
				t.Fatalf("decode: %v %s", err, data)
			}
		})
	}
	if after, err := os.ReadFile(src); err != nil || !bytes.Equal(before, after) {
		t.Fatal("source changed")
	}
}

// The helper simulates a failed VPP pass after writing partial data, then
// copies a known-good fixture on the CPU-decoded VA-API attempt. No actual
// GPU is required to verify descriptor reset, reporting and retry limits.
func TestVAAPIDecodeFallback(t *testing.T) {
	src := sample(t)
	for _, tc := range []struct {
		message  string
		attempts int
	}{
		{"Failed to configure output pad on Parsed_scale_vaapi_0", 2},
		{"Error writing trailer: Input/output error", 1},
	} {
		dir := t.TempDir()
		helper := filepath.Join(dir, "ffmpeg")
		script := "#!/bin/sh\ncase \" $* \" in\n*' -hwaccel vaapi '*) head -c 100000 /dev/zero >&3; echo '" + tc.message + "' >&2; exit 1;;\n*' -c:v h264_vaapi '*) cat >&3;;\n*) exit 2;;\nesac\n"
		if err := os.WriteFile(helper, []byte(script), 0700); err != nil {
			t.Fatal(err)
		}
		e := Engine{FFmpeg: helper, Device: os.DevNull}
		var stages []Progress
		result, err := e.Encode(t.Context(), src, filepath.Join(dir, "out.mkv"), Options{Device: "vaapi", Format: "mkv", AudioTracks: []int{1, 2}, Subtitles: []int{3}}, func(p Progress) {
			if p.Percent == 0 {
				stages = append(stages, p)
			}
		})
		if len(stages) != tc.attempts {
			t.Fatal(stages, err)
		}
		if tc.attempts == 1 {
			if err == nil {
				t.Fatal("output failure ignored")
			}
			continue
		}
		info, _ := os.Stat(src)
		if err != nil || result.Info.Size != info.Size() || result.Pipeline != "CPU 解码 + 核显编码" || result.Fallback == "" || result.Encoder != "h264_vaapi" {
			t.Fatal(result, err)
		}
	}
}
