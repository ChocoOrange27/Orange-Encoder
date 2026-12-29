// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"context"
	"errors"
	"fmt"
	"path"
	"path/filepath"
	"strings"
	"unicode/utf8"
)

type incomingVideo struct {
	Path string `json:"path"`
	Name string `json:"name"`
	Size int64  `json:"size"`
}

type importChoice struct {
	Name    string       `json:"name"`
	Matches []videoMatch `json:"matches"`
	Partial bool         `json:"partial"`
}
type importResult struct {
	Paths   []string       `json:"paths"`
	Errors  []string       `json:"errors"`
	Choices []importChoice `json:"choices,omitempty"`
	Trace   []string       `json:"trace,omitempty"`
}

// Translate only component-aligned aliases of system grants. Neither a
// purported NAS path nor an untrusted filename is opened directly.
func resolveAlias(raw string, mounts []mount) string {
	best, v := 0, ""
	for _, m := range mounts {
		for _, prefix := range []string{m.virtual, filepath.ToSlash(m.dir), filepath.ToSlash(m.nas), filepath.ToSlash(m.alias), m.mappedAlias} {
			prefix = strings.TrimRight(prefix, "/")
			if len(prefix) <= best || !strings.HasPrefix(prefix, "/") || !strings.HasPrefix(raw, prefix+"/") {
				continue
			}
			best = len(prefix)
			v = m.virtual + raw[best:]
		}
	}
	return v
}

