// SPDX-License-Identifier: GPL-3.0-only

// Package engine translates Orange Encoder settings to a single local FFmpeg
// job. The caller owns directory authorization, scheduling and final naming.
package engine

import (
	"errors"
	"path/filepath"
	"slices"
	"strings"
)

type Engine struct {
	FFmpeg, FFprobe string
	Device          string // DRM render node, never supplied by the HTTP client
}

type Options struct {
	Format      string  `json:"format"`
	Codec       string  `json:"codec"`
	Device      string  `json:"device"`
	Mode        string  `json:"mode"`
	Quality     int     `json:"quality"`
	TargetMB    float64 `json:"targetMB"`
	Bitrate     int     `json:"bitrate"`
	Height      int     `json:"height"`
	FPS         float64 `json:"fps"`
	Audio       string  `json:"audio"`
	AudioKbps   int     `json:"audioKbps"`
	AudioTracks []int   `json:"audioTracks"`
	Subtitles   []int   `json:"subtitles"`
	Speed       string  `json:"speed"`
}

type Progress struct {
	Percent  float64 `json:"percent"`
	Speed    float64 `json:"speed"`
	Encoder  string  `json:"encoder"`
	Pipeline string  `json:"pipeline"`
	Fallback string  `json:"fallback"`
}

type Result struct {
	Info     Info   `json:"info"`
	Encoder  string `json:"encoder"`
	Pipeline string `json:"pipeline"`
	Fallback string `json:"fallback"`
}

func Supported(name string) bool {
	switch strings.ToLower(filepath.Ext(name)) {
	case ".mp4", ".m4v", ".mov", ".3gp", ".mkv", ".webm", ".avi", ".flv", ".ts", ".m2ts", ".mts", ".mpg", ".mpeg", ".vob", ".wmv", ".asf", ".ogv":
		return true
	}
	return false
}

func (o Options) Normalized() Options {
	if o.Format == "" {
		o.Format = "mp4"
	}
	if o.Codec == "" {
		o.Codec = "h264"
	}
	if o.Device == "" {
		o.Device = "cpu"
	}
	if o.Mode == "" {
		o.Mode = "quality"
	}
	if o.Quality == 0 {
		o.Quality = 3
	}
	if o.Audio == "" {
		o.Audio = "auto"
	}
	if o.AudioKbps == 0 {
		o.AudioKbps = 160
	}
	if o.Speed == "" {
		o.Speed = "balanced"
	}
	return o
}

var videoCodecs = map[string][]string{
	"mp4":  {"h264", "hevc", "av1", "copy"},
	"mkv":  {"h264", "hevc", "av1", "vp9", "copy"},
	"mov":  {"h264", "hevc", "prores", "copy"},
	"webm": {"vp9", "av1", "copy"},
}

func (o Options) audioEncoder() string {
	switch o.Audio {
	case "auto":
		if o.Format == "webm" {
			return "libopus"
		}
		if o.Codec == "prores" {
			return "pcm_s24le"
		}
		return "aac"
	case "pcm":
		return "pcm_s24le"
	case "opus":
		return "libopus"
	case "mute":
		return ""
	default:
		return o.Audio
	}
}

func validTracks(ids []int) bool {
	if len(ids) > 16 {
		return false
	}
	for i, id := range ids {
		if id < 0 || id >= 128 || slices.Contains(ids[:i], id) {
			return false
		}
	}
	return true
}

func inRange(n, lo, hi float64) bool { return n >= lo && n <= hi }

func Validate(opts Options) error {
	o := opts.Normalized()
	switch {
	case !slices.Contains(videoCodecs[o.Format], o.Codec):
		return errors.New("所选格式不支持这个视频编码")
	case o.Device != "auto" && o.Device != "cpu" && o.Device != "vaapi":
		return errors.New("未知的编码设备")
	case o.Device == "vaapi" && o.Codec != "h264" && o.Codec != "hevc":
		return errors.New("硬件编码仅支持 H.264 和 H.265")
	case o.Speed != "fast" && o.Speed != "balanced" && o.Speed != "slow":
		return errors.New("请选择有效的编码速度")
	case o.Mode != "quality" && o.Mode != "size" && o.Mode != "bitrate":
		return errors.New("未知的转码模式")
	case (o.Codec == "copy" || o.Codec == "prores") && o.Mode != "quality":
		return errors.New("直接复制和 ProRes 不支持指定大小或码率")
	case o.Codec == "copy" && (o.Height != 0 || o.FPS != 0):
		return errors.New("直接复制需要保留原视频分辨率和帧率")
	case o.Quality < 1 || o.Quality > 5:
		return errors.New("画质档位需要在 1 到 5 之间")
	case o.Mode == "size" && !inRange(o.TargetMB, 0.01, 1000000):
		return errors.New("目标大小需要在 0.01 到 1000000 MB 之间")
	case o.Mode == "bitrate" && (o.Bitrate < 48 || o.Bitrate > 1000000):
		return errors.New("视频码率需要在 48 到 1000000 kbps 之间")
	case o.Height < 0 || o.Height > 8192 || o.Height%2 != 0:
		return errors.New("请保留原高度或选择 2 到 8192 之间的偶数高度")
	case o.FPS != 0 && !inRange(o.FPS, 1, 240):
		return errors.New("请保留原帧率或选择 1 到 240 之间的帧率")
	case !slices.Contains([]string{"auto", "mute", "aac", "opus", "copy", "pcm"}, o.Audio):
		return errors.New("未知的音频编码")
	case o.Audio == "aac" && o.Format == "webm", o.Audio == "opus" && o.Format != "webm" && o.Format != "mkv",
		o.Audio == "pcm" && o.Format != "mov" && o.Format != "mkv":
		return errors.New("音频编码与容器不匹配")
	case o.Mode == "size" && o.Audio == "copy":
		return errors.New("指定大小时请使用自动音频编码")
	case o.AudioKbps < 32 || o.AudioKbps > 512:
		return errors.New("音频码率需要在 32 到 512 kbps 之间")
	case o.Audio == "mute" && len(o.AudioTracks) > 0:
		return errors.New("静音时请取消音轨选择")
	case !validTracks(o.AudioTracks) || !validTracks(o.Subtitles):
		return errors.New("音轨和字幕各可选择最多 16 条，编号应有效且不重复")
	}
	return nil
}
