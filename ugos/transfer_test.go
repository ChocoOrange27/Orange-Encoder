// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"bytes"
	"encoding/json"
	"fmt"
	"io"
	"mime"
	"net/http/httptest"
	"net/url"
	"os"
	"path/filepath"
	"runtime"
	"strings"
	"testing"
	"time"
)

func uploadURL(name string, size, offset int64, id string) string {
	return fmt.Sprintf("/api/upload?name=%s&size=%d&offset=%d&id=%s", url.QueryEscape(name), size, offset, url.QueryEscape(id))
}

func transferRequest(q *queue, method, target, user string, body io.Reader, byteRange string) *httptest.ResponseRecorder {
	r := httptest.NewRequest(method, target, body)
	r.RemoteAddr = "127.0.0.1:12345"
	r.Header.Set("Ugreen-User-ID", user)
	r.Header.Set("Ugreen-User-Type", "admin")
	r.Header.Set("X-Orange", "1")
	if r.URL.Path == "/api/upload" {
		r.Header.Set("Content-Type", "application/octet-stream")
	} else {
		r.Header.Set("Content-Type", "application/json")
	}
	if byteRange != "" {
		r.Header.Set("Range", byteRange)
	}
	w := httptest.NewRecorder()
	q.ServeHTTP(w, r)
	return w
}
func uploadOK(t *testing.T, q *queue, name string, total, offset int64, id string, body []byte) uploadResult {
	t.Helper()
	w := transferRequest(q, "POST", uploadURL(name, total, offset, id), "1", bytes.NewReader(body), "")
	var result uploadResult
	if w.Code != 200 || json.Unmarshal(w.Body.Bytes(), &result) != nil || result.ID == "" || id != "" && result.ID != id || result.Offset != offset+int64(len(body)) {
		t.Fatalf("upload %d %s", w.Code, w.Body.String())
	}
	return result
}
func deniedTransfer(t *testing.T, w *httptest.ResponseRecorder) {
	t.Helper()
	var msg struct{ Error string }
	if w.Code < 400 || json.Unmarshal(w.Body.Bytes(), &msg) != nil || msg.Error == "" {
		t.Fatalf("expected JSON failure, got %d %s", w.Code, w.Body.String())
	}
}

func TestTransferUploadRangeAndDelete(t *testing.T) {
	q := sandbox(t)
	name := "带 空格#1&2.MP4"
	first := bytes.Repeat([]byte{'z'}, chunkBytes)
	end := []byte("ending")
	total := int64(len(first) + len(end))
	part := uploadOK(t, q, name, total, 0, "", first)
	if part.Path != "" {
		t.Fatal("exposed unfinished upload")
	}
	listed, err := q.lib.list(localRoot)
	if err != nil || len(listed.Entries) != 0 {
		t.Fatal(listed, err)
	}
	for _, target := range []string{uploadURL(name, total, 1, part.ID), uploadURL(name, total-1, part.Offset, part.ID), uploadURL("other.mp4", total, part.Offset, part.ID)} {
		deniedTransfer(t, transferRequest(q, "POST", target, "1", strings.NewReader("x"), ""))
	}
	deniedTransfer(t, transferRequest(q, "POST", uploadURL(name, total, part.Offset, part.ID), "2", bytes.NewReader(end), ""))
	result := uploadOK(t, q, name, total, part.Offset, part.ID, end)
	if result.Path != localRoot+"/"+name {
		t.Fatal(result)
	}
	duplicate := uploadOK(t, q, name, 3, 0, "", []byte("abc"))
	if duplicate.Path != localRoot+"/带 空格#1&2 (2).MP4" {
		t.Fatal(duplicate)
	}
	download := "/api/download?path=" + url.QueryEscape(result.Path)
	w := transferRequest(q, "GET", download, "1", nil, fmt.Sprintf("bytes=%d-", part.Offset-1))
	_, params, _ := mime.ParseMediaType(w.Header().Get("Content-Disposition"))
	if w.Code != 206 || w.Body.String() != "zending" || params["filename"] != name {
		t.Fatal(w.Code, params, w.Body.Len())
	}
	invalid := transferRequest(q, "GET", download, "1", nil, "bytes=999999999-")
	deniedTransfer(t, invalid)
	if invalid.Code != 416 || invalid.Header().Get("Content-Disposition") != "" || invalid.Header().Get("Content-Range") != fmt.Sprintf("bytes */%d", total) {
		t.Fatal("invalid range response", invalid.Code, invalid.Header())
	}
	remove := func() *httptest.ResponseRecorder {
		data, _ := json.Marshal(map[string]string{"path": result.Path})
		return transferRequest(q, "POST", "/api/remove-local", "1", bytes.NewReader(data), "")
	}
	for _, status := range []string{"pending", "queued", "running"} {
		q.jobs = []job{{Status: status, Src: result.Path}}
		deniedTransfer(t, remove())
	}
	q.jobs[0].Status = "done"
	if w := remove(); w.Code != 200 {
		t.Fatal(w.Body)
	}
	deniedTransfer(t, transferRequest(q, "GET", download, "1", nil, ""))
	files, err := os.ReadDir(q.localDir)
	if err != nil || len(files) != 1 || files[0].Name() != filepath.Base(duplicate.Path) {
		t.Fatal(files, err)
	}
}

