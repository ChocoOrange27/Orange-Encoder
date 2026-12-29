// SPDX-License-Identifier: GPL-3.0-only

package engine

import (
	"bufio"
	"context"
	"errors"
	"fmt"
	"os"
	"os/exec"
	"path/filepath"
	"runtime"
	"strconv"
	"strings"
)

func (e Engine) device() string {
	if e.Device != "" {
		return e.Device
	}
	return "/dev/dri/renderD128"
}

// Hardware checks access only. Actual driver and codec support is established
// by the attempted encode, never inferred from the model name alone.
func (e Engine) Hardware() bool {
	path := e.device()
	st, err := os.Stat(path)
	if err != nil || st.Mode()&os.ModeCharDevice == 0 {
		return false
	}
	f, err := os.OpenFile(path, os.O_RDWR, 0)
	if err != nil {
		return false
	}
	f.Close()
	return true
}

func (p plan) firstEncoder(available bool) (string, string, error) {
	o := p.opts
	cpu := software[o.Codec]
	if o.Device == "cpu" || (o.Codec != "h264" && o.Codec != "hevc") {
		return cpu, "", nil
	}
	if o.Device == "auto" && o.Mode == "size" && p.kbps <= 256 {
		return cpu, "目标码率较低，使用 CPU 控制体积", nil
	}
	if available {
		return o.Codec + "_vaapi", "", nil
	}
	if o.Device == "vaapi" {
		return "", "", errors.New("无法访问核显，请检查设备权限或选择 CPU")
	}
	return cpu, "未检测到可用核显，已使用 CPU", nil
}

// Limit attempts to one of each pipeline. Manual VA-API still requires
// hardware encoding, even when the decoder has to run on the CPU.
type attempt struct {
	encoder  string
	hwDecode bool
	fallback string
}

func (a attempt) hwEncode() bool { return strings.HasSuffix(a.encoder, "_vaapi") }

func (a attempt) progress() Progress {
	label := "CPU 解码 + CPU 编码"
	switch {
	case a.encoder == "copy":
		label = "视频流复制"
	case a.hwDecode:
		label = "核显解码 + 核显编码"
	case a.hwEncode():
		label = "CPU 解码 + 核显编码"
	}
	return Progress{Encoder: a.encoder, Pipeline: label, Fallback: a.fallback}
}

func (m Info) tryHWDecode() bool {
	// FFmpeg's automatic rotation is not guaranteed on hardware frames.
	// Keep CPU decode for those clips, and codecs lacking a VA-API decoder.
	if m.rotated || m.Depth > 10 {
		return false
	}
	switch m.Codec {
	case "hevc", "vp9", "av1":
		return true
	case "h264", "vp8", "mpeg2video", "vc1", "mjpeg":
		return m.Depth <= 8
	}
	return false
}

func (p plan) attempts(available bool) ([]attempt, error) {
	encoder, fallback, err := p.firstEncoder(available)
	if err != nil {
		return nil, err
	}
	base := attempt{encoder: encoder, fallback: fallback}
	if !base.hwEncode() {
		return []attempt{base}, nil
	}
	var steps []attempt
	if p.source.tryHWDecode() {
		steps = append(steps, attempt{encoder: encoder, hwDecode: true})
		base.fallback = "核显解码或画面处理失败，改用 CPU 解码，保留核显编码"
	}
	steps = append(steps, base)
	if p.opts.Device == "auto" {
		steps = append(steps, attempt{encoder: software[p.opts.Codec], fallback: "核显编码失败，已切换到 CPU"})
	}
	return steps, nil
}

// Encode writes a single, exclusively created temporary file. Only a verified
// file survives a normal return. The caller publishes it under the final name.
func (e Engine) Encode(ctx context.Context, src, dst string, opts Options, onProgress func(Progress)) (Result, error) {
	if err := ctx.Err(); err != nil {
		return Result{}, err
	}
	if err := Validate(opts); err != nil {
		return Result{}, err
	}
	f, err := openMedia(src)
	if err != nil {
		return Result{}, err
	}
	defer f.Close()
	path, err := filepath.Abs(dst)
	if err != nil {
		return Result{}, errors.New("输出路径无效")
	}
	out, err := os.OpenFile(path, os.O_CREATE|os.O_EXCL|os.O_RDWR, 0640)
	if err != nil {
		return Result{}, errors.New("无法创建输出，请检查目录权限和文件名冲突")
	}
	keep := false
	defer func() {
		st, _ := out.Stat()
		out.Close()
		if !keep && st != nil {
			if current, err := os.Lstat(path); err == nil && os.SameFile(current, st) {
				os.Remove(path)
			}
		}
	}()

	result, err := e.EncodeFile(ctx, f, out, opts, onProgress)
	keep = err == nil
	return result, err
}

