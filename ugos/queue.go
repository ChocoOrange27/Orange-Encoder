// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"context"
	"crypto/rand"
	"encoding/hex"
	"encoding/json"
	"errors"
	"fmt"
	"log"
	"os"
	"path"
	"path/filepath"
	"slices"
	"strings"
	"sync"
	"time"

	"orangeencoder/internal/engine"
)

const maxJobs = 200
const maxParallel = 3

type job struct {
	PreviewKey  string          `json:"previewKey,omitempty"`
	ID          string          `json:"id"`
	Src         string          `json:"src"`
	Dest        string          `json:"dest"`
	Info        engine.Info     `json:"info"`
	Options     engine.Options  `json:"options"`
	Independent bool            `json:"independent"`
	Status      string          `json:"status"`
	Progress    engine.Progress `json:"progress"`
	Error       string          `json:"error"`
	Diagnostic  string          `json:"diagnostic,omitempty"`
	Output      string          `json:"output"`
	OutputSize  int64           `json:"outputSize"`
}

func newID() string {
	var b [16]byte
	rand.Read(b[:])
	return hex.EncodeToString(b[:])
}

func (j *job) reset() {
	j.Status = "pending"
	j.Output, j.Error, j.Diagnostic, j.OutputSize = "", "", "", 0
	j.Progress = engine.Progress{}
}

func (j job) outputDir() string {
	if j.Dest != "" {
		return j.Dest
	}
	return path.Dir(j.Src)
}

type queue struct {
	previewCancel context.CancelFunc
	localDir      string
	transfers     transferStore
	mu            sync.Mutex
	file          string
	lib           library
	media         engine.Engine
	jobs          []job
	parallel      int
	active        map[string]context.CancelFunc
	wake          chan struct{}
	probes        chan struct{}
	thumbs        chan struct{}
}

func loadQueue(data string, lib library, e engine.Engine) (*queue, error) {
	lib.local = filepath.Join(data, "media")
	if err := os.MkdirAll(lib.local, 0700); err != nil {
		return nil, fmt.Errorf("无法初始化应用空间 · %w", err)
	}
	if st, err := os.Lstat(lib.local); err != nil || !st.IsDir() {
		return nil, errors.New("应用空间路径无效")
	}
	q := &queue{
		file: filepath.Join(data, "queue.json"), localDir: lib.local, lib: lib, media: e, jobs: []job{},
		parallel: 1, active: make(map[string]context.CancelFunc),
		wake: make(chan struct{}, 1), probes: make(chan struct{}, 1), thumbs: make(chan struct{}, 2),
	}
	// An invalid or missing preference must never prevent loading older queues.
	var pref parallelSetting
	if st, err := os.Lstat(q.parallelFile()); err == nil && st.Mode().IsRegular() && st.Size() <= 1024 {
		if b, err := os.ReadFile(q.parallelFile()); err == nil && json.Unmarshal(b, &pref) == nil && pref.Parallel >= 1 && pref.Parallel <= maxParallel {
			q.parallel = pref.Parallel
		}
	}
	b, err := os.ReadFile(q.file)
	if os.IsNotExist(err) {
		return q, nil
	}
	if err != nil {
		return nil, err
	}
	if err = json.Unmarshal(b, &q.jobs); err != nil {
		return nil, err
	}
	for i := range q.jobs {
		j := &q.jobs[i]
		// An unexpected restart never starts writing to grants on its own.
		if j.Status == "running" {
			j.Status = "failed"
			j.Error = "上次转码被中断，请确认原片后重试"
		}
		if j.Status == "queued" {
			j.reset()
		}
	}
	return q, nil
}

type parallelSetting struct {
	Parallel int `json:"parallel"`
}

func (q *queue) parallelFile() string {
	return filepath.Join(filepath.Dir(q.file), "parallel.json")
}

func (q *queue) save() error { return writeQueueFile(q.file, q.jobs) }

