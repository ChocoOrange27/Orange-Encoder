// SPDX-License-Identifier: GPL-3.0-only

package engine

import (
	"bytes"
	"context"
	"errors"
	"image/jpeg"
	"math"
	"os"
	"os/exec"
	"path/filepath"
	"slices"
	"strings"
	"testing"
)

func TestOptions(t *testing.T) {
	if d := (Options{}).Normalized(); d.Device != "cpu" || d.Format != "mp4" || d.Codec != "h264" || d.Quality != 3 {
		t.Fatalf("defaults %+v", d)
	}
	if !Supported("影片.MOV") || Supported("playlist.m3u8") || Supported("x.mp4.exe") {
		t.Fatal("extension filter")
	}
	for _, o := range []Options{
		{Format: "mov", Codec: "vp9"}, {Format: "hls"}, {Codec: "-y"}, {Device: "/dev/sda"},
		{Device: "vaapi", Codec: "av1"}, {Height: 719}, {FPS: math.Inf(1)}, {Mode: "size", TargetMB: math.NaN()},
		{Mode: "size", TargetMB: 20, Audio: "copy"}, {Mode: "bitrate", Bitrate: 47},
		{Audio: "libopus"}, {Audio: "mute", AudioTracks: []int{2}}, {AudioKbps: 10000},
		{Subtitles: []int{-1}}, {AudioTracks: []int{1, 1}}, {Speed: "slow;id"}, {Codec: "copy", Height: 720},
	} {
		if Validate(o) == nil {
			t.Errorf("accepted %+v", o)
		}
	}
}

func TestProbeSelection(t *testing.T) {
	data := []byte(`{"streams":[
        {"index":0,"codec_name":"mjpeg","codec_type":"video","width":256,"height":256,"disposition":{"attached_pic":1,"default":1}},
        {"index":1,"codec_name":"h264","codec_type":"video","width":160,"height":90},
        {"index":2,"codec_name":"hevc","codec_type":"video","width":1920,"height":1080,"pix_fmt":"yuv420p10le","duration":"2.5","avg_frame_rate":"0/0","r_frame_rate":"24000/1001","side_data_list":[{"rotation":-90}],"disposition":{"default":1}},
        {"index":3,"codec_name":"aac","codec_type":"audio","tags":{"title":"配音","language":"chi"},"channels":2,"disposition":{"default":1}}
    ]}`)
	m, err := parseInfo(data, 1234)
	if err != nil || m.videoIndex != 2 || m.Width != 1080 || m.Height != 1920 || m.Depth != 10 || m.FPS != 24000.0/1001 || m.Duration != 2.5 || m.Size != 1234 || len(m.Audio) != 1 || m.Audio[0].Title != "配音" || !m.Audio[0].Default {
		t.Fatalf("unexpected info %+v, %v", m, err)
	}
}

func TestRateAndHardware(t *testing.T) {
	m := Info{Duration: 100, Width: 1920, Height: 1080, Depth: 10, Codec: "hevc", Audio: []Track{{Index: 1}, {Index: 2, Default: true}}, Subtitles: []Track{{Index: 3, Codec: "hdmv_pgs_subtitle"}}}
	o := Options{Codec: "hevc", Mode: "size", TargetMB: 10, Device: "auto", Height: 720}.Normalized()
	p, err := makePlan(m, o)
	if err != nil || p.kbps != 628 || !slices.Contains(p.maps, "0:2") {
		t.Fatalf("plan %+v, %v", p, err)
	}
	hw, _, err := p.firstEncoder(true)
	if err != nil || hw != "hevc_vaapi" {
		t.Fatal(hw, err)
	}
	cmd := strings.Join(p.args(attempt{encoder: hw}, "/dev/dri/renderD128", "out.mp4"), " ")
	for _, want := range []string{"-vaapi_device /dev/dri/renderD128", "scale=-2:720:flags=lanczos,format=p010le,hwupload", "-profile:v main10", "-b:v 628k", "-tag:v hvc1", "-protocol_whitelist fd", "-i fd:"} {
		if !strings.Contains(cmd, want) {
			t.Errorf("missing %q in %s", want, cmd)
		}
	}
	p.kbps = 200
	if enc, why, err := p.firstEncoder(true); enc != "libx265" || why == "" || err != nil {
		t.Fatal(enc, why, err)
	}
	p.opts.Device = "vaapi"
	if _, _, err := p.firstEncoder(false); err == nil {
		t.Fatal("manual hardware must fail")
	}
	o.TargetMB = 1
	if _, err := makePlan(m, o); err == nil {
		t.Fatal("cannot fit audio")
	}
	o.Mode = "quality"
	o.Subtitles = []int{3}
	if _, err := makePlan(m, o); err == nil {
		t.Fatal("PGS must not be converted to text")
	}
	o.Format = "mkv"
	p, err = makePlan(m, o)
	if err != nil || !slices.Contains(p.maps, "copy") {
		t.Fatal(p, err)
	}
	if p.verify(Info{Audio: []Track{{}}, Subtitles: []Track{{}}, Depth: 10, Duration: 50, Codec: "hevc"}) == nil {
		t.Error("accepted truncated movie")
	}
}