// EncodeFile operates on a source and a new, empty O_RDWR destination. The
// caller owns both handles and is responsible for cleanup on errors.
func (e Engine) EncodeFile(ctx context.Context, f, out *os.File, opts Options, onProgress func(Progress)) (Result, error) {
	if err := ctx.Err(); err != nil {
		return Result{}, err
	}
	if err := Validate(opts); err != nil {
		return Result{}, err
	}
	if st, err := out.Stat(); err != nil || !st.Mode().IsRegular() || st.Size() != 0 {
		return Result{}, errors.New("临时输出文件无效或已被占用")
	}
	m, err := e.ProbeFile(ctx, f)
	if err != nil {
		return Result{}, err
	}
	o := opts.Normalized()
	p, err := makePlan(m, o)
	if err != nil {
		return Result{}, err
	}
	progress, err := e.executePlan(ctx, p, f, out, onProgress)
	if err != nil {
		return Result{}, err
	}
	if err := out.Sync(); err != nil {
		return Result{}, errors.New("写入输出失败，请检查剩余空间")
	}
	info, err := e.ProbeFile(ctx, out)
	if ctx.Err() != nil {
		return Result{}, ctx.Err()
	}
	if err != nil {
		return Result{}, fmt.Errorf("输出校验失败，%w", err)
	}
	if err := p.verify(info); err != nil {
		return Result{}, err
	}
	progress.Percent = 100
	if onProgress != nil {
		onProgress(progress)
	}
	return Result{Info: info, Encoder: progress.Encoder, Pipeline: progress.Pipeline, Fallback: progress.Fallback}, nil
}

// Both previews and final jobs use exactly the same device and retry policy.
func (e Engine) executePlan(ctx context.Context, p plan, in, out *os.File, report func(Progress)) (Progress, error) {
	if report == nil {
		report = func(Progress) {}
	}
	o := p.opts
	available := o.Device != "cpu" && (o.Codec == "h264" || o.Codec == "hevc") && e.Hardware()
	steps, err := p.attempts(available)
	if err != nil {
		return Progress{}, err
	}
	var progress Progress
	for _, step := range steps {
		progress = step.progress()
		report(progress)
		err = e.run(ctx, p, step, in, out, &progress, report)
		if ctx.Err() != nil {
			return Progress{}, ctx.Err()
		}
		if !errors.Is(err, errHardware) {
			break
		}
	}
	return progress, err
}

var errHardware = errors.New("核显编码失败，请检查设备权限和驱动，或选择 CPU")

func (e Engine) run(ctx context.Context, p plan, step attempt, in, out *os.File, progress *Progress, report func(Progress)) error {
	if _, err := in.Seek(0, 0); err != nil {
		return errors.New("无法从头读取原视频")
	}
	binary := e.FFmpeg
	if binary == "" {
		binary = "ffmpeg"
	}
	// UGOS may expose /proc/self/fd while denying a second open through it.
	// Hand the muxer our seekable file directly. A VA-API retry shares the
	// same open file description, so reset both length and offset each time.
	dst := out.Name()
	if runtime.GOOS == "linux" {
		dst = "fd:"
		if err := out.Truncate(0); err != nil {
			return errors.New("无法重置临时输出文件")
		}
		if _, err := out.Seek(0, 0); err != nil {
			return errors.New("无法定位临时输出文件")
		}
	}
	cmd := exec.CommandContext(ctx, binary, p.args(step, e.device(), dst)...)
	if runtime.GOOS == "linux" {
		cmd.ExtraFiles = []*os.File{out}
	}
	stderr := cappedBuffer{limit: 16 << 10}
	cmd.Stdin, cmd.Stderr = in, &stderr
	stdout, err := cmd.StdoutPipe()
	if err != nil {
		return errors.New("无法读取转码进度")
	}
	if err := cmd.Start(); err != nil {
		return errors.New("无法启动 FFmpeg，请检查应用文件")
	}
	scan := bufio.NewScanner(stdout)
	for scan.Scan() {
		key, v, _ := strings.Cut(scan.Text(), "=")
		switch key {
		case "out_time_us":
			if p.source.Duration > 0 {
				n, err := strconv.ParseInt(v, 10, 64)
				if err == nil {
					progress.Percent = max(progress.Percent, min(99, float64(n)/1e4/p.source.Duration))
				}
			}
		case "speed":
			progress.Speed = positive(strings.TrimSuffix(strings.TrimSpace(v), "x"))
		case "progress":
			report(*progress)
		}
	}
	if scan.Err() != nil {
		stdout.Close()
	}
	if err := cmd.Wait(); err != nil {
		return processFailure(progress.Encoder, dst, cmd.ProcessState.ExitCode(), stderr.data.String())
	}
	return nil
}