func writeQueueFile(name string, value any) error {
	b, err := json.Marshal(value)
	if err != nil {
		return err
	}
	f, err := os.CreateTemp(filepath.Dir(name), ".queue-*")
	if err != nil {
		return err
	}
	defer os.Remove(f.Name())
	if _, err = f.Write(b); err == nil {
		err = f.Sync()
	}
	if closeErr := f.Close(); err == nil {
		err = closeErr
	}
	if err != nil {
		return err
	}
	return os.Rename(f.Name(), name)
}

func (q *queue) commit(old []job) error {
	if err := q.save(); err != nil {
		q.jobs = old
		log.Printf("queue save: %v", err)
		return errors.New("无法保存队列，请检查应用数据目录和可用空间")
	}
	q.signal()
	return nil
}

func (q *queue) signal() {
	select {
	case q.wake <- struct{}{}:
	default:
	}
}

func (q *queue) index(id string) int {
	return slices.IndexFunc(q.jobs, func(j job) bool { return j.ID == id })
}

func (q *queue) checkDest(dest string) error {
	if dest == "" {
		return nil
	}
	f, err := q.lib.open(dest, true)
	if err != nil {
		return err
	}
	defer f.Close()
	if q.lib.readOnly(dest) || !dirWritable(f) {
		return errors.New("输出目录只读，请选择有写入权限的文件夹")
	}
	return nil
}

type addRequest struct {
	Paths   []string       `json:"paths"`
	Dest    string         `json:"dest"`
	Options engine.Options `json:"options"`
}

func (q *queue) add(ctx context.Context, req addRequest) ([]string, error) {
	if len(req.Paths) < 1 || len(req.Paths) > 50 {
		return nil, errors.New("每次请选择 1 到 50 个视频")
	}
	if err := engine.Validate(req.Options); err != nil {
		return nil, err
	}
	if err := q.checkDest(req.Dest); err != nil {
		return nil, err
	}
	select {
	case q.probes <- struct{}{}:
		defer func() { <-q.probes }()
	default:
		return nil, errors.New("正在读取其他视频，请稍后再试")
	}
	q.mu.Lock()
	count := len(q.jobs)
	q.mu.Unlock()
	if count+len(req.Paths) > maxJobs {
		return nil, errors.New("队列最多保留 200 项，请先清理已结束任务")
	}
	added := []job{}
	failures := []string{}
	// A single-file mapping has no writable parent. Use the configured
	// export directory if possible, otherwise keep the output in app storage.
	configured := ""
	if req.Dest == "" {
		for _, m := range q.lib.mounts() {
			if m.isOutput && q.checkDest(m.virtual) == nil {
				configured = m.virtual
				break
			}
		}
	}
	for _, src := range req.Paths {
		if err := ctx.Err(); err != nil {
			return nil, err
		}
		f, err := q.lib.open(src, false)
		var info engine.Info
		var stamp string
		if err == nil {
			child, cancel := context.WithTimeout(ctx, 20*time.Second)
			stamp = sourceStamp(f)
			info, err = q.media.ProbeFile(child, f)
			cancel()
			f.Close()
		}
		if err != nil {
			failures = append(failures, fmt.Sprintf("%s · %v", path.Base(src), err))
			continue
		}
		dest := req.Dest
		if dest == "" && strings.HasPrefix(src, openedRoot+"/") {
			dest = configured
			if dest == "" {
				dest = localRoot
			}
		} else if dest == "" && configured != "" && q.checkDest(path.Dir(src)) != nil {
			dest = configured
		}
		added = append(added, job{ID: newID(), PreviewKey: stamp, Src: src, Dest: dest, Info: info, Options: req.Options.Normalized(), Status: "pending"})
	}
	if len(added) == 0 {
		return failures, nil
	}
	q.mu.Lock()
	defer q.mu.Unlock()
	if len(q.jobs)+len(added) > maxJobs {
		return nil, errors.New("队列已满，请清理后重试")
	}
	old := q.jobs
	q.jobs = append(q.jobs, added...)
	return failures, q.commit(old)
}

type editRequest struct {
	IDs         []string        `json:"ids"`
	Dest        *string         `json:"dest"`
	Options     *engine.Options `json:"options"`
	Independent *bool           `json:"independent"`
}

