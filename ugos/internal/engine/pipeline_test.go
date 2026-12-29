// SPDX-License-Identifier: GPL-3.0-only

package engine

import (
	"errors"
	"runtime"
	"slices"
	"strconv"
	"strings"
	"testing"
)

func TestMain10ToVAAPI(t *testing.T) {
	m := Info{Codec: "hevc", Width: 3840, Height: 2016, FPS: 24, Depth: 10, videoIndex: 2, Audio: []Track{{Index: 3}}}
	for _, tc := range []struct {
		codec, filter string
		height        int
		fps           float64
	}{
		{"h264", "scale_vaapi=format=nv12", 0, 0},
		{"h264", "scale_vaapi=w=-2:h=1080:format=nv12,fps=30.000", 1080, 30},
		{"hevc", "scale_vaapi=w=-2:h=720:format=p010le", 720, 0},
	} {
		p, err := makePlan(m, Options{Codec: tc.codec, Device: "auto", Height: tc.height, FPS: tc.fps}.Normalized())
		if err != nil {
			t.Fatal(err)
		}
		steps, err := p.attempts(true)
		if err != nil || len(steps) != 3 || !steps[0].hwDecode || steps[1].hwDecode || !steps[1].hwEncode() || steps[2].hwEncode() {
			t.Fatalf("attempts %+v %v", steps, err)
		}
		for i, step := range steps {
			args := strings.Join(p.args(step, "/dev/dri/renderD128", "fd:"), " ")
			for _, want := range []string{"-protocol_whitelist fd -fd 0", "-i fd: -map 0:2 -map 0:3", "-c:v " + step.encoder, "-fd 3 -f mp4 fd:"} {
				if !strings.Contains(args, want) {
					t.Fatalf("missing %s in %s", want, args)
				}
			}
			if strings.Contains(args, "faststart") || strings.Contains(args, "hwdownload") || step.progress().Pipeline == "" || (step.progress().Fallback != "") != (i > 0) {
				t.Fatal(args, step)
			}
			before, after, _ := strings.Cut(args, "-i fd:")
			if i == 0 {
				for _, want := range []string{"-init_hw_device vaapi=orange:/dev/dri/renderD128", "-filter_hw_device orange", "-hwaccel vaapi -hwaccel_device orange -hwaccel_output_format vaapi"} {
					if !strings.Contains(before, want) {
						t.Errorf("missing %s in %s", want, before)
					}
				}
				if !strings.Contains(after, "-vf "+tc.filter+" ") || strings.Contains(after, "hwupload") || strings.Contains(after, "-profile:v main10") != (tc.codec == "hevc") {
					t.Fatal(after)
				}
			} else if strings.Contains(args, "-hwaccel") || strings.Contains(args, "scale_vaapi") || strings.Contains(args, "hwupload") != (i == 1) {
				t.Fatal(args)
			}
		}
		p.opts.Device = "vaapi"
		if steps, err := p.attempts(true); err != nil || len(steps) != 2 || !steps[1].hwEncode() {
			t.Fatal(steps, err)
		}
		p.source.rotated = true
		if steps, err := p.attempts(true); err != nil || len(steps) != 1 || steps[0].hwDecode || !steps[0].hwEncode() {
			t.Fatal(steps, err)
		}
	}
}

func TestCPUThreadBudget(t *testing.T) {
	current := runtime.GOMAXPROCS(0)
	defer runtime.GOMAXPROCS(current)
	for _, budget := range []int{1, 4, 16} {
		runtime.GOMAXPROCS(budget)
		limit := min(budget, runtime.NumCPU(), 8)
		p, err := makePlan(Info{Codec: "hevc", Width: 1920, Height: 1080, Depth: 8}, Options{Codec: "hevc"}.Normalized())
		if err != nil {
			t.Fatal(err)
		}
		steps, err := p.attempts(true)
		if err != nil || len(steps) != 1 || steps[0].hwEncode() {
			t.Fatal(steps, err)
		}
		args := p.args(steps[0], "ignored", "fd:")
		for flag, expected := range map[string]int{"-filter_threads": min(limit, 4), "-threads": min(limit, 4), "-threads:v": limit} {
			i := slices.Index(args, flag)
			if i < 0 || args[i+1] != strconv.Itoa(expected) {
				t.Fatal(args)
			}
		}
		if !strings.Contains(strings.Join(args, " "), "pools="+strconv.Itoa(limit)+":") {
			t.Fatal(args)
		}
	}
}

func TestVAAPIErrorRetry(t *testing.T) {
	for _, stderr := range []string{
		"Error opening input file fd: Permission denied",
		"Error during demuxing: Input/output error",
		"Error opening output fd: Bad file descriptor",
		"Error muxing a packet: Input/output error",
		"Error writing trailer: No space left on device",
		"Error submitting a packet to the muxer: Broken pipe",
		"Error closing file fd: Stale file handle",
		"Input/output error",
		"Error opening output file fd: Read-only file system",
		"Error while decoding stream: Invalid data found when processing input",
	} {
		if err := processFailure("h264_vaapi", "fd:", 1, stderr); errors.Is(err, errHardware) {
			t.Errorf("retry on IO or input failure: %s", stderr)
		}
	}
	for _, stderr := range []string{
		"Failed setup for format vaapi: hwaccel initialisation returned error. Error while decoding stream",
		"Failed to configure output pad on Parsed_scale_vaapi_0",
		"Failed to sync surface in VAAPI: Input/output error",
		"Failed to open VA display: Permission denied",
	} {
		if err := processFailure("h264_vaapi", "fd:", 1, stderr); !errors.Is(err, errHardware) {
			t.Errorf("missed device failure %s: %v", stderr, err)
		}
	}
}
