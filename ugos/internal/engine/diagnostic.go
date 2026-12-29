// SPDX-License-Identifier: GPL-3.0-only
package engine

import (
	"errors"
	"fmt"
	"strings"
)

// Keep the message for the user separate from the short diagnostic stored
// with the failed job. Never persist subprocess text, paths or media tags.
type processError struct {
	cause  error
	detail string
}

func (e *processError) Error() string { return e.cause.Error() }
func (e *processError) Unwrap() error { return e.cause }

func Diagnostic(err error) string {
	var p *processError
	if errors.As(err, &p) {
		return p.detail
	}
	return ""
}

func processFailure(encoder, dst string, code int, stderr string) error {
	reason := strings.ToLower(stderr)
	has := func(s string) bool { return strings.Contains(reason, s) }
	write := has("error writing") || has("error closing file") || has("error during muxing") ||
		has("error muxing a packet") || has("error submitting a packet to the muxer")
	output := has("error opening output") || write
	hw := strings.HasSuffix(encoder, "_vaapi")
	// A VA-API decoder can report a decoding error or EIO too. Only
	// retry it when the error is not from the demuxer or output file.
	device := hw && (has("vaapi") || has("va-api") || has("hwaccel") || has("va display") ||
		has("hw_frames_ctx") || has("get_format") || has("libva"))
	method := "文件路径"
	if dst == "fd:" {
		method = "已打开的文件句柄 fd 3"
	}
	fail := func(stage, marker string, cause error) error {
		return &processError{cause, fmt.Sprintf("写入方式 · %s\n失败阶段 · %s\nFFmpeg 退出码 %d · %s", method, stage, code, marker)}
	}

	// FFmpeg emits "Error opening output files" for invalid encoder and
	// muxer options too. Only attribute a denial to storage when explicit.
	switch {
	case has("no space"), has("disk quota"):
		return fail("写入成片", "No space / disk quota", errors.New("磁盘空间或配额不足"))
	case has("read-only file system"):
		return fail("写入成片", "Read-only file system", errors.New("输出文件系统只读，请更换目录"))
	case has("file too large"):
		return fail("写入成片", "File too large", errors.New("输出文件超过系统允许的大小，请更换目录或降低目标体积"))
	case has("cannot allocate memory"), has("out of memory"), has("insufficient resources"):
		return fail("分配资源", "Cannot allocate memory / insufficient resources", errors.New("转码可用内存或系统资源不足，请关闭其他任务或降低输出分辨率"))
	case has("error opening input"), has("error while decoding") && !device, has("error during demuxing"), has("error reading input"):
		marker := "Input / decoding error"
		if has("permission denied") {
			marker = "Permission denied"
		}
		return fail("读取原片", marker, errors.New("读取原视频失败，请检查原片授权和文件完整性"))
	case output && has("permission denied"):
		return fail("打开或写入成片", "Permission denied", errors.New("系统拒绝 FFmpeg 写入，请检查输出目录的读写授权"))
	case output && has("bad file descriptor"):
		return fail("打开成片", "Bad file descriptor", errors.New("输出文件句柄无效，请导出调试日志"))
	case output && has("no such file or directory"):
		return fail("打开成片", "No such file or directory", errors.New("无法找到输出文件，请确认挂载状态并导出调试日志"))
	case has("could not find tag for codec"), has("not currently supported in container"), has("codec not supported in container"):
		return fail("封装轨道", "Missing tag for codec / unsupported container", errors.New("轨道与输出容器不兼容，请更换容器或音轨设置"))
	case write, has("input/output error") && (output || !device), has("stale file handle"), has("broken pipe"), has("bad file descriptor"):
		return fail("读写文件", "I/O error", errors.New("文件读写失败，请检查存储状态和挂载连接"))
	case hw && (device || !output && !has("permission denied") && !has("invalid data") && code >= 0):
		return fail("核显转码", "VA-API", errHardware)
	case has("unknown encoder"):
		return fail("选择编码器", "Unknown encoder", errors.New("缺少所选编码器，请选择其他编码格式"))
	case has("error while opening encoder"), has("error initializing encoder"), has("error opening encoder"), has("error initializing output stream"):
		return fail("启动编码器", "Error opening encoder", errors.New("编码器初始化失败，请检查编码设置或降低分辨率"))
	case has("error opening output") && has("invalid argument"):
		return fail("配置输出", "Invalid argument", errors.New("FFmpeg 拒绝了输出参数，请检查格式、编码和轨道设置"))
	case has("permission denied"):
		return fail("转码", "Permission denied", errors.New("系统拒绝了转码操作，请导出调试日志"))
	case output:
		marker := "Output error"
		if has("invalid data") {
			marker = "Invalid data"
		}
		return fail("打开或写入成片", marker, errors.New("FFmpeg 无法完成输出，请查看调试日志"))
	case has("invalid data"):
		return fail("解析视频", "Invalid data", errors.New("视频数据无效，请确认原片是否完整"))
	case code < 0:
		return fail("进程中断", "Process terminated", errors.New("FFmpeg 进程被中断，请检查系统资源与日志"))
	default:
		return fail("转码", "未识别的 FFmpeg 错误", errors.New("转码失败，请检查原视频、轨道和输出格式是否兼容"))
	}
}