func (q *queue) edit(req editRequest) error {
	if len(req.IDs) == 0 || len(req.IDs) > maxJobs {
		return errors.New("请选择待处理的任务")
	}
	if req.Dest != nil {
		if err := q.checkDest(*req.Dest); err != nil {
			return err
		}
	}
	if req.Options != nil {
		if err := engine.Validate(*req.Options); err != nil {
			return err
		}
	}
	q.mu.Lock()
	defer q.mu.Unlock()
	next := slices.Clone(q.jobs)
	for _, id := range req.IDs {
		i := q.index(id)
		if i < 0 || next[i].Status != "pending" {
			return errors.New("任务已变化，请刷新后重试")
		}
		if req.Dest != nil {
			next[i].Dest = *req.Dest
		}
		if req.Options != nil {
			next[i].Options = req.Options.Normalized()
		}
		if req.Independent != nil {
			next[i].Independent = *req.Independent
		}
	}
	old := q.jobs
	q.jobs = next
	return q.commit(old)
}

type actionRequest struct {
	Action string `json:"action"`
	ID     string `json:"id"`
	Limit  int    `json:"limit"`
}

func (q *queue) action(req actionRequest) error {
	// Recheck before starting, including jobs saved with "same as source".
	// Do not hold the queue mutex while waiting for a mounted filesystem.
	var checked map[string]error
	if req.Action == "start" {
		checked = make(map[string]error)
		q.mu.Lock()
		for _, j := range q.jobs {
			if j.Status == "pending" {
				checked[j.outputDir()] = nil
			}
		}
		q.mu.Unlock()
		for dir := range checked {
			checked[dir] = q.checkDest(dir)
		}
	}
	q.mu.Lock()
	defer q.mu.Unlock()
	if req.Action == "parallel" {
		if req.Limit < 1 || req.Limit > maxParallel {
			return errors.New("同时转码的任务数应为 1 到 3")
		}
		if err := writeQueueFile(q.parallelFile(), parallelSetting{Parallel: req.Limit}); err != nil {
			log.Printf("parallel setting: %v", err)
			return errors.New("无法保存并发设置，请检查应用数据目录和可用空间")
		}
		q.parallel = req.Limit
		q.signal()
		return nil
	}
	old := slices.Clone(q.jobs)
	index := q.index(req.ID)
	switch req.Action {
	case "start":
		for _, j := range q.jobs {
			if j.Status != "pending" {
				continue
			}
			if err, ok := checked[j.outputDir()]; !ok {
				return errors.New("输出位置已变化，请刷新后重试")
			} else if err != nil {
				return fmt.Errorf("%s · %w", j.outputDir(), err)
			}
		}
		if q.previewCancel != nil {
			q.previewCancel()
		}
		for i, j := range q.jobs {
			if j.Status == "pending" {
				q.jobs[i].Status = "queued"
			}
		}
	case "stop":
		for i, j := range q.jobs {
			if j.Status == "queued" {
				q.jobs[i].reset()
			}
		}
		for _, cancel := range q.active {
			cancel()
		}
		// Cancellation cannot be rolled back. Restoring queued jobs after
		// a failed save would launch them as the canceled workers exit.
		if err := q.save(); err != nil {
			log.Printf("queue stop: %v", err)
			return errors.New("已请求停止全部任务，但无法保存队列，请检查应用数据目录和可用空间")
		}
		return nil
	case "clear":
		q.jobs = slices.DeleteFunc(q.jobs, func(j job) bool { return j.Status == "done" || j.Status == "failed" || j.Status == "canceled" })
	default:
		if index < 0 {
			return errors.New("任务不存在")
		}
		j := &q.jobs[index]
		switch req.Action {
		case "cancel":
			if cancel := q.active[j.ID]; j.Status == "running" && cancel != nil {
				cancel()
			} else if j.Status == "queued" || j.Status == "pending" {
				j.Status = "canceled"
			} else {
				return errors.New("任务已经结束")
			}
		case "remove":
			if j.Status == "running" {
				return errors.New("请先取消正在转码的任务")
			}
			q.jobs = slices.Delete(q.jobs, index, index+1)
		case "retry":
			if j.Status != "failed" && j.Status != "canceled" {
				return errors.New("只能重试已失败或已取消的任务")
			}
			j.reset()
		case "duplicate":
			if len(q.jobs) >= maxJobs {
				return errors.New("队列已满")
			}
			copy := *j
			copy.reset()
			copy.ID, copy.Independent = newID(), true
			q.jobs = slices.Insert(q.jobs, index+1, copy)
		default:
			return errors.New("无效操作")
		}
	}
	return q.commit(old)
}

