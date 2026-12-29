// SPDX-License-Identifier: GPL-3.0-only

package engine

import (
	"errors"
	"fmt"
	"math"
	"runtime"
	"slices"
	"strconv"
	"strings"
)

var software = map[string]string{
	"h264": "libx264", "hevc": "libx265", "vp9": "libvpx-vp9",
	"av1": "libsvtav1", "prores": "prores_ks", "copy": "copy",
}

type plan struct {
	opts                    Options
	source                  Info
	maps                    []string
	audioCount, depth, kbps int
	preview                 *previewWindow
}

func findTrack(tracks []Track, id int) (Track, bool) {
	for _, t := range tracks {
		if t.Index == id {
			return t, true
		}
	}
	return Track{}, false
}

func subtitleCodec(format, codec string) (string, error) {
	if format == "mkv" {
		if codec == "mov_text" {
			return "srt", nil
		}
		return "copy", nil
	}
	switch codec {
	case "subrip", "ass", "ssa", "webvtt", "mov_text", "text", "srt":
		if format == "webm" {
			return "webvtt", nil
		}
		return "mov_text", nil
	}
	return "", errors.New("图片字幕无法转为文本，请改用 MKV 或取消该字幕")
}

func makePlan(m Info, o Options) (plan, error) {
	if o.Codec == "copy" && o.Format != "mkv" && !slices.Contains(videoCodecs[o.Format], m.Codec) && !(o.Format == "webm" && m.Codec == "vp8") {
		return plan{}, errors.New("当前视频编码无法直接复制到该格式，请更换编码器或使用 MKV")
	}
	p := plan{source: m, opts: o, depth: 8, maps: []string{"-map", fmt.Sprintf("0:%d", m.videoIndex)}}
	if o.Codec == "prores" || (m.Depth > 8 && o.Codec != "h264") {
		p.depth = 10
	}
	if o.Codec == "copy" {
		p.depth = m.Depth
	}
	ids := o.AudioTracks
	ac := o.audioEncoder()
	if ac != "" && len(ids) == 0 && len(m.Audio) > 0 {
		ids = []int{m.Audio[0].Index}
		for _, t := range m.Audio {
			if t.Default {
				ids[0] = t.Index
				break
			}
		}
	}
	p.audioCount = len(ids)
	budget := 0
	for _, id := range ids {
		t, ok := findTrack(m.Audio, id)
		if !ok {
			return plan{}, errors.New("找不到选中的音轨，请重新选择")
		}
		if ac == "copy" && o.Format == "webm" && t.Codec != "opus" && t.Codec != "vorbis" {
			return plan{}, errors.New("WebM 无法直接复制此音轨，请使用 Opus")
		}
		p.maps = append(p.maps, "-map", fmt.Sprintf("0:%d", id))
		if ac == "pcm_s24le" {
			budget += 24 * max(t.Channels, 1) * 48
		} else {
			budget += o.AudioKbps
		}
	}
	for i, id := range o.Subtitles {
		t, ok := findTrack(m.Subtitles, id)
		if !ok {
			return plan{}, errors.New("找不到选中的字幕，请重新选择")
		}
		sc, err := subtitleCodec(o.Format, t.Codec)
		if err != nil {
			return plan{}, err
		}
		p.maps = append(p.maps, "-map", fmt.Sprintf("0:%d", id), fmt.Sprintf("-c:s:%d", i), sc)
	}
	switch o.Mode {
	case "size":
		if m.Duration <= 0 {
			return plan{}, errors.New("无法确定时长，请使用按画质压缩")
		}
		// Match desktop single-pass budgeting: decimal MB, 1.5% for the muxer.
		rate := o.TargetMB*8000*0.985/m.Duration - float64(budget)
		if rate < 48 {
			return plan{}, errors.New("目标体积太小，请增加目标大小或降低音频码率")
		}
		if rate > 1000000 {
			return plan{}, errors.New("目标码率过高，请降低目标大小或使用按画质压缩")
		}
		p.kbps = int(math.Round(rate))
	case "bitrate":
		p.kbps = o.Bitrate
	}
	return p, nil
}

