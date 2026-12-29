// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"context"
	"errors"
	"os"
	"path/filepath"
	"reflect"
	"slices"
	"strconv"

	"orangeencoder/internal/engine"
)

// Options are a precondition for editing the shared queue. Only the quality
// step can change. A browser cannot choose an input path or temporary file.
type previewRequest struct {
	ID       string         `json:"id"`
	Options  engine.Options `json:"options"`
	Quality  int            `json:"quality"`
	BatchIDs []string       `json:"batchIDs"`
}

var errPreviewChanged = errors.New("任务或设置已变化，请关闭对比并刷新队列后再试")

func sourceStamp(f *os.File) string {
	if st, err := f.Stat(); err == nil {
		return strconv.FormatInt(st.ModTime().UnixNano(), 10)
	}
	return ""
}

func (q *queue) previewJob(req previewRequest) (job, error) {
	i := q.index(req.ID)
	if i < 0 || q.jobs[i].Status != "pending" || !reflect.DeepEqual(q.jobs[i].Options, req.Options.Normalized()) {
		return job{}, errPreviewChanged
	}
	j := q.jobs[i]
	if j.Options.Mode != "quality" || j.Options.Codec == "copy" || j.Options.Codec == "prores" || req.Quality < 1 || req.Quality > 5 {
		return job{}, errors.New("请在按画质模式下选择有效的画质档位")
	}
	return j, nil
}

func (j job) checkPreviewSource(f *os.File) error {
	st, err := f.Stat()
	if err != nil || !st.Mode().IsRegular() || st.Size() != j.Info.Size || (j.PreviewKey != "" && sourceStamp(f) != j.PreviewKey) {
		return errors.New("原片已改变，请重新导入后再试算")
	}
	return nil
}

func (q *queue) preview(ctx context.Context, req previewRequest, apply bool) (any, error) {
	q.mu.Lock()
	j, err := q.previewJob(req)
	if err != nil {
		q.mu.Unlock()
		return nil, err
	}
	if !apply {
		if q.previewCancel != nil || len(q.active) > 0 || slices.ContainsFunc(q.jobs, func(j job) bool { return j.Status == "queued" }) {
			q.mu.Unlock()
			return nil, errors.New("正在转码或试算，请等任务完成再试")
		}
		var cancel context.CancelFunc
		ctx, cancel = context.WithCancel(ctx)
		q.previewCancel = cancel
		defer func() {
			cancel()
			q.mu.Lock()
			q.previewCancel = nil
			// A start request cancels the preview. Let it finish unwinding
			// before launching any encoder, even if spare slots are available.
			q.signal()
			q.mu.Unlock()
		}()
	}
	q.mu.Unlock()
	f, err := q.lib.open(j.Src, false)
	if err != nil {
		return nil, err
	}
	defer f.Close()
	if err = j.checkPreviewSource(f); err != nil {
		return nil, err
	}
	if apply {
		return map[string]bool{"ok": true}, q.applyQuality(req)
	}

	opts := j.Options
	opts.Quality = req.Quality
	sample, err := q.media.PreviewFile(ctx, f, filepath.Dir(q.file), opts)
	if ctx.Err() != nil {
		return nil, errors.New("试算已取消")
	}
	if err != nil {
		return nil, err
	}
	// The source may have been replaced, or access revoked, during the sample.
	fresh, err := q.lib.open(j.Src, false)
	if err != nil {
		return nil, err
	}
	defer fresh.Close()
	if err = j.checkPreviewSource(fresh); err != nil {
		return nil, err
	}
	q.mu.Lock()
	defer q.mu.Unlock()
	if _, err = q.previewJob(req); err != nil {
		return nil, err
	}
	return sample, nil
}

// Apply to exactly the linked outputs that were shown when the user opened
// the comparison. A concurrent edit or added output invalidates that scope.
func (q *queue) applyQuality(req previewRequest) error {
	q.mu.Lock()
	defer q.mu.Unlock()
	j, err := q.previewJob(req)
	if err != nil {
		return err
	}
	ids := req.BatchIDs
	if len(ids) > 0 {
		linked := make([]string, 0, len(q.jobs))
		for _, other := range q.jobs {
			if other.Status == "pending" && !other.Independent {
				if !reflect.DeepEqual(j.Options, other.Options) {
					return errPreviewChanged
				}
				linked = append(linked, other.ID)
			}
		}
		if j.Independent || !slices.Equal(ids, linked) {
			return errPreviewChanged
		}
	} else {
		ids = []string{j.ID}
	}
	if req.Quality == j.Options.Quality {
		return nil
	}
	old := slices.Clone(q.jobs)
	for _, id := range ids {
		i := q.index(id)
		q.jobs[i].Options.Quality = req.Quality
		if len(req.BatchIDs) == 0 {
			q.jobs[i].Independent = true
		}
	}
	return q.commit(old)
}