func (q *queue) run(ctx context.Context) {
	q.schedule(ctx, q.encode)
}

// Only this dispatcher reserves slots. Dropping the limit never cancels
// work, and a canceled encoder owns its slot until its files are closed.
func (q *queue) schedule(ctx context.Context, encode func(context.Context, job) (string, int64, error)) {
	var workers sync.WaitGroup
	defer workers.Wait()
	for {
		select {
		case <-ctx.Done():
			return
		case <-q.wake:
		}
		for {
			q.mu.Lock()
			if ctx.Err() != nil || q.previewCancel != nil || len(q.active) >= q.parallel {
				q.mu.Unlock()
				break
			}
			index := slices.IndexFunc(q.jobs, func(j job) bool { return j.Status == "queued" })
			if index < 0 {
				q.mu.Unlock()
				break
			}
			j := &q.jobs[index]
			j.Status = "running"
			child, cancel := context.WithCancel(ctx)
			q.active[j.ID] = cancel
			snapshot := *j
			if err := q.save(); err != nil {
				log.Printf("queue checkpoint: %v", err)
			}
			q.mu.Unlock()

			workers.Go(func() {
				defer cancel()
				output, size, err := encode(child, snapshot)
				q.mu.Lock()
				defer q.mu.Unlock()
				// Edits to other rows can reorder the slice while we encode.
				finished := &q.jobs[q.index(snapshot.ID)]
				switch {
				case err == nil:
					finished.Status, finished.Output, finished.OutputSize = "done", output, size
				case child.Err() != nil:
					finished.Status = "canceled"
				default:
					finished.Status = "failed"
					finished.Error = err.Error()
					finished.Diagnostic = engine.Diagnostic(err)
				}
				delete(q.active, snapshot.ID)
				if err := q.save(); err != nil {
					log.Printf("queue checkpoint: %v", err)
				}
				q.signal()
			})
		}
	}
}

func (q *queue) encode(ctx context.Context, j job) (string, int64, error) {
	src, err := q.lib.open(j.Src, false)
	if err != nil {
		return "", 0, err
	}
	defer src.Close()
	if st, e := src.Stat(); e != nil || st.Size() != j.Info.Size {
		return "", 0, errors.New("原片已改变，请重新导入")
	}
	dest := j.outputDir()
	parent, err := q.lib.output(dest)
	if err != nil {
		return "", 0, err
	}
	defer parent.Close()
	tempFile := ".orange-" + newID() + ".part"
	out, err := parent.OpenFile(tempFile, os.O_RDWR|os.O_CREATE|os.O_EXCL, 0640)
	if err != nil {
		return "", 0, errors.New("无法写入输出目录，请授权读写或更换文件夹")
	}
	defer parent.Remove(tempFile)
	defer out.Close()
	result, err := q.media.EncodeFile(ctx, src, out, j.Options, func(p engine.Progress) {
		q.mu.Lock()
		defer q.mu.Unlock()
		q.jobs[q.index(j.ID)].Progress = p
	})
	if err != nil {
		return "", 0, err
	}
	st, err := out.Stat()
	check, e := parent.Lstat(tempFile)
	if err != nil || e != nil || !os.SameFile(st, check) {
		return "", 0, errors.New("转码期间临时文件被更改")
	}
	if err = ctx.Err(); err != nil {
		return "", 0, err
	}
	name, err := publish(tempFile, parent, j.Src, j.Options.Format, result.Info.Codec)
	if err != nil {
		return "", 0, err
	}
	return path.Join(dest, name), result.Info.Size, nil
}
