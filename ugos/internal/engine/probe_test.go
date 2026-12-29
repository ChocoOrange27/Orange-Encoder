// SPDX-License-Identifier: GPL-3.0-only

package engine

import (
	"encoding/json"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
)

func TestProbeEstimateRates(t *testing.T) {
	info, err := parseInfo([]byte(`{"format":{"duration":"10"},"streams":[
		{"index":0,"codec_type":"video","codec_name":"mjpeg","width":64,"height":64,"bit_rate":"500","disposition":{"attached_pic":1,"default":1}},
		{"index":1,"codec_type":"video","codec_name":"h264","width":320,"height":180,"bit_rate":"1000"},
		{"index":2,"codec_type":"video","codec_name":"hevc","width":1920,"height":1080,"bit_rate":"7500000","tags":{"BPS":"55"},"disposition":{"default":1}},
		{"index":3,"codec_type":"audio","bit_rate":"N/A","tags":{"BPS":"96000","NUMBER_OF_BYTES":"1"},"sample_rate":"48000"},
		{"index":4,"codec_type":"audio","bit_rate":192000,"sample_rate":44100},
		{"index":5,"codec_type":"subtitle","tags":{"NUMBER_OF_BYTES":"1234"}}
	]}`), 1234)
	if err != nil || info.videoIndex != 2 || info.VideoBitRate != 7500000 ||
		len(info.Audio) != 2 || info.Audio[0].BitRate != 96000 || info.Audio[0].SampleRate != 48000 ||
		info.Audio[1].BitRate != 192000 || info.Audio[1].SampleRate != 44100 ||
		len(info.Subtitles) != 1 || info.Subtitles[0].BitRate != 987.2 {
		t.Fatalf("unexpected stream rates: %+v, %v", info, err)
	}
	b, err := json.Marshal(info)
	if err != nil || !strings.Contains(string(b), `"videoBitRate":7500000`) ||
		!strings.Contains(string(b), `"bitRate":96000`) || !strings.Contains(string(b), `"sampleRate":48000`) {
		t.Fatalf("missing rate fields in job data: %s, %v", b, err)
	}
}

func TestProbeEstimateDurationFallback(t *testing.T) {
	info, err := parseInfo([]byte(`{"streams":[
		{"index":0,"codec_type":"audio","tags":{"NUMBER_OF_BYTES":"20000"}},
		{"index":1,"codec_type":"video","codec_name":"h264","width":640,"height":360,"duration":"2","tags":{"NUMBER_OF_BYTES":"500000"}}
	]}`), 600000)
	if err != nil || info.VideoBitRate != 2000000 || len(info.Audio) != 1 || info.Audio[0].BitRate != 80000 {
		t.Fatalf("missing container duration: %+v, %v", info, err)
	}
}

func TestProbeInvalidEstimateRates(t *testing.T) {
	info, err := parseInfo([]byte(`{"streams":[
		{"index":0,"codec_type":"video","codec_name":"h264","width":640,"height":360,"bit_rate":"10000"},
		{"index":1,"codec_type":"video","codec_name":"av1","width":640,"height":360,"bit_rate":"10000000000001","disposition":{"default":1}},
		{"index":2,"codec_type":"audio","bit_rate":"-1","sample_rate":"-1","tags":{"BPS":"NaN","NUMBER_OF_BYTES":"1"}},
		{"index":3,"codec_type":"audio","bit_rate":{},"sample_rate":44100.5},
		{"index":4,"codec_type":"subtitle","bit_rate":"Inf","sample_rate":"1e300"}
	]}`), 100)
	if err != nil || info.videoIndex != 1 {
		t.Fatal(info, err)
	}
	b, err := json.Marshal(info)
	if err != nil || strings.Contains(string(b), `"videoBitRate":`) ||
		strings.Contains(string(b), `"bitRate":`) || strings.Contains(string(b), `"sampleRate":`) {
		t.Fatalf("unexpected optional fields: %s, %v", b, err)
	}
	var legacy Info
	if err := json.Unmarshal(b, &legacy); err != nil || legacy.VideoBitRate != 0 ||
		len(legacy.Audio) != 2 || legacy.Audio[0].SampleRate != 0 || legacy.Audio[1].BitRate != 0 {
		t.Fatal(legacy, err)
	}
}

func TestProbeEstimateMatroskaTags(t *testing.T) {
	src := sample(t)
	dst := filepath.Join(t.TempDir(), "tagged.mkv")
	cmd := exec.CommandContext(t.Context(), "ffmpeg", "-v", "error", "-nostdin", "-i", src,
		"-map", "0:v:0", "-map", "0:s:0", "-c", "copy",
		"-metadata:s:v:0", "BPS=7500000", "-metadata:s:s:0", "NUMBER_OF_BYTES=100", dst)
	if log, err := cmd.CombinedOutput(); err != nil {
		t.Fatalf("remux: %v %s", err, log)
	}
	info, err := (Engine{}).Probe(t.Context(), dst)
	if err != nil || info.VideoBitRate != 7500000 || info.Duration <= 0 ||
		len(info.Subtitles) != 1 || info.Subtitles[0].BitRate != 800/info.Duration {
		t.Fatal(info, err)
	}
}

func TestProbeEstimateMP4(t *testing.T) {
	src := sample(t)
	dst := filepath.Join(t.TempDir(), "rates.mp4")
	cmd := exec.CommandContext(t.Context(), "ffmpeg", "-v", "error", "-nostdin", "-i", src,
		"-map", "0:v:0", "-map", "0:a:0", "-c", "copy", dst)
	if log, err := cmd.CombinedOutput(); err != nil {
		t.Fatalf("remux: %v %s", err, log)
	}
	info, err := (Engine{}).Probe(t.Context(), dst)
	if err != nil || info.VideoBitRate <= 0 || len(info.Audio) != 1 || info.Audio[0].BitRate <= 0 || info.Audio[0].SampleRate != 48000 {
		t.Fatal(info, err)
	}
}
