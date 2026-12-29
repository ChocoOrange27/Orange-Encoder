// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"encoding/json"
	"fmt"
	"os"
	"path/filepath"
	"reflect"
	"strings"
	"testing"
	"time"
)

func TestResolveDebugIsOptInAndRedacted(t *testing.T) {
	q := sandbox(t)
	for _, name := range []string{"短片/成片/private.mp4", "0123456789abcdef_secret.mp4"} {
		if err := os.WriteFile(filepath.Join(q.lib.shared, name), []byte("video"), 0600); err != nil {
			t.Fatal(err)
		}
	}
	payload := map[string]any{
		"files": []incomingVideo{
			{Path: "/temporary/1234567890abcdef_private.mp4", Size: 5},
			{Path: "/shared/0123456789abcdef_secret.mp4", Size: 5},
			{Path: "/短片/成片/private.mp4", Size: 5},
			{Path: "/短片/成片/private.mp4", Size: 987654},
			{Name: "private.mp4"},
			{Path: "/bad/../token.mp4"},
			{Path: "/短片/成片/1234567890abcdef_private.mp4", Size: 5},
		},
		"paths": []string{"/unknown/token.mp4"},
	}
	call := func() importResult {
		t.Helper()
		body, _ := json.Marshal(payload)
		r := request(q, "POST", "/api/resolve", string(body), "admin")
		var result importResult
		if r.Code != 200 || json.Unmarshal(r.Body.Bytes(), &result) != nil {
			t.Fatal(r.Code, r.Body)
		}
		if payload["debug"] != true && strings.Contains(r.Body.String(), `"trace":`) {
			t.Fatal("unexpected trace")
		}
		return result
	}
	original := call()
	payload["debug"] = false
	if !reflect.DeepEqual(original, call()) {
		t.Fatal("false changed the normal response")
	}
	payload["debug"] = true
	diagnostic := call()
	trace := diagnostic.Trace
	diagnostic.Trace = nil
	if !reflect.DeepEqual(original, diagnostic) {
		t.Fatal("debug changed import decisions")
	}
	expected := []string{"按名称和大小检索，命中 1 项", "单文件映射命中", "原授权路径命中", "大小不符", "等待确认", "路径或大小无效", "原目录还原名称命中", "旧版请求不检索"}
	if len(trace) != len(expected) {
		t.Fatal(trace)
	}
	for i, s := range trace {
		if !strings.HasPrefix(s, fmt.Sprintf("#%d · ", i+1)) || !strings.Contains(s, expected[i]) {
			t.Fatalf("trace %d: %q", i, s)
		}
		for _, private := range []string{"private", "secret", "短片", "成片", "token", "987654", "abcdef", "mp4", "/", "temporary", "admin"} {
			if strings.Contains(s, private) {
				t.Fatalf("unsafe diagnostic %q", s)
			}
		}
	}
}

func TestResolveDebugIncomplete(t *testing.T) {
	q := sandbox(t)
	q.lib.grants = &grantCache{expires: time.Now().Add(time.Minute), entries: []shareInfo{{Mapping: "missing", Permission: "ro"}}}
	body := `{"debug":true,"files":[{"name":"sample.mp4","size":4}]}`
	r := request(q, "POST", "/api/resolve", body, "admin")
	var result importResult
	if r.Code != 200 || json.Unmarshal(r.Body.Bytes(), &result) != nil || len(result.Trace) != 1 ||
		!strings.Contains(result.Trace[0], "检索未完成") || len(result.Errors) != 1 || len(result.Paths) > 0 {
		t.Fatal(r.Code, r.Body)
	}
	if request(q, "POST", "/api/resolve", body, "users").Code != 403 {
		t.Fatal("debug bypassed administrator check")
	}
}
