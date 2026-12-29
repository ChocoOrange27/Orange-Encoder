// SPDX-License-Identifier: GPL-3.0-only
package engine

import (
	"errors"
	"strings"
	"testing"
)

func TestProcessFailure(t *testing.T) {
	for _, tc := range []struct{ stderr, message, cause string }{
		{"Error opening output fd: Permission denied", "拒绝", "Permission denied"},
		{"Error opening output files: Invalid argument", "输出参数", "Invalid argument"},
		{"Error opening output file fd: Bad file descriptor", "输出文件句柄", "Bad file descriptor"},
		{"Error opening input: Permission denied", "原视频", "Permission denied"},
		{"Error opening output files: No space left on device", "空间", "No space"},
		{"Error opening output files: Unknown encoder 'xyz'", "编码器", "Unknown encoder"},
		{"Error opening output files: Cannot allocate memory", "内存", "Cannot allocate memory"},
		{"Error initializing output stream: error while opening encoder", "编码器", "encoder"},
		{"Error opening output files: Invalid data found when processing input", "输出", "Invalid data"},
		{"Error opening output files: Could not find tag for codec", "轨道", "tag for codec"},
		{"Error opening output file fd: Read-only file system", "只读", "Read-only"},
		{"Other failure", "转码失败", "未识别"},
	} {
		err := processFailure("libsvtav1", "fd:", 243, tc.stderr+" /PRIVATE/clip.mp4?token=PRIVATE")
		d := Diagnostic(err)
		if !strings.Contains(err.Error(), tc.message) || !strings.Contains(d, tc.cause) || !strings.Contains(d, "243") || !strings.Contains(d, "fd 3") || strings.Contains(d+err.Error(), "PRIVATE") {
			t.Errorf("%s => %v / %s", tc.stderr, err, d)
		}
	}
	if err := processFailure("h264_vaapi", "fd:", 1, "Failed to open VA display: Permission denied"); !errors.Is(err, errHardware) {
		t.Fatal(err)
	}
	if err := processFailure("h264_vaapi", "fd:", 1, "Error opening output file fd: Permission denied"); errors.Is(err, errHardware) {
		t.Fatal("output failure should not start a CPU retry")
	}
	if Diagnostic(errors.New("private")) != "" {
		t.Fatal("unfiltered diagnostic")
	}
}
