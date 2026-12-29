// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"context"
	"encoding/json"
	"errors"
	"flag"
	"fmt"
	"io"
	"log"
	"mime"
	"net"
	"net/http"
	"orangeencoder/internal/engine"
	"os"
	"os/signal"
	"path/filepath"
	"strconv"
	"strings"
	"syscall"
	"time"
)

var version = "0.1.9-dev"

func respond(w http.ResponseWriter, status int, payload any) {
	w.Header().Set("Content-Type", "application/json; charset=utf-8")
	w.WriteHeader(status)
	json.NewEncoder(w).Encode(payload)
}

func decode(w http.ResponseWriter, r *http.Request, v any) error {
	media, _, err := mime.ParseMediaType(r.Header.Get("Content-Type"))
	if err != nil || media != "application/json" {
		return errors.New("请求必须使用 JSON")
	}
	dec := json.NewDecoder(http.MaxBytesReader(w, r.Body, 256<<10))
	dec.DisallowUnknownFields()
	if dec.Decode(v) != nil || dec.Decode(new(any)) != io.EOF {
		return errors.New("请求格式错误或内容过长")
	}
	return nil
}

type jobState struct {
	job
	OutputWritable bool `json:"outputWritable"`
}

func (q *queue) state() any {
	roots := q.lib.roots()
	hardware := q.media.Hardware()
	q.mu.Lock()
	running := len(q.active) > 0
	parallel := q.parallel
	jobs := make([]jobState, len(q.jobs))
	for i, j := range q.jobs {
		jobs[i].job = j
		if j.Status == "queued" {
			running = true
		}
	}
	q.mu.Unlock()
	// Permissions can change independently of a saved queue. Probe each
	// destination only once per snapshot and never persist the result.
	checked := make(map[string]bool)
	for i, j := range jobs {
		dest := j.outputDir()
		if _, ok := checked[dest]; !ok {
			checked[dest] = q.checkDest(dest) == nil
		}
		jobs[i].OutputWritable = checked[dest]
	}
	return map[string]any{"version": version, "running": running, "parallel": parallel, "hardware": hardware, "roots": roots, "jobs": jobs}
}

func (q *queue) thumbnail(ctx context.Context, id string) ([]byte, error) {
	q.mu.Lock()
	i := q.index(id)
	if i < 0 {
		q.mu.Unlock()
		return nil, errDenied
	}
	src := q.jobs[i].Src
	q.mu.Unlock()
	select {
	case q.thumbs <- struct{}{}:
		defer func() { <-q.thumbs }()
	case <-ctx.Done():
		return nil, ctx.Err()
	}
	f, err := q.lib.open(src, false)
	if err != nil {
		return nil, err
	}
	defer f.Close()
	return q.media.ThumbnailFile(ctx, f)
}

func (q *queue) ServeHTTP(w http.ResponseWriter, r *http.Request) {
	w.Header().Set("Cache-Control", "no-store")
	w.Header().Set("X-Content-Type-Options", "nosniff")
	fail := func(status int, msg string) { respond(w, status, map[string]string{"error": msg}) }
	// UGOS validates Ugreen-Ttk at the gateway before populating these
	// headers. Never expose the underlying service to a LAN interface.
	host, _, _ := net.SplitHostPort(r.RemoteAddr)
	local := net.ParseIP(host).IsLoopback()
	if local && r.URL.Path == "/api/healthz" && (r.Method == "GET" || r.Method == "HEAD") {
		// Local readiness check only. Never expose paths, user or queue data.
		w.Header().Set("Content-Type", "text/plain; charset=utf-8")
		fmt.Fprintln(w, "ok")
		return
	}
	if !local || len(r.Header.Values("Ugreen-User-ID")) != 1 || strings.TrimSpace(r.Header.Get("Ugreen-User-ID")) == "" {
		fail(401, "请从 UGOS 桌面打开应用")
		return
	}
	if r.Header.Get("Ugreen-User-Type") != "admin" || len(r.Header.Values("Ugreen-User-Type")) != 1 || r.Header.Get("X-Orange") != "1" || r.Header.Get("Sec-Fetch-Site") == "cross-site" {
		fail(403, "请以 UGOS 管理员身份使用本应用")
		return
	}
	ctx := r.Context()
	var err error
	var data any = map[string]bool{"ok": true}
	switch r.Method + " " + r.URL.Path {
	case "GET /api/state":
		data = q.state()
	case "GET /api/directories":
		data = q.lib.access(true)
	case "GET /api/list":
		data, err = q.lib.list(r.URL.Query().Get("path"))
	case "POST /api/resolve":
		var req struct {
			Paths []string        `json:"paths"`
			Files []incomingVideo `json:"files"`
			Debug bool            `json:"debug"`
		}
		if err = decode(w, r, &req); err == nil {
			data, err = q.lib.resolveDrop(ctx, req.Paths, req.Files, req.Debug)
		}
	case "POST /api/upload", "POST /api/upload/cancel", "POST /api/remove-local", "GET /api/download", "HEAD /api/download":
		q.transfer(w, r)
		return
	case "GET /api/thumb":
		b, e := q.thumbnail(ctx, r.URL.Query().Get("id"))
		if e != nil {
			fail(404, "无法读取预览")
			return
		}
		w.Header().Set("Content-Type", "image/jpeg")
		w.Write(b)
		return
	case "POST /api/preview", "POST /api/preview/apply":
		var req previewRequest
		if err = decode(w, r, &req); err == nil {
			data, err = q.preview(ctx, req, r.URL.Path == "/api/preview/apply")
		}
	case "POST /api/add":
		var req addRequest
		if err = decode(w, r, &req); err == nil {
			var errs []string
			errs, err = q.add(ctx, req)
			data = map[string]any{"errors": errs}
		}
	case "POST /api/edit":
		var req editRequest
		if err = decode(w, r, &req); err == nil {
			err = q.edit(req)
		}
	case "POST /api/action":
		var req actionRequest
		if err = decode(w, r, &req); err == nil {
			err = q.action(req)
		}
	default:
		fail(404, "找不到此操作")
		return
	}
	if err != nil {
		fail(400, err.Error())
		return
	}
	respond(w, 200, data)
}

