// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"errors"
	"fmt"
	"io"
	"mime"
	"net/http"
	"os"
	"path"
	"path/filepath"
	"regexp"
	"strconv"
	"strings"
	"sync"
	"time"
	"unicode"
	"unicode/utf8"

	"orangeencoder/internal/engine"
)

const (
	chunkBytes = 4 << 20
	maxUploads = 8
	uploadTTL  = time.Hour
)

type transferStore struct {
	mu     sync.Mutex
	active map[string]*upload
}

// Keep the original file descriptor open until the final, atomic link.
// Only one request may write a session. Never hold the store lock while
// waiting for the client to send the request body or while flushing to disk.
type upload struct {
	owner, name, temp string
	total, offset     int64
	file              *os.File
	root              *os.Root
	busy, canceled    bool
	last              time.Time
	expiry            *time.Timer
}

type uploadResult struct {
	ID     string `json:"id"`
	Offset int64  `json:"offset"`
	Path   string `json:"path,omitempty"`
}

var uploadTemp = regexp.MustCompile(`^\.orange-upload-[0-9a-f]{32}\.part$`)

// On restart there are no live clients that can resume an in-memory session.
// Restrict cleanup to our exact private prefix, regular files and this root.
func (q *queue) cleanupUploads() {
	root, err := os.OpenRoot(q.localDir)
	if err != nil {
		return
	}
	defer root.Close()
	dir, err := root.Open(".")
	if err != nil {
		return
	}
	defer dir.Close()
	for {
		entries, err := dir.ReadDir(256)
		for _, entry := range entries {
			if !uploadTemp.MatchString(entry.Name()) {
				continue
			}
			st, err := root.Lstat(entry.Name())
			if err == nil && st.Mode().IsRegular() {
				_ = root.Remove(entry.Name())
			}
		}
		if err != nil {
			return
		}
	}
}

// Caller holds s.mu and owns the only writer, or the session is idle.
func (s *transferStore) discard(id string, u *upload) {
	delete(s.active, id)
	u.expiry.Stop()
	st, _ := u.file.Stat()
	u.file.Close()
	if current, err := u.root.Lstat(u.temp); err == nil && st != nil && os.SameFile(st, current) {
		_ = u.root.Remove(u.temp)
	}
	u.root.Close()
}

func (s *transferStore) expire(id string) {
	s.mu.Lock()
	defer s.mu.Unlock()
	u := s.active[id]
	if u == nil {
		return
	}
	if u.busy {
		u.expiry.Reset(uploadTTL)
		return
	}
	if left := uploadTTL - time.Since(u.last); left > 0 {
		u.expiry.Reset(left)
		return
	}
	s.discard(id, u)
}

func (s *transferStore) cancel(id, owner string) error {
	s.mu.Lock()
	defer s.mu.Unlock()
	u := s.active[id]
	if u == nil || u.owner != owner {
		return errors.New("上传任务不存在或已过期")
	}
	if u.busy {
		u.canceled = true
	} else {
		s.discard(id, u)
	}
	return nil
}

func transferName(name string) bool {
	return len(name) <= 255 && visible(name) && filepath.IsLocal(name) &&
		!strings.Contains(name, ":") && strings.IndexFunc(name, unicode.IsControl) < 0 && engine.Supported(name)
}