func (p plan) videoArgs(step attempt, threads int) []string {
	o, m := p.opts, p.source
	if o.Codec == "copy" {
		return nil
	}
	hw := step.hwEncode()
	var filters []string
	hwScale := "scale_vaapi="
	if o.Height != 0 && m.Height > o.Height || m.Height%2 != 0 || m.Width%2 != 0 {
		h := m.Height
		if o.Height != 0 {
			h = min(h, o.Height)
		}
		h = max(2, h/2*2)
		if step.hwDecode {
			hwScale += fmt.Sprintf("w=-2:h=%d:", h)
		} else {
			filters = append(filters, fmt.Sprintf("scale=-2:%d:flags=lanczos", h))
		}
	}
	if o.FPS > 0 && !step.hwDecode {
		filters = append(filters, fmt.Sprintf("fps=%.3f", o.FPS))
	}
	pix := "yuv420p"
	if p.depth == 10 {
		pix = "yuv420p10le"
	}
	if o.Codec == "prores" {
		pix = "yuv422p10le"
	}
	args := []string{"-threads:v", strconv.Itoa(threads)}
	if hw {
		hwFmt := "nv12"
		if p.depth == 10 {
			hwFmt = "p010le"
			args = append(args, "-profile:v", "main10")
		}
		if step.hwDecode {
			// Convert P010 to NV12 for H.264 without a CPU round trip.
			// scale_vaapi passes through frames already matching the target.
			filters = append(filters, hwScale+"format="+hwFmt)
		} else {
			filters = append(filters, "format="+hwFmt, "hwupload")
		}
	} else {
		args = append(args, "-pix_fmt", pix)
	}
	if o.FPS > 0 && step.hwDecode {
		filters = append(filters, fmt.Sprintf("fps=%.3f", o.FPS))
	}
	if len(filters) > 0 {
		args = append(args, "-vf", strings.Join(filters, ","))
	}
	if o.Codec == "prores" {
		return append(args, "-profile:v", "2")
	}

	speed := map[string]int{"fast": 0, "balanced": 1, "slow": 2}[o.Speed]
	if !hw {
		switch o.Codec {
		case "h264", "hevc":
			args = append(args, "-preset", []string{"veryfast", "medium", "slow"}[speed])
			if o.Codec == "hevc" {
				args = append(args, "-x265-params", fmt.Sprintf("log-level=error:pools=%d:frame-threads=%d", threads, min(threads, 2)))
			}
		case "vp9":
			args = append(args, "-deadline", "good", "-cpu-used", []string{"5", "3", "1"}[speed], "-row-mt", "1")
			if p.kbps == 0 {
				args = append(args, "-b:v", "0")
			}
		case "av1":
			// SVT 4 uses parallelism levels, not a thread count.
			lp := "lp=2"
			if threads <= 2 {
				lp = "lp=1"
			}
			args = append(args, "-preset", []string{"10", "7", "4"}[speed], "-svtav1-params", lp)
		}
	}
	if p.kbps > 0 {
		return append(args, "-b:v", strconv.Itoa(p.kbps)+"k")
	}
	// Same five quality stops as src/quality.cpp (1 = smallest, 5 = best).
	base := map[string]int{"h264": 22, "hevc": 25, "vp9": 30, "av1": 30}[o.Codec]
	q := strconv.Itoa(base + []int{12, 6, 0, -4, -8}[o.Quality-1])
	if hw {
		return append(args, "-rc_mode", "CQP", "-qp", q)
	}
	return append(args, "-crf", q)
}

func (p plan) args(step attempt, device, dst string) []string {
	o := p.opts
	// GOMAXPROCS accounts for the runtime's CPU quota. Bound the heavier
	// encoder pool and keep filters and software decoders at most four-wide.
	threads := min(runtime.NumCPU(), runtime.GOMAXPROCS(0), 8)
	decode := min(threads, 4)
	args := []string{"-hide_banner", "-v", "error", "-nostdin", "-nostats", "-progress", "pipe:1", "-filter_threads", strconv.Itoa(decode), "-y"}
	if step.hwDecode {
		// Use the same DRM device for decoding, filtering and encoding.
		args = append(args, "-init_hw_device", "vaapi=orange:"+device, "-filter_hw_device", "orange",
			"-hwaccel", "vaapi", "-hwaccel_device", "orange", "-hwaccel_output_format", "vaapi", "-extra_hw_frames", "8")
		decode = 1
	} else if step.hwEncode() {
		args = append(args, "-vaapi_device", device)
	}
	if p.preview != nil {
		args = append(args, "-ss", fmt.Sprintf("%.6f", p.preview.offset))
	}
	args = append(args, inputArgs(decode)...)
	args = append(args, p.maps...)
	args = append(args, "-c:v", step.encoder)
	args = append(args, p.videoArgs(step, threads)...)
	if p.audioCount > 0 {
		ac := o.audioEncoder()
		args = append(args, "-c:a", ac)
		if ac == "aac" || ac == "libopus" {
			args = append(args, "-b:a", strconv.Itoa(o.AudioKbps)+"k")
		}
		if ac == "libopus" || ac == "pcm_s24le" {
			args = append(args, "-ar", "48000")
		}
	}
	if o.Format == "mp4" || o.Format == "mov" {
		if o.Codec == "hevc" || (o.Codec == "copy" && p.source.Codec == "hevc") {
			args = append(args, "-tag:v", "hvc1")
		}
		// The faststart second pass reopens the output by URL. With fd:
		// it can silently corrupt a file even when FFmpeg exits successfully.
		if dst != "fd:" {
			args = append(args, "-movflags", "+faststart")
		}
	}
	if p.preview != nil {
		args = append(args, "-t", "1.4", "-fs", strconv.Itoa(previewByteLimit))
	}
	if dst == "fd:" {
		args = append(args, "-fd", "3")
	}
	mux := o.Format
	if mux == "mkv" {
		mux = "matroska"
	}
	return append(args, "-f", mux, dst)
}

func (p plan) verify(out Info) error {
	codec := p.opts.Codec
	if codec == "copy" {
		codec = p.source.Codec
	}
	if out.Codec != codec || len(out.Audio) != p.audioCount || len(out.Subtitles) != len(p.opts.Subtitles) {
		return errors.New("输出的编码或轨道数量与选择不一致")
	}
	if out.Depth != p.depth {
		return errors.New("输出位深与选择不一致")
	}
	duration := p.source.videoDuration
	if duration <= 0 {
		duration = p.source.Duration
	}
	if duration > 0 && out.Duration+math.Max(1, duration*0.025) < duration {
		return errors.New("输出时长明显偏短，请检查源视频或音轨时长")
	}
	return nil
}