func (l library) resolveDrop(ctx context.Context, paths []string, files []incomingVideo, debug bool) (importResult, error) {
	out := importResult{Paths: []string{}, Errors: []string{}}
	if len(files)+len(paths) == 0 || len(files)+len(paths) > maxJobs {
		return out, errors.New("请拖入 1 至 200 个视频")
	}
	// Older clients supply strict absolute paths, without name-based matching.
	for _, v := range paths {
		files = append(files, incomingVideo{Path: v})
	}
	// Reserve one entry per input: deferred lookups must not reorder the trace.
	// Include only fixed labels, ordinals and counts, never client data or OS errors.
	if debug {
		out.Trace = make([]string, len(files))
		for i := range files {
			out.Trace[i] = fmt.Sprintf("#%d", i+1)
		}
	}
	note := func(i int, msg string) {
		if debug {
			out.Trace[i] += " · " + msg
		}
	}
	mounts := l.mounts()
	seen := map[string]bool{}
	accept := func(i int, v string) {
		if seen[v] {
			note(i, "已去重")
		} else {
			out.Paths = append(out.Paths, v)
			seen[v] = true
		}
	}
	tryFile := func(i int, v string, size int64, method string) bool {
		if v == "" {
			return false
		}
		f, err := l.open(v, false)
		if err != nil {
			note(i, method+"不可读")
			return false
		}
		defer f.Close()
		st, err := f.Stat()
		if err != nil {
			note(i, method+"无法获取大小")
			return false
		}
		if size != 0 && size != st.Size() {
			note(i, method+"大小不符")
			return false
		}
		note(i, method+"命中")
		accept(i, v)
		return true
	}
	type pendingLookup struct {
		incomingVideo
		index int
	}
	var missing []pendingLookup
	var names []string
	failed := func(name string) {
		out.Errors = append(out.Errors, name+" · 未找到可读取的原片。请把视频所在的文件夹加入「更多素材目录」，保存后重启应用。")
	}
	for i, item := range files {
		if err := ctx.Err(); err != nil {
			return out, err
		}
		raw := item.Path
		legacy := i >= len(files)-len(paths)
		if raw != "" && !legacy && !strings.HasPrefix(raw, "/") {
			raw = "/" + raw
		}
		if item.Size < 0 || len(raw) > 4096 || !utf8.ValidString(raw) || strings.ContainsAny(raw, "\\\x00\r\n") || raw != "" && (!strings.HasPrefix(raw, "/") || path.Clean(raw) != raw) {
			note(i, "路径或大小无效")
			out.Errors = append(out.Errors, "文件路径无效，请从绿联文件管理重新选择视频。")
			continue
		}
		filename := path.Base(raw)
		if raw == "" {
			filename = item.Name
		}
		if !transferName(filename) && !(len(filename) > 255 && originalName(filename) != filename) {
			note(i, "文件名或格式无效")
			out.Errors = append(out.Errors, "未收到有效的视频文件名，请从「选择视频」中选择原片。")
			continue
		}
		if raw != "" {
			v := resolveAlias(raw, mounts)
			if tryFile(i, v, item.Size, "原授权路径") {
				continue
			}
			if v = l.mappedSource(raw); tryFile(i, v, item.Size, "单文件映射") {
				continue
			}
		}
		original := originalName(filename)
		// A bare filename or a system-rewritten path may have lost its parent.
		// Never silently substitute a same-named file for an ungranted NAS path.
		if legacy {
			note(i, "原路径未命中，旧版请求不检索")
			failed(original)
			continue
		}
		// Some clients report only the alias or a different container-side
		// parent. Check the exact single-file name in shared before searching
		// for the original. Never open the supplied parent.
		if filename != original {
			note(i, "尝试去除系统前缀")
			v := l.mappedSource("/shared/" + filename)
			if tryFile(i, v, item.Size, "单文件别名映射") {
				continue
			}
		}
		if item.Name != "" && item.Name != filename && item.Name != original && transferName(item.Name) {
			note(i, "文件名与路径不一致")
			out.Errors = append(out.Errors, "文件名和传入路径不一致，请在「选择视频」中确认原片。")
			continue
		}
		if raw != "" && filename != original {
			// Rewritten basename, but its original parent is already known.
			v := resolveAlias(path.Join(path.Dir(raw), original), mounts)
			if tryFile(i, v, item.Size, "原目录还原名称") {
				continue
			}
		}
		item.Path = raw
		item.Name = original
		missing = append(missing, pendingLookup{item, i})
		names = append(names, original)
	}
	if len(missing) == 0 {
		return out, nil
	}
	candidates, partial := l.lookupVideos(ctx, names)
	if err := ctx.Err(); err != nil {
		return out, err
	}
	total := 0
	for n, item := range missing {
		matches := []videoMatch{}
		for _, m := range candidates[item.Name] {
			if item.Size == 0 || item.Size == m.Size {
				matches = append(matches, m)
			}
		}
		if debug {
			how := "按名称检索"
			if item.Size > 0 {
				how = "按名称和大小检索"
			}
			note(item.index, fmt.Sprintf("%s，命中 %d 项", how, len(matches)))
			if count := len(candidates[item.Name]) - len(matches); count > 0 {
				note(item.index, fmt.Sprintf("%d 项大小不符", count))
			}
			if partial {
				note(item.index, "检索未完成")
			}
		}
		if len(matches) == 0 {
			if partial {
				out.Errors = append(out.Errors, item.Name+" · 部分目录未查完，请在「选择视频」中直接打开素材所在目录。")
			} else {
				failed(item.Name)
			}
			continue
		}
		renamed := item.Path != "" && originalName(path.Base(item.Path)) != path.Base(item.Path)
		if len(matches) == 1 && !partial && item.Size > 0 && (renamed || item.Path == "") {
			note(item.index, "唯一匹配，已选中")
			accept(item.index, matches[0].Path)
			continue
		}
		if total+len(matches) > 512 {
			for _, rest := range missing[n:] {
				note(rest.index, "候选总数超限，停止处理")
			}
			out.Errors = append(out.Errors, "同名结果过多，请从「选择视频」中选择具体文件。")
			break
		}
		note(item.index, "等待确认")
		total += len(matches)
		out.Choices = append(out.Choices, importChoice{Name: item.Name, Matches: matches, Partial: partial})
	}
	return out, nil
}
