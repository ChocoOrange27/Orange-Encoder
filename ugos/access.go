// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"errors"
	"io"
	"os"
	"path/filepath"
	"regexp"
	"strings"
)

type accessFolder struct {
	grant
	Origin   string `json:"origin"`
	Location string `json:"location"`
	Issue    string `json:"issue,omitempty"`
}

type accessReport struct {
	Source  string         `json:"source"`
	Roots   []grant        `json:"roots"`
	Folders []accessFolder `json:"folders"`
}

var volumeName = regexp.MustCompile(`(?i)^volume([0-9]+)$`)

func (m mount) scope() string {
	if m.virtual == localRoot {
		return "应用空间"
	}
	parts := strings.Split(strings.Trim(filepath.ToSlash(m.nas), "/"), "/")
	volume := ""
	if found := volumeName.FindStringSubmatch(parts[0]); len(found) == 2 {
		volume = "存储空间 " + found[1]
		parts = parts[1:]
	}
	if len(parts) > 0 {
		switch strings.ToLower(parts[0]) {
		case "home", "homes", "@home", "@homes":
			if volume != "" {
				return "个人文件夹 · " + volume
			}
			return "个人文件夹"
		}
	}
	if volume != "" {
		return volume
	}
	if m.origin == "外接存储" {
		return m.origin
	}
	return "NAS 目录"
}

// Probe an authorized directory only on explicit request. Opening a folder
// and reading one entry distinguishes an empty directory from a denied one.
func checkFolder(m mount) (bool, string) {
	if m.dir == "" {
		return false, "系统未提供有效的应用映射。请重新选择此目录，保存并重启应用。"
	}
	f, err := os.OpenFile(m.dir, os.O_RDONLY|nonblock, 0)
	if err == nil {
		defer f.Close()
		st, e := f.Stat()
		if e != nil || !st.IsDir() {
			return false, "此映射不是可浏览的目录。请检查挂载位置。"
		}
		_, err = f.ReadDir(1)
		if err == nil || errors.Is(err, io.EOF) {
			return !m.ro && dirWritable(f), ""
		}
	}
	switch {
	case os.IsNotExist(err):
		return false, "目录映射不存在。请检查存储空间是否已挂载，保存配置后重启应用。"
	case os.IsPermission(err):
		return false, "系统拒绝读取。请检查原文件夹权限以及应用的目录授权。"
	default:
		return false, "无法读取此目录。请确认原文件夹仍可用，或直接授权具体子目录。"
	}
}

func (l library) access(inspect bool) accessReport {
	mounts, source := l.catalog(inspect)
	result := accessReport{Source: source, Roots: []grant{}, Folders: []accessFolder{}}
	count := map[string]int{}
	for _, m := range mounts {
		count[m.name+"\x00"+m.scope()]++
	}
	for _, m := range mounts {
		g := grant{Name: m.name, Path: m.virtual, Local: m.virtual == localRoot, Scope: m.scope()}
		if count[m.name+"\x00"+g.Scope] > 1 && !g.Local && m.dir != "" {
			if rel, err := filepath.Rel(l.shared, m.dir); err == nil {
				g.Name += " · " + filepath.ToSlash(rel)
			}
		}
		if inspect {
			writable, issue := checkFolder(m)
			g.Writable = writable
			result.Folders = append(result.Folders, accessFolder{grant: g, Origin: m.origin, Location: m.nas, Issue: issue})
			if issue != "" {
				continue
			}
		} else {
			if m.dir == "" {
				continue
			}
			if st, err := os.Stat(m.dir); err != nil || !st.IsDir() {
				continue
			}
			g.Writable = !m.ro && canWrite(m.dir)
		}
		result.Roots = append(result.Roots, g)
	}
	return result
}
