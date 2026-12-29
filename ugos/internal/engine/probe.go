// SPDX-License-Identifier: GPL-3.0-only

package engine

import (
	"bytes"
	"context"
	"encoding/json"
	"errors"
	"math"
	"os"
	"os/exec"
	"strconv"
	"strings"
	"time"
)

type Track struct {
	Index      int     `json:"index"`
	Codec      string  `json:"codec"`
	Language   string  `json:"language"`
	Title      string  `json:"title"`
	Channels   int     `json:"channels"`
	BitRate    float64 `json:"bitRate,omitempty"`
	SampleRate int     `json:"sampleRate,omitempty"`
	Default    bool    `json:"default"`
}

type Info struct {
	Duration      float64 `json:"duration"`
	Size          int64   `json:"size"`
	Width         int     `json:"width"`
	Height        int     `json:"height"`
	FPS           float64 `json:"fps"`
	Depth         int     `json:"depth"`
	Codec         string  `json:"codec"`
	VideoBitRate  float64 `json:"videoBitRate,omitempty"`
	Audio         []Track `json:"audio"`
	Subtitles     []Track `json:"subtitles"`
	videoIndex    int
	videoDuration float64
	rotated       bool
}

// The only input protocol available to FFmpeg is its inherited, seekable
// descriptor. Never pass a user filename as a URL. Exclude playlists, image
// sequences and compound demuxers even when disguised as ordinary videos.
func inputArgs(threads int) []string {
	return []string{
		"-protocol_whitelist", "fd", "-fd", "0",
		"-format_whitelist", "mov,matroska,avi,mpeg,mpegts,flv,asf,ogg",
		"-max_streams", "128", "-max_pixels", "40000000", "-threads", strconv.Itoa(threads), "-i", "fd:",
	}
}

const fields = "format=duration:stream=index,codec_name,codec_type,width,height,duration,channels,bit_rate,sample_rate,pix_fmt,bits_per_raw_sample,avg_frame_rate,r_frame_rate:stream_tags=language,title,BPS,NUMBER_OF_BYTES:stream_disposition=default,attached_pic:stream_side_data=rotation"

type probeStream struct {
	Index, Width, Height, Channels int
	Codec                          string `json:"codec_name"`
	Type                           string `json:"codec_type"`
	Duration                       string
	AvgFPS                         string          `json:"avg_frame_rate"`
	RawFPS                         string          `json:"r_frame_rate"`
	Pixels                         string          `json:"pix_fmt"`
	Bits                           string          `json:"bits_per_raw_sample"`
	BitRate                        json.RawMessage `json:"bit_rate"`
	SampleRate                     json.RawMessage `json:"sample_rate"`
	Tags                           struct {
		Language, Title string
		BPS             json.RawMessage
		Bytes           json.RawMessage `json:"NUMBER_OF_BYTES"`
	}
	Disposition struct {
		Default int
		Picture int `json:"attached_pic"`
	}
	SideData []struct{ Rotation float64 } `json:"side_data_list"`
}

func positive(s string) float64 {
	n, err := strconv.ParseFloat(s, 64)
	if err != nil || !(n > 0) || math.IsInf(n, 0) {
		return 0
	}
	return n
}

// ffprobe usually quotes rates. Missing or malformed estimate metadata
// must not prevent importing an otherwise playable video.
func probeNumber(raw json.RawMessage) float64 {
	return positive(strings.Trim(string(raw), `"`))
}

// Match the desktop estimator's fallback order for Matroska stream tags.
func (s *probeStream) bitsPerSecond(duration float64) float64 {
	rate := probeNumber(s.BitRate)
	if rate == 0 {
		rate = probeNumber(s.Tags.BPS)
	}
	if rate == 0 && duration > 0 {
		rate = probeNumber(s.Tags.Bytes) * 8 / duration
	}
	if rate > 1e13 {
		return 0
	}
	return rate
}

func ratio(s string) float64 {
	n, d, ok := strings.Cut(s, "/")
	if !ok {
		return positive(n)
	}
	if div := positive(d); div > 0 {
		if q := positive(n) / div; !math.IsInf(q, 0) {
			return q
		}
	}
	return 0
}

func (s probeStream) depth() int {
	if n, err := strconv.Atoi(s.Bits); err == nil && n >= 8 {
		return n
	}
	fmt := strings.TrimSuffix(strings.TrimSuffix(s.Pixels, "le"), "be")
	for _, bits := range []int{10, 12, 14, 16} {
		if strings.HasSuffix(fmt, strconv.Itoa(bits)) {
			return bits
		}
	}
	return 8
}