func sample(t *testing.T) string {
	t.Helper()
	for _, name := range []string{"ffmpeg", "ffprobe"} {
		if _, err := exec.LookPath(name); err != nil {
			t.Skipf("%s unavailable", name)
		}
	}
	dir := t.TempDir()
	sub := filepath.Join(dir, "subtitle.srt")
	if err := os.WriteFile(sub, []byte("1\n00:00:00,001 --> 00:00:01,000\nOrange\n"), 0600); err != nil {
		t.Fatal(err)
	}
	src := filepath.Join(dir, "-片段 & 1.mkv")
	cmd := exec.CommandContext(t.Context(), "ffmpeg", "-v", "error", "-nostdin", "-n", "-f", "lavfi", "-i", "testsrc2=s=384x192:r=12:d=1.25",
		"-f", "lavfi", "-i", "anullsrc=r=48000:cl=stereo:d=1.25", "-i", sub,
		"-map", "0:v:0", "-map", "1:a:0", "-map", "1:a:0", "-map", "2:s:0",
		"-disposition:a:0", "0", "-disposition:a:1", "default", "-metadata:s:a:1", "language=chi",
		"-c:v", "libx264", "-threads:v", "2", "-preset", "ultrafast", "-c:a", "aac", "-c:s", "srt", src)
	if log, err := cmd.CombinedOutput(); err != nil {
		t.Fatalf("fixture: %v %s", err, log)
	}
	return src
}

func TestEncode(t *testing.T) {
	src := sample(t)
	e := Engine{Device: filepath.Join(t.TempDir(), "absent")}
	ctx := t.Context()
	info, err := e.Probe(ctx, src)
	if err != nil || len(info.Audio) != 2 || len(info.Subtitles) != 1 || info.Width != 384 || !info.Audio[1].Default {
		t.Fatal(info, err)
	}
	jpegData, err := e.Thumbnail(ctx, src)
	if err != nil {
		t.Fatal(err)
	}
	thumb, err := jpeg.DecodeConfig(bytes.NewReader(jpegData))
	if err != nil || thumb.Width != 320 || thumb.Height != 160 {
		t.Fatal(thumb, err)
	}
	for _, tc := range []struct {
		name                string
		opts                Options
		audio, subs, height int
		codec               string
	}{
		{"default", Options{}, 1, 0, 192, "h264"},
		{"CPU fallback", Options{Device: "auto", Height: 96, FPS: 10, AudioTracks: []int{1, 2}, Subtitles: []int{3}}, 2, 1, 96, "h264"},
		{"HEVC size", Options{Format: "mkv", Codec: "hevc", Mode: "size", TargetMB: 0.1, Speed: "fast", Audio: "mute"}, 0, 0, 192, "hevc"},
		{"copy", Options{Format: "mkv", Codec: "copy", Audio: "copy", Subtitles: []int{3}}, 1, 1, 192, "h264"},
		{"VP9", Options{Format: "webm", Codec: "vp9", Speed: "fast", Subtitles: []int{3}}, 1, 1, 192, "vp9"},
		{"ProRes", Options{Format: "mov", Codec: "prores"}, 1, 0, 192, "prores"},
		{"AV1", Options{Format: "webm", Codec: "av1", Speed: "fast", Mode: "bitrate", Bitrate: 400}, 1, 0, 192, "av1"},
	} {
		t.Run(tc.name, func(t *testing.T) {
			dst := filepath.Join(t.TempDir(), "输出.tmp")
			var progress []float64
			r, err := e.Encode(t.Context(), src, dst, tc.opts, func(p Progress) { progress = append(progress, p.Percent) })
			if err != nil || r.Info.Height != tc.height || r.Info.Codec != tc.codec || len(r.Info.Audio) != tc.audio || len(r.Info.Subtitles) != tc.subs {
				t.Fatal(r, err)
			}
			if len(progress) < 3 || progress[0] != 0 || progress[len(progress)-1] != 100 || !slices.IsSorted(progress) {
				t.Fatal(progress)
			}
			if (tc.opts.Device == "auto") != (r.Fallback != "") {
				t.Fatal(r)
			}
			if tc.name == "default" && r.Info.Audio[0].Language != "chi" {
				t.Fatal("preferred audio missing")
			}
		})
	}
}