func (s *transferStore) begin(dir, owner, id, name string, total, offset int64) (string, *upload, error) {
	s.mu.Lock()
	defer s.mu.Unlock()
	if id != "" {
		u := s.active[id]
		if u == nil || u.owner != owner || u.canceled {
			return "", nil, errors.New("上传任务不存在或已过期")
		}
		if u.busy || u.name != name || u.total != total || u.offset != offset {
			return "", nil, errors.New("上传进度或文件信息不一致")
		}
		u.busy = true
		return id, u, nil
	}
	if offset != 0 {
		return "", nil, errors.New("首次上传必须从文件开头开始")
	}
	if len(s.active) >= maxUploads {
		return "", nil, errors.New("同时上传的任务过多，请稍后重试")
	}
	root, err := os.OpenRoot(dir)
	if err != nil {
		return "", nil, errors.New("应用空间不可用")
	}
	id = newID()
	temp := ".orange-upload-" + id + ".part"
	f, err := root.OpenFile(temp, os.O_CREATE|os.O_EXCL|os.O_RDWR, 0600)
	if err != nil {
		root.Close()
		return "", nil, errors.New("无法在应用空间创建文件，请检查剩余空间")
	}
	u := &upload{owner: owner, name: name, temp: temp, total: total, file: f, root: root, busy: true}
	if s.active == nil {
		s.active = make(map[string]*upload)
	}
	s.active[id] = u
	u.expiry = time.AfterFunc(uploadTTL, func() { s.expire(id) })
	return id, u, nil
}

func (u *upload) publish() (string, error) {
	st, err := u.file.Stat()
	entry, e := u.root.Lstat(u.temp)
	if err != nil || e != nil || !os.SameFile(st, entry) || st.Size() != u.total {
		return "", errors.New("上传文件长度或内容已变更，请重新上传")
	}
	ext := path.Ext(u.name)
	stem := strings.TrimSuffix(u.name, ext)
	for i := 1; i <= 9999; i++ {
		suffix := ext
		if i > 1 {
			suffix = fmt.Sprintf(" (%d)%s", i, ext)
		}
		for len(stem)+len(suffix) > 255 {
			_, size := utf8.DecodeLastRuneInString(stem)
			stem = stem[:len(stem)-size]
		}
		name := stem + suffix
		if err := u.root.Link(u.temp, name); err == nil {
			return localRoot + "/" + name, nil
		} else if !os.IsExist(err) {
			return "", errors.New("无法保存上传文件，请检查应用空间")
		}
	}
	return "", errors.New("同名文件过多，请重命名后上传")
}

func (q *queue) uploadChunk(w http.ResponseWriter, r *http.Request) (uploadResult, error) {
	query := r.URL.Query()
	name, id := query.Get("name"), query.Get("id")
	size, err := strconv.ParseInt(query.Get("size"), 10, 64)
	offset, e := strconv.ParseInt(query.Get("offset"), 10, 64)
	if err != nil || e != nil || size <= 0 || offset < 0 || offset >= size || !transferName(name) {
		return uploadResult{}, errors.New("请选择文件名有效、非空且支持的视频文件")
	}
	limit := min(int64(chunkBytes), size-offset)
	if r.ContentLength == 0 || r.ContentLength > limit {
		return uploadResult{}, errors.New("上传分块大小无效")
	}
	s := &q.transfers
	id, u, err := s.begin(q.localDir, r.Header.Get("Ugreen-User-ID"), id, name, size, offset)
	if err != nil {
		return uploadResult{}, err
	}

	n, err := io.Copy(io.NewOffsetWriter(u.file, offset), http.MaxBytesReader(w, r.Body, limit))
	if err == nil && offset+n == size {
		err = u.file.Sync()
	}
	s.mu.Lock()
	defer s.mu.Unlock()
	if err != nil || r.Context().Err() != nil || u.canceled || n <= 0 || r.ContentLength >= 0 && n != r.ContentLength {
		s.discard(id, u)
		return uploadResult{}, errors.New("上传已取消或中断，请检查连接和应用空间")
	}
	u.offset = offset + n
	result := uploadResult{ID: id, Offset: u.offset}
	if u.offset == size {
		defer s.discard(id, u)
		result.Path, err = u.publish()
		return result, err
	}
	u.last = time.Now()
	u.busy = false
	return result, nil
}

func localVideo(v string) bool {
	name, ok := strings.CutPrefix(v, localRoot+"/")
	return ok && transferName(name)
}

