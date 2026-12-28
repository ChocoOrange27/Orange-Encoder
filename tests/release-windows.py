# SPDX-License-Identifier: GPL-3.0-only
"""Offline release-state regression tests. Never invoke GitHub or a signing key."""
import importlib.util
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

scripts = Path(__file__).resolve().parents[1] / "scripts"
sys.path.insert(0, str(scripts))
spec = importlib.util.spec_from_file_location("release_windows", scripts / "release-windows.py")
release = importlib.util.module_from_spec(spec)
spec.loader.exec_module(release)


class ReleaseTests(unittest.TestCase):
    def test_old_installer_is_opt_in(self):
        self.assertFalse(release.parse_args(["--publish"]).test_upgrade)
        self.assertTrue(release.parse_args(["--test-upgrade"]).test_upgrade)
        self.assertTrue(release.parse_args(["--previous", "old.exe"]).test_upgrade)

    def test_publication_checks_latest_without_redownloading(self):
        data = {"tag_name": release.TAG, "id": 17, "html_url": "test",
                "draft": False, "prerelease": False}
        latest = {"id": 17}
        endpoints = {"releases/tags/" + release.TAG: data, "releases/latest": latest,
                     "git/ref/tags/" + release.TAG: {"object": {"sha": "abc"}}}
        with patch.object(release, "api", side_effect=endpoints.__getitem__), patch.object(
                release, "check_assets") as assets, patch.object(release, "fetch_asset") as download:
            release.verify_publication("abc", latest=True)
            assets.assert_called_once_with(data)
            download.assert_not_called()
            latest["id"] = 16
            with self.assertRaises(RuntimeError):
                release.verify_publication("abc", latest=True)
            release.verify_publication("abc", latest=False)
            with self.assertRaises(RuntimeError):
                release.verify_publication("other", latest=False)

    def test_failed_portable_transfer_does_not_repeat_setup(self):
        (release.ROOT / ".work").mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(dir=release.ROOT / ".work") as tmp:
            trial = Path(tmp)
            out = trial / "original"
            out.mkdir()
            calls = []

            def fake(*cmd, **kwargs):
                if cmd[0] == "gh":
                    folder, name = Path(cmd[cmd.index("--dir")+1]), cmd[-1]
                else:
                    folder = cmd[-2]
                    name = {"setup": release.SETUP, "portable": release.ZIP}[cmd[-1]]
                calls.append(name)
                if name == release.ZIP and calls.count(name) == 1:
                    raise subprocess.CalledProcessError(1, cmd)
                (folder / name).write_bytes((out / name).read_bytes())

            with patch.object(release, "OUT", out), patch.object(release, "run", fake), patch.object(release.time, "sleep"):
                for name in release.FILES + [release.SUMS]:
                    (out / name).write_bytes(name.encode())
                    release.fetch_asset("client", name, trial)
                    self.assertEqual((trial / name).read_bytes(), name.encode())
            self.assertEqual(calls, [release.SETUP, release.ZIP, *release.FILES[1:], release.SUMS])

    def test_create_uses_response_even_when_list_is_stale(self):
        draft = {"id": 30, "tag_name": release.TAG, "draft": True}
        with patch.object(release, "current") as lookup, patch.object(
                subprocess, "check_output", return_value=json.dumps(draft).encode()) as post:
            self.assertEqual(release.create_draft("abc", "中文发布说明"), draft)
            lookup.assert_not_called()
            data = json.loads(post.call_args.kwargs["input"])
            self.assertTrue(data["draft"])
            self.assertFalse(data["prerelease"])
            self.assertEqual(data["target_commitish"], "abc")
            self.assertEqual(data["body"], "中文发布说明")

    def test_timeout_reconciles_without_second_post(self):
        draft = {"id": 31, "tag_name": release.TAG, "draft": True}
        with patch.object(release, "current", side_effect=[None, draft]), patch.object(
                release.time, "sleep"), patch.object(subprocess, "check_output",
                                                     side_effect=subprocess.TimeoutExpired("gh", 90)) as post:
            self.assertEqual(release.create_draft("abc", "notes"), draft)
            post.assert_called_once()

    def test_release_guards(self):
        with patch.object(release, "api", return_value=[{"ref": "refs/tags/" + release.TAG + "0"}]):
            release.require_free_tag()
        with patch.object(release, "api", return_value=[{"ref": "refs/tags/" + release.TAG}]):
            with self.assertRaises(RuntimeError):
                release.require_free_tag()
        asset = {"id": 12, "name": release.SETUP, "size": 0, "state": "starter"}
        draft = {"draft": True, "tag_name": release.TAG, "target_commitish": "abc", "assets": [asset]}
        with patch.object(release, "run") as command:
            with self.assertRaises(RuntimeError):
                release.clear_incomplete(dict(draft, draft=False), "abc", release.SETUP)
            with self.assertRaises(RuntimeError):
                release.clear_incomplete(draft, "other", release.SETUP)
            release.clear_incomplete(draft, "abc", release.ZIP)
            asset.update(state="uploaded", size=123)
            release.clear_incomplete(draft, "abc", release.SETUP)
            command.assert_not_called()


if __name__ == "__main__":
    unittest.main()