func TestCancelAndProtect(t *testing.T) {
	src := sample(t)
	e := Engine{Device: filepath.Join(t.TempDir(), "absent")}
	dst := filepath.Join(t.TempDir(), "new.mp4")
	ctx, cancel := context.WithCancel(t.Context())
	defer cancel()
	_, err := e.Encode(ctx, src, dst, Options{}, func(p Progress) {
		if p.Percent > 0 {
			cancel()
		}
	})
	if !errors.Is(err, context.Canceled) {
		t.Fatal(err)
	}
	if _, err := os.Stat(dst); !errors.Is(err, os.ErrNotExist) {
		t.Fatal("partial file left behind")
	}
	if _, err := e.Encode(t.Context(), src, dst, Options{Device: "vaapi"}, nil); err == nil || !strings.Contains(err.Error(), "核显") {
		t.Fatal("missing hardware", err)
	}
	if _, err := e.Encode(t.Context(), src, src, Options{}, nil); err == nil {
		t.Fatal("opened existing output")
	}
	if _, err := e.Probe(t.Context(), src); err != nil {
		t.Fatal("source damaged", err)
	}
	playlist := []byte("ffconcat version 1.0\nfile '" + filepath.Base(src) + "'\n")
	if err := os.WriteFile(dst, playlist, 0600); err != nil {
		t.Fatal(err)
	}
	if _, err := e.Probe(t.Context(), dst); err == nil {
		t.Fatal("playlist accepted as local video")
	}
	if _, err := e.Thumbnail(t.Context(), dst); err == nil {
		t.Fatal("playlist thumbnail generated")
	}
}

// A readable/writable character device is necessary but not sufficient.
// /dev/null lets this test exercise a real VAAPI initialization failure in
// the Linux VM without relying on a GPU or touching a system render node.
func TestHardwareInitFailure(t *testing.T) {
	if os.DevNull != "/dev/null" {
		t.Skip("Linux device test")
	}
	e := Engine{Device: os.DevNull}
	if !e.Hardware() {
		t.Skip("null device unavailable")
	}
	src := sample(t)
	dst := filepath.Join(t.TempDir(), "fallback.mp4")
	_, err := e.Encode(t.Context(), src, dst, Options{Device: "vaapi"}, nil)
	if !errors.Is(err, errHardware) {
		t.Fatalf("manual mode: %v", err)
	}
	var attempted []string
	result, err := e.Encode(t.Context(), src, dst, Options{Device: "auto"}, func(p Progress) {
		if len(attempted) == 0 || attempted[len(attempted)-1] != p.Pipeline {
			attempted = append(attempted, p.Pipeline)
		}
	})
	if err != nil || result.Fallback == "" || result.Pipeline != "CPU 解码 + CPU 编码" || !slices.Equal(attempted, []string{"核显解码 + 核显编码", "CPU 解码 + 核显编码", "CPU 解码 + CPU 编码"}) {
		t.Fatal(attempted, result, err)
	}
}

func TestFileOwnership(t *testing.T) {
	src := sample(t)
	root, err := os.OpenRoot(filepath.Dir(src))
	if err != nil {
		t.Fatal(err)
	}
	defer root.Close()
	in, err := root.Open(filepath.Base(src))
	if err != nil {
		t.Fatal(err)
	}
	defer in.Close()
	out, err := root.OpenFile(".orange.part", os.O_RDWR|os.O_CREATE|os.O_EXCL, 0640)
	if err != nil {
		t.Fatal(err)
	}
	defer out.Close()
	var e Engine
	if _, err := e.ProbeFile(t.Context(), in); err != nil {
		t.Fatal(err)
	}
	if _, err := e.ThumbnailFile(t.Context(), in); err != nil {
		t.Fatal(err)
	}
	result, err := e.EncodeFile(t.Context(), in, out, Options{Codec: "copy", Audio: "mute"}, nil)
	if err != nil {
		t.Fatal(err)
	}
	if _, err := e.EncodeFile(t.Context(), in, out, Options{}, nil); err == nil {
		t.Fatal("opened nonempty output")
	}
	if st, err := out.Stat(); err != nil || st.Size() != result.Info.Size {
		t.Fatal(st, err)
	}
	if _, err := in.Stat(); err != nil {
		t.Fatal(err)
	}
}