func (q *queue) removeLocal(v string) error {
	if !localVideo(v) {
		return errDenied
	}
	// Serialize with imports, which probe an input before adding it to jobs.
	select {
	case q.probes <- struct{}{}:
		defer func() { <-q.probes }()
	default:
		return errors.New("正在读取视频，请稍后再删除")
	}
	root, err := os.OpenRoot(q.localDir)
	if err != nil {
		return errDenied
	}
	defer root.Close()
	name := path.Base(v)
	q.mu.Lock()
	defer q.mu.Unlock()
	for _, j := range q.jobs {
		if (j.Status == "pending" || j.Status == "queued" || j.Status == "running") && (j.Src == v || j.Output == v) {
			return errors.New("文件仍在队列中，请先移除或结束对应任务")
		}
	}
	st, err := root.Lstat(name)
	if err != nil || !st.Mode().IsRegular() {
		return errDenied
	}
	if err := root.Remove(name); err != nil {
		return errors.New("删除应用空间文件失败，请稍后再试")
	}
	return nil
}

// Preserve ServeContent's standard range handling and Content-Range header,
// but send a JSON error instead of an attachment for an invalid range.
type rangeResponse struct {
	http.ResponseWriter
	failed bool
}

func (w *rangeResponse) WriteHeader(code int) {
	if code < 400 {
		w.ResponseWriter.WriteHeader(code)
		return
	}
	w.failed = true
	w.Header().Del("Content-Disposition")
	w.Header().Del("Content-Length")
	respond(w.ResponseWriter, code, map[string]string{"error": "下载范围无效，请重新下载"})
}

func (w *rangeResponse) Write(p []byte) (int, error) {
	if w.failed {
		return len(p), nil
	}
	return w.ResponseWriter.Write(p)
}

func (q *queue) download(w http.ResponseWriter, r *http.Request) error {
	v := r.URL.Query().Get("path")
	allowed := localVideo(v)
	var expected int64
	if !allowed {
		q.mu.Lock()
		for _, j := range q.jobs {
			if v != "" && j.Status == "done" && j.Output == v {
				allowed = true
				expected = j.OutputSize
				break
			}
		}
		q.mu.Unlock()
	}
	if !allowed {
		return errDenied
	}
	f, err := q.lib.open(v, false)
	if err != nil {
		return errDenied
	}
	defer f.Close()
	st, err := f.Stat()
	if err != nil || !st.Mode().IsRegular() || expected > 0 && st.Size() != expected {
		return errDenied
	}
	name := path.Base(v)
	w.Header().Set("Content-Disposition", mime.FormatMediaType("attachment", map[string]string{"filename": name}))
	w.Header().Set("Content-Type", "application/octet-stream")
	if r.Header.Get("Range") != "" {
		w = &rangeResponse{ResponseWriter: w}
	}
	http.ServeContent(w, r, name, st.ModTime(), f)
	return nil
}

// The caller has already checked the UGOS gateway and administrator identity.
func (q *queue) transfer(w http.ResponseWriter, r *http.Request) {
	var err error
	var data any = map[string]bool{"ok": true}
	switch r.Method + " " + r.URL.Path {
	case "POST /api/upload":
		data, err = q.uploadChunk(w, r)
	case "POST /api/upload/cancel":
		var req struct {
			ID string `json:"id"`
		}
		if err = decode(w, r, &req); err == nil {
			err = q.transfers.cancel(req.ID, r.Header.Get("Ugreen-User-ID"))
		}
	case "POST /api/remove-local":
		var req struct {
			Path string `json:"path"`
		}
		if err = decode(w, r, &req); err == nil {
			err = q.removeLocal(req.Path)
		}
	case "GET /api/download", "HEAD /api/download":
		err = q.download(w, r)
		if err == nil {
			return
		}
	default:
		respond(w, 404, map[string]string{"error": "找不到此操作"})
		return
	}
	if err != nil {
		respond(w, 400, map[string]string{"error": err.Error()})
		return
	}
	respond(w, 200, data)
}