func main() {
	// UGOS supplies the assigned port on every launch. The local flag is
	// only for standalone test runs and is absent from the package command.
	localPort := flag.String("port", "", "HTTP port for standalone tests")
	flag.Parse()
	log.Printf("Orange Encoder %s · 正在启动", version)
	raw := os.Getenv("APP_HTTP_PORT")
	if raw == "" {
		raw = os.Getenv("UGAPP_PORT_HTTP")
	}
	if raw == "" {
		raw = *localPort
	}
	port, err := strconv.ParseUint(raw, 10, 16)
	if err != nil || port == 0 {
		log.Fatal("UGOS 动态端口缺失或无效，请检查 APP_HTTP_PORT 和 UGAPP_PORT_HTTP")
	}
	install, data, shared := os.Getenv("UGAPP_INSTALL_DIR"), os.Getenv("UGAPP_DATA_DIR"), os.Getenv("UGAPP_SHARED_DIR")
	if shared == "" {
		shared = filepath.Join(install, "shared")
	}
	for name, path := range map[string]string{"UGAPP_INSTALL_DIR": install, "UGAPP_DATA_DIR": data, "UGAPP_SHARED_DIR": shared} {
		if !filepath.IsAbs(path) || filepath.Clean(path) == "/" {
			log.Fatalf("UGOS 目录变量 %s 缺失或无效", name)
		}
	}
	bin := filepath.Join(install, "bin")
	for _, name := range []string{"ffmpeg", "ffprobe"} {
		if st, e := os.Stat(filepath.Join(bin, name)); e != nil || !st.Mode().IsRegular() {
			log.Fatal("缺少内置引擎 ", name)
		}
	}
	for _, dir := range []string{filepath.Join(install, "lib", "dri"), "/lib/x86_64-linux-gnu/dri", "/usr/lib/x86_64-linux-gnu/dri"} {
		if _, err := os.Stat(filepath.Join(dir, "iHD_drv_video.so")); err == nil {
			os.Setenv("LIBVA_DRIVERS_PATH", dir)
			os.Setenv("LIBVA_DRIVER_NAME", "iHD")
			break
		}
	}
	q, err := loadQueue(data, library{shared: shared, install: install, cache: os.Getenv("UGAPP_CACHE_DIR"), grants: &grantCache{socket: "/run/ugreen.pub/ugreen_openapi.sock"}}, engine.Engine{FFmpeg: filepath.Join(bin, "ffmpeg"), FFprobe: filepath.Join(bin, "ffprobe")})
	if err != nil {
		log.Fatal("加载应用数据失败，已保留原文件 · ", err)
	}
	q.cleanupUploads()
	ctx, stop := signal.NotifyContext(context.Background(), os.Interrupt, syscall.SIGTERM)
	defer stop()
	addr := fmt.Sprintf("127.0.0.1:%d", port)
	listener, err := net.Listen("tcp4", addr)
	if err != nil {
		log.Fatal("监听失败 · ", err)
	}
	srv := &http.Server{Handler: q, ReadHeaderTimeout: 5 * time.Second, ReadTimeout: 3 * time.Minute, IdleTimeout: 45 * time.Second, MaxHeaderBytes: 32768, BaseContext: func(net.Listener) context.Context { return ctx }}
	done := make(chan struct{})
	go func() { defer close(done); q.run(ctx) }()
	go func() {
		if err := srv.Serve(listener); err != nil && !errors.Is(err, http.ErrServerClosed) {
			log.Print(err)
			stop()
		}
	}()
	log.Printf("Orange Encoder %s · %s", version, addr)
	<-ctx.Done()
	end, cancel := context.WithTimeout(context.Background(), 8*time.Second)
	defer cancel()
	srv.Shutdown(end)
	select {
	case <-done:
	case <-end.Done():
		log.Print("shutdown timeout")
	}
}
