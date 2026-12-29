// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"context"
	"os"
	"path/filepath"
	"runtime"
	"slices"
	"strings"
	"testing"
	"time"
)

func lookupFixture(t *testing.T, root, name, contents string) {
	t.Helper()
	filename := filepath.Join(root, name)
	if err := os.MkdirAll(filepath.Dir(filename), 0700); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(filename, []byte(contents), 0600); err != nil {
		t.Fatal(err)
	}
}

func TestLookupExactAndAmbiguous(t *testing.T) {
	l := sandbox(t).lib
	const file = "示例风景片_4K.mp4"
	lookupFixture(t, l.shared, "短片/成片/"+file, "one")
	lookupFixture(t, l.shared, "电影/A/B/"+file, "second")
	lookupFixture(t, l.shared, "电影/1234567890abcdef_"+file, "alias")
	lookupFixture(t, l.shared, "电影/x.MP4", "another")
	lookupFixture(t, l.shared, "电影/x.txt", "ignore")
	lookupFixture(t, l.local, file, "local")
	for _, folder := range []string{".hidden", "@system", "#recycle"} {
		lookupFixture(t, l.shared, "短片/"+folder+"/"+file, "hidden")
	}
	got, incomplete := l.lookupVideos(t.Context(), []string{file, file, "x.MP4", "x.mp4", "x.txt", "../" + file, ".hidden.mp4", "/电影/" + file, "短片\\" + file})
	want := []videoMatch{{Path: "/电影/A/B/" + file, Size: 6}, {Path: "/短片/成片/" + file, Size: 3}}
	if incomplete || !slices.Equal(got[file], want) || !slices.Equal(got["x.MP4"], []videoMatch{{Path: "/电影/x.MP4", Size: 7}}) {
		t.Fatal(got, incomplete)
	}
	for name, items := range got {
		if name != file && name != "x.MP4" && len(items) != 0 {
			t.Fatalf("unexpected match %q: %v", name, items)
		}
	}
}

func TestLookupOnlyAuthorizedNestedRoot(t *testing.T) {
	l := sandbox(t).lib
	lookupFixture(t, l.shared, "短片/成片/file.mp4", "ok")
	lookupFixture(t, l.shared, "短片/sibling/file.mp4", "no")
	lookupFixture(t, l.shared, "no-grant/file.mp4", "no")
	grant := shareInfo{Path: filepath.Join(l.shared, "短片", "成片"), NAS: "/volume1/private/path", Permission: "ro"}
	l.grants = &grantCache{expires: time.Now().Add(time.Minute), entries: []shareInfo{grant, grant, {Path: filepath.Dir(l.shared), Permission: "rw"}}}
	got, incomplete := l.lookupVideos(t.Context(), []string{"file.mp4"})
	if incomplete || len(got["file.mp4"]) != 1 {
		t.Fatal(got, incomplete)
	}
	m := got["file.mp4"][0]
	if m.Size != 2 || !strings.HasPrefix(m.Path, "/@grant-") || strings.Contains(m.Path, l.shared) || strings.Contains(m.Path, grant.NAS) {
		t.Fatal(m)
	}
	l.grants = &grantCache{expires: time.Now().Add(time.Minute), entries: []shareInfo{}}
	if got, incomplete := l.lookupVideos(t.Context(), []string{"file.mp4"}); incomplete || len(got["file.mp4"]) != 0 {
		t.Fatal(got, incomplete)
	}
}

func TestLookupLinks(t *testing.T) {
	if runtime.GOOS != "linux" {
		t.Skip("UGOS grant links require Linux")
	}
	l := sandbox(t).lib
	outside, authorized := t.TempDir(), t.TempDir()
	lookupFixture(t, outside, "outside.mp4", "outside")
	lookupFixture(t, l.local, "outside.mp4", "local")
	lookupFixture(t, authorized, "inside.mp4", "inside")
	for link, target := range map[string]string{
		"授权": authorized, "重复应用空间": l.local,
		"短片/越界": outside, "短片/alias.mp4": filepath.Join(outside, "outside.mp4"),
		"短片/loop": ".", "短片/越界2": "../授权",
	} {
		if err := os.Symlink(target, filepath.Join(l.shared, link)); err != nil {
			t.Fatal(err)
		}
	}
	got, incomplete := l.lookupVideos(t.Context(), []string{"outside.mp4", "alias.mp4", "inside.mp4"})
	if incomplete || len(got["outside.mp4"])+len(got["alias.mp4"]) != 0 || !slices.Equal(got["inside.mp4"], []videoMatch{{Path: "/授权/inside.mp4", Size: 6}}) {
		t.Fatal(got, incomplete)
	}
}

func TestLookupIncomplete(t *testing.T) {
	l := sandbox(t).lib
	lookupFixture(t, l.shared, "短片/first.mp4", "one")
	lookupFixture(t, l.shared, "短片/成片/first.mp4", "two")
	for _, limits := range []lookupLimits{{dirs: 1, entries: 10, matches: 10}, {dirs: 10, entries: 1, matches: 10}, {dirs: 10, entries: 10, matches: 1}} {
		got, incomplete := l.lookupBounded(t.Context(), []string{"first.mp4"}, limits)
		if !incomplete || len(got["first.mp4"]) > 1 {
			t.Fatal(limits, got, incomplete)
		}
	}
	ctx, cancel := context.WithCancel(t.Context())
	cancel()
	if got, incomplete := l.lookupVideos(ctx, []string{"first.mp4"}); !incomplete || len(got) != 0 {
		t.Fatal(got, incomplete)
	}
	if _, incomplete := l.lookupVideos(t.Context(), make([]string, 2*maxJobs+1)); !incomplete {
		t.Fatal("missing input bound")
	}
	l.grants = &grantCache{expires: time.Now().Add(time.Minute), entries: []shareInfo{{Mapping: "missing"}}}
	if _, incomplete := l.lookupVideos(t.Context(), []string{"first.mp4"}); !incomplete {
		t.Fatal("lost grant silently ignored")
	}
}
