// SPDX-License-Identifier: GPL-3.0-only

package engine

import (
	"bytes"
	"context"
	"encoding/json"
	"errors"
	"fmt"
	"image/png"
	"math"
	"os"
	"os/exec"
	"path/filepath"
	"runtime"
	"strings"
	"time"
)

// Preview contains two lossless comparison frames and the measured video-only
// rate in bits/s. Duration is the actual sample length, not the source length.
type Preview struct {
	Original  []byte  `json:"original"`
	Encoded   []byte  `json:"encoded"`
	MIME      string  `json:"mime"`
	VideoRate float64 `json:"videoRate"`
	Duration  float64 `json:"duration"`
	Offset    float64 `json:"offset"`
	Encoder   string  `json:"encoder"`
	Pipeline  string  `json:"pipeline"`
	Fallback  string  `json:"fallback"`
}

const previewByteLimit = 128 << 20

type previewWindow struct {
	offset, moment float64
	width, height  int
}

func sampleWindow(m Info) previewWindow {
	scale := min(1., 1920./float64(m.Width), 1080./float64(m.Height))
	w := previewWindow{
		width:  max(1, int(math.Round(float64(m.Width)*scale))),
		height: max(1, int(math.Round(float64(m.Height)*scale))),
	}
	if m.Duration > 3 {
		w.offset = min(m.Duration*.3, m.Duration-2)
	}
	if m.Duration > .5 {
		w.moment = min(.65, m.Duration*.32)
	}
	return w
}

// PreviewFile only reads from the authorized source handle, which remains
// owned by the caller. scratchDir is the application's private cache directory.
func (e Engine) PreviewFile(ctx context.Context, f *os.File, scratchDir string, opts Options) (Preview, error) {
	if err := ctx.Err(); err != nil {
		return Preview{}, err
	}
	o := opts.Normalized()
	if o.Mode != "quality" || o.Codec == "copy" || o.Codec == "prores" {
		return Preview{}, errors.New("画质试算仅支持按画质压缩的 H.264、H.265、VP9 和 AV1")
	}
	if err := Validate(o); err != nil {
		return Preview{}, err
	}
	if !filepath.IsAbs(scratchDir) {
		return Preview{}, errors.New("应用缓存目录不可用")
	}
	ctx, cancel := context.WithTimeout(ctx, 90*time.Second)
	defer cancel()
	m, err := e.ProbeFile(ctx, f)
	if err != nil {
		return Preview{}, err
	}
	if m.videoDuration > 0 && m.videoDuration < m.Duration {
		m.Duration = m.videoDuration
	}
	if m.Duration <= 0 {
		return Preview{}, errors.New("无法确定原片时长，无法试算")
	}
	o.Audio, o.AudioTracks, o.Subtitles = "mute", nil, nil
	p, err := makePlan(m, o)
	if err != nil {
		return Preview{}, err
	}
	window := sampleWindow(m)
	p.preview = &window
	out, err := os.CreateTemp(scratchDir, ".orange-preview-*")
	if err != nil {
		return Preview{}, errors.New("无法在应用缓存中创建试算片段")
	}
	if runtime.GOOS == "linux" {
		// Only the open file descriptor is needed, even across retries. An
		// interrupted service cannot leave an unpublished clip in the cache.
		if err := os.Remove(out.Name()); err != nil {
			out.Close()
			return Preview{}, errors.New("无法清理试算缓存")
		}
	} else {
		defer os.Remove(out.Name())
	}
	defer out.Close()

	prog, err := e.executePlan(ctx, p, f, out, nil)
	if err != nil {
		return Preview{}, err
	}
	if st, err := out.Stat(); err != nil || st.Size() <= 0 || st.Size() >= previewByteLimit {
		return Preview{}, errors.New("试算片段为空或过大，请降低分辨率后重试")
	}
	probe := e.FFprobe
	if probe == "" {
		probe = "ffprobe"
	}
	args := []string{"-v", "error", "-of", "json", "-select_streams", "v:0", "-show_entries", "packet=size,flags:format=duration"}
	data, err := previewOutput(ctx, probe, out, 1<<20, append(args, inputArgs(2)...)...)
	if err != nil {
		return Preview{}, err
	}
	rate, duration := previewVideoRate(data, m.Duration)
	if rate <= 0 {
		return Preview{}, errors.New("无法测量试算片段的视频码率")
	}
	result := Preview{
		VideoRate: rate, Duration: duration, Offset: window.offset, MIME: "image/png",
		Encoder: prog.Encoder, Pipeline: prog.Pipeline, Fallback: prog.Fallback,
	}
	// Very short or sparse clips may not have a frame at the requested
	// moment. In that case compare the first frame on both sides.
	for {
		result.Original, err = e.previewFrame(ctx, f, m.videoIndex, window, window.offset, o.FPS)
		if err == nil {
			result.Encoded, err = e.previewFrame(ctx, out, 0, window, 0, 0)
		}
		if err == nil {
			return result, nil
		}
		if window.moment == 0 || !errors.Is(err, errPreviewFrame) {
			return Preview{}, err
		}
		window.moment = 0
	}
}