func parseInfo(data []byte, size int64) (Info, error) {
	var report struct {
		Format  struct{ Duration string }
		Streams []probeStream
	}
	if err := json.Unmarshal(data, &report); err != nil {
		return Info{}, errors.New("媒体信息过大或无法解析")
	}
	// Resolve the main movie and duration before computing rates, including
	// for audio or subtitle streams listed ahead of the video.
	var video *probeStream
	for i := range report.Streams {
		s := &report.Streams[i]
		if s.Type != "video" || s.Disposition.Picture != 0 || s.Width <= 0 || s.Height <= 0 || s.Codec == "" || s.Index < 0 {
			continue
		}
		if s.Disposition.Default != 0 {
			video = s
			break
		}
		if video == nil {
			video = s
		}
	}
	if video == nil {
		return Info{}, errors.New("文件中未找到视频画面")
	}
	m := Info{
		Size: size, Duration: positive(report.Format.Duration), videoDuration: positive(video.Duration),
		videoIndex: video.Index, Codec: video.Codec, Width: video.Width, Height: video.Height,
		Depth: video.depth(), FPS: ratio(video.AvgFPS), Audio: []Track{}, Subtitles: []Track{},
	}
	if m.Duration == 0 {
		m.Duration = m.videoDuration
	}
	m.VideoBitRate = video.bitsPerSecond(m.Duration)
	if m.FPS == 0 {
		m.FPS = ratio(video.RawFPS)
	}
	for _, side := range video.SideData {
		if side.Rotation != 0 {
			m.rotated = true
		}
		if int(math.Round(math.Abs(side.Rotation)))%180 == 90 {
			m.Width, m.Height = m.Height, m.Width
		}
	}
	for i := range report.Streams {
		s := &report.Streams[i]
		if s.Type != "audio" && s.Type != "subtitle" {
			continue
		}
		t := Track{
			Index: s.Index, Codec: s.Codec, Language: s.Tags.Language, Title: s.Tags.Title,
			Channels: s.Channels, Default: s.Disposition.Default != 0, BitRate: s.bitsPerSecond(m.Duration),
		}
		if hz := probeNumber(s.SampleRate); hz <= math.MaxInt32 && hz == math.Trunc(hz) {
			t.SampleRate = int(hz)
		}
		if s.Type == "audio" {
			m.Audio = append(m.Audio, t)
		} else {
			m.Subtitles = append(m.Subtitles, t)
		}
	}
	return m, nil
}

// Keep a bounded prefix and drain the remainder so a child cannot block on I/O.
type cappedBuffer struct {
	data  bytes.Buffer
	limit int
}

func (b *cappedBuffer) Write(p []byte) (int, error) {
	if left := b.limit - b.data.Len(); left > 0 {
		b.data.Write(p[:min(left, len(p))])
	}
	return len(p), nil
}

func openMedia(src string) (*os.File, error) {
	f, err := os.Open(src)
	if err != nil {
		return nil, errors.New("无法打开原视频，请检查文件和访问权限")
	}
	if st, err := f.Stat(); err != nil || !st.Mode().IsRegular() || st.Size() == 0 {
		f.Close()
		return nil, errors.New("请选择非空的视频文件")
	}
	return f, nil
}

func (e Engine) Probe(ctx context.Context, src string) (Info, error) {
	f, err := openMedia(src)
	if err != nil {
		return Info{}, err
	}
	defer f.Close()
	return e.ProbeFile(ctx, f)
}

// ProbeFile reads a regular, seekable file. The caller retains ownership.
func (e Engine) ProbeFile(ctx context.Context, f *os.File) (Info, error) {
	ctx, cancel := context.WithTimeout(ctx, 45*time.Second)
	defer cancel()
	binary := e.FFprobe
	if binary == "" {
		binary = "ffprobe"
	}
	if _, err := f.Seek(0, 0); err != nil {
		return Info{}, errors.New("读取视频失败")
	}
	st, err := f.Stat()
	if err != nil || !st.Mode().IsRegular() || st.Size() == 0 {
		return Info{}, errors.New("视频为空或读取失败")
	}
	args := []string{"-v", "error", "-of", "json", "-show_entries", fields}
	cmd := exec.CommandContext(ctx, binary, append(args, inputArgs(2)...)...)
	data := cappedBuffer{limit: 1 << 20}
	cmd.Stdin, cmd.Stdout = f, &data
	if err := cmd.Run(); err != nil {
		if ctx.Err() != nil {
			return Info{}, ctx.Err()
		}
		if cmd.Process == nil {
			return Info{}, errors.New("无法启动 ffprobe，请检查应用文件")
		}
		return Info{}, errors.New("无法读取媒体信息，请确认视频完整且格式受支持")
	}
	return parseInfo(data.data.Bytes(), st.Size())
}

// Thumbnail returns one bounded JPEG. Mapping V excludes cover art and other
// attached pictures, which may have little relation to the video itself.
func (e Engine) Thumbnail(ctx context.Context, src string) ([]byte, error) {
	f, err := openMedia(src)
	if err != nil {
		return nil, err
	}
	defer f.Close()
	return e.ThumbnailFile(ctx, f)
}

// ThumbnailFile reads the first frame from an already-authorized input.
func (e Engine) ThumbnailFile(ctx context.Context, f *os.File) ([]byte, error) {
	ctx, cancel := context.WithTimeout(ctx, 12*time.Second)
	defer cancel()
	if st, err := f.Stat(); err != nil || !st.Mode().IsRegular() || st.Size() == 0 {
		return nil, errors.New("请选择非空的视频文件")
	}
	if _, err := f.Seek(0, 0); err != nil {
		return nil, errors.New("读取视频失败")
	}
	binary := e.FFmpeg
	if binary == "" {
		binary = "ffmpeg"
	}
	args := []string{"-hide_banner", "-v", "error", "-nostdin", "-filter_threads", "1"}
	args = append(args, inputArgs(2)...)
	args = append(args, "-map", "0:V:0", "-frames:v", "1",
		"-vf", "scale='min(iw,320)':'min(ih,320)':force_original_aspect_ratio=decrease:force_divisible_by=2",
		"-threads:v", "1", "-c:v", "mjpeg", "-q:v", "4", "-f", "image2pipe", "pipe:1")
	cmd := exec.CommandContext(ctx, binary, args...)
	buf := cappedBuffer{limit: 512 << 10}
	cmd.Stdin, cmd.Stdout = f, &buf
	err := cmd.Run()
	if ctx.Err() != nil {
		return nil, ctx.Err()
	}
	data := buf.data.Bytes()
	if err != nil || !bytes.HasPrefix(data, []byte{0xff, 0xd8}) || !bytes.HasSuffix(data, []byte{0xff, 0xd9}) {
		return nil, errors.New("无法生成视频缩略图")
	}
	return data, nil
}