func TestTransferCancelAndExpiry(t *testing.T) {
	q := sandbox(t)
	// Total is deliberately larger than 32 bits. Only one byte is written.
	start := func() uploadResult { return uploadOK(t, q, "long.mp4", 1<<40, 0, "", []byte("a")) }
	cancel := func(id, user string) *httptest.ResponseRecorder {
		return transferRequest(q, "POST", "/api/upload/cancel", user, strings.NewReader(fmt.Sprintf(`{"id":%q}`, id)), "")
	}
	id := start().ID
	deniedTransfer(t, cancel(id, "2"))
	if w := cancel(id, "1"); w.Code != 200 {
		t.Fatal(w.Body)
	}
	deniedTransfer(t, transferRequest(q, "POST", uploadURL("long.mp4", 1<<40, 1, id), "1", strings.NewReader("b"), ""))
	id = start().ID
	q.transfers.mu.Lock()
	q.transfers.active[id].last = time.Now().Add(-2 * uploadTTL)
	q.transfers.mu.Unlock()
	q.transfers.expire(id)
	if files, err := os.ReadDir(q.localDir); err != nil || len(files) != 0 {
		t.Fatal(files, err)
	}
	stale := ".orange-upload-" + newID() + ".part"
	for _, file := range []string{stale, ".orange-upload-keep.part", "keep.mp4"} {
		if err := os.WriteFile(filepath.Join(q.localDir, file), []byte("keep"), 0600); err != nil {
			t.Fatal(err)
		}
	}
	q.cleanupUploads()
	if files, err := os.ReadDir(q.localDir); err != nil || len(files) != 2 {
		t.Fatal(files, err)
	}
	if _, err := os.Stat(filepath.Join(q.localDir, stale)); !os.IsNotExist(err) {
		t.Fatal(err)
	}
}

func TestTransferConcurrentCancel(t *testing.T) {
	q := sandbox(t)
	id := uploadOK(t, q, "clip.mp4", 5, 0, "", []byte("a")).ID
	target := uploadURL("clip.mp4", 5, 1, id)
	reader, writer := io.Pipe()
	defer reader.Close()
	defer writer.Close()
	done := make(chan *httptest.ResponseRecorder, 1)
	go func() { done <- transferRequest(q, "POST", target, "1", reader, "") }()
	if _, err := writer.Write([]byte("b")); err != nil {
		t.Fatal(err)
	}
	deniedTransfer(t, transferRequest(q, "POST", target, "1", strings.NewReader("bcde"), ""))
	w := transferRequest(q, "POST", "/api/upload/cancel", "1", strings.NewReader(fmt.Sprintf(`{"id":%q}`, id)), "")
	if w.Code != 200 {
		t.Fatal(w.Body)
	}
	writer.Close()
	deniedTransfer(t, <-done)
	if files, err := os.ReadDir(q.localDir); err != nil || len(files) > 0 {
		t.Fatal(files, err)
	}
}

func TestTransferScope(t *testing.T) {
	q := sandbox(t)
	for _, name := range []string{"../x.mp4", "/x.mp4", "a/b.mp4", "a\\b.mp4", ".hidden.mp4", "name\n.mp4", "x.exe", "file:alt.mp4"} {
		deniedTransfer(t, transferRequest(q, "POST", uploadURL(name, 1, 0, ""), "1", strings.NewReader("x"), ""))
	}
	if request(q, "POST", uploadURL("ok.mp4", 1, 0, ""), "x", "users").Code != 403 {
		t.Fatal("ordinary user allowed")
	}
	deniedTransfer(t, transferRequest(q, "POST", uploadURL("big.mp4", chunkBytes+1, 0, ""), "1", bytes.NewReader(make([]byte, chunkBytes+1)), ""))
	deniedTransfer(t, transferRequest(q, "POST", uploadURL("empty.mp4", 0, 0, ""), "1", nil, ""))
	// Force the streaming limit on an unknown-length request.
	deniedTransfer(t, transferRequest(q, "POST", uploadURL("clip.mp4", 3, 0, ""), "1", io.LimitReader(strings.NewReader("abcd"), 4), ""))
	if files, _ := os.ReadDir(q.localDir); len(files) != 0 {
		t.Fatal(files)
	}
	shared := filepath.Join(filepath.Dir(q.file), "shared", "短片", "result.mp4")
	if err := os.WriteFile(shared, []byte("result"), 0600); err != nil {
		t.Fatal(err)
	}
	v := "/短片/result.mp4"
	get := func(name string) *httptest.ResponseRecorder {
		return transferRequest(q, "GET", "/api/download?path="+url.QueryEscape(name), "1", nil, "")
	}
	deniedTransfer(t, get(v))
	q.jobs = []job{{Status: "done", Output: v, OutputSize: 6}}
	if w := get(v); w.Code != 200 || w.Body.String() != "result" {
		t.Fatal(w.Code, w.Body)
	}
	q.jobs[0].OutputSize = 7
	deniedTransfer(t, get(v))
	for _, p := range []string{v, localRoot + "/../queue.json", localRoot + "/../shared/短片/result.mp4", localRoot + "/.orange-upload-abc.part", localRoot + "2/result.mp4"} {
		b, _ := json.Marshal(map[string]string{"path": p})
		deniedTransfer(t, transferRequest(q, "POST", "/api/remove-local", "1", bytes.NewReader(b), ""))
	}
	if runtime.GOOS == "linux" {
		if err := os.Symlink(shared, filepath.Join(q.localDir, "link.mp4")); err != nil {
			t.Fatal(err)
		}
		deniedTransfer(t, get(localRoot+"/link.mp4"))
		deniedTransfer(t, transferRequest(q, "POST", "/api/remove-local", "1", strings.NewReader(fmt.Sprintf(`{"path":%q}`, localRoot+"/link.mp4")), ""))
	}
	if b, err := os.ReadFile(shared); err != nil || string(b) != "result" {
		t.Fatal(string(b), err)
	}
}