// Follow the desktop estimate: the first keyframe of a short sample is too
// expensive to charge every 1.4 seconds of a long movie.
func previewVideoRate(data []byte, sourceDuration float64) (float64, float64) {
	var report struct {
		Format  struct{ Duration string }
		Packets []struct {
			Size  json.RawMessage
			Flags string
		}
	}
	if json.Unmarshal(data, &report) != nil || len(report.Packets) == 0 || !(sourceDuration > 0) {
		return 0, 0
	}
	duration := positive(report.Format.Duration)
	if duration == 0 {
		return 0, 0
	}
	var first, other float64
	keys := 0
	for i, packet := range report.Packets {
		size := probeNumber(packet.Size)
		if size <= 0 || size > previewByteLimit {
			return 0, 0
		}
		if i == 0 {
			first = size
		} else {
			other += size
		}
		if strings.Contains(packet.Flags, "K") {
			keys++
		}
	}
	n := float64(len(report.Packets))
	rate := 8 * (first + other) / duration
	if keys == 1 && n > 1 && sourceDuration > duration {
		fps := n / duration
		interval := min(250., fps*6, sourceDuration*fps)
		regular := other / (n - 1)
		rate = 8 * fps * (regular + min(1., 1/interval)*(first-regular))
	}
	if !(rate > 0) || rate > 1e13 {
		return 0, 0
	}
	return rate, duration
}

func previewOutput(ctx context.Context, binary string, f *os.File, limit int, args ...string) ([]byte, error) {
	if _, err := f.Seek(0, 0); err != nil {
		return nil, errors.New("无法定位试算视频")
	}
	buf := cappedBuffer{limit: limit}
	cmd := exec.CommandContext(ctx, binary, args...)
	cmd.Stdin, cmd.Stdout = f, &buf
	err := cmd.Run()
	if ctx.Err() != nil {
		return nil, ctx.Err()
	}
	if err != nil || buf.data.Len() == limit {
		return nil, errors.New("无法读取试算片段或对比画面")
	}
	return buf.data.Bytes(), nil
}

var errPreviewFrame = errors.New("没有可供对比的视频帧")

func (e Engine) previewFrame(ctx context.Context, f *os.File, index int, w previewWindow, offset, fps float64) ([]byte, error) {
	binary := e.FFmpeg
	if binary == "" {
		binary = "ffmpeg"
	}
	args := []string{"-v", "error", "-nostdin", "-filter_threads", "2", "-ss", fmt.Sprintf("%.6f", offset)}
	args = append(args, inputArgs(2)...)
	// Apply the same cadence on the source when the encoder changes FPS.
	// Compare at the source viewport, even if the trial was downscaled.
	// Select relative to each first decoded frame after FPS conversion.
	// A seek between frames can leave a positive initial PTS on the source
	// while the muxer starts its timeline at zero.
	filter := fmt.Sprintf("select='gte(t-start_t,%.6f)',setpts=PTS-STARTPTS,scale=%d:%d:flags=lanczos,setsar=1", w.moment, w.width, w.height)
	if fps > 0 {
		filter = fmt.Sprintf("fps=%.3f,", fps) + filter
	}
	args = append(args, "-map", fmt.Sprintf("0:%d", index),
		"-frames:v", "1", "-vf", filter, "-threads:v", "1", "-pix_fmt", "rgb24",
		"-c:v", "png", "-compression_level", "2", "-f", "image2pipe", "pipe:1")
	data, err := previewOutput(ctx, binary, f, 8<<20, args...)
	if err != nil {
		return nil, err
	}
	cfg, err := png.DecodeConfig(bytes.NewReader(data))
	if err != nil || cfg.Width != w.width || cfg.Height != w.height {
		return nil, errPreviewFrame
	}
	return data, nil
}
