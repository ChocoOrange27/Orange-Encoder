#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Run with pack-vm.py --test. All writes stay in this disposable guest.
set -euo pipefail
export UGAPP_INSTALL_DIR=/project/rootfs_amd64
export UGAPP_DATA_DIR=/tmp/orange-data
export UGAPP_SHARED_DIR=/tmp/orange-shared
export PATH="$UGAPP_INSTALL_DIR/bin:$PATH"
export BUILD="$(basename /project/rootfs_common/www/v*)"
mkdir "$UGAPP_DATA_DIR" "$UGAPP_SHARED_DIR" /tmp/no-grants /tmp/movies /tmp/export
ln -s /tmp/movies "$UGAPP_SHARED_DIR/Movies"
ln -s /tmp/export "$UGAPP_SHARED_DIR/Export"
chown app "$UGAPP_DATA_DIR" /tmp/movies /tmp/export
su -s /bin/bash app <<'TEST'
set -euo pipefail
test "$EUID" -ne 0
cd "$UGAPP_DATA_DIR"
mkdir /tmp/movies/Locked /tmp/export/Writable
ffmpeg -v error -f lavfi -i testsrc2=size=160x96:rate=8 -t 1 -c:v libx264 /tmp/movies/Locked/source.mp4
sha256sum /tmp/movies/Locked/source.mp4 > source.sha256
# The two grants deliberately have opposite permissions to their children.
chmod 0555 /tmp/movies/Locked /tmp/export
[[ -w /tmp/movies && ! -w /tmp/movies/Locked ]]
[[ ! -w /tmp/export && -w /tmp/export/Writable ]]
# Some UGOS builds export this setting. Incompatible Go runtimes abort
# before main, so launch the actual binary rather than a Go test handler.
start_service() {
  unset APP_HTTP_PORT UGAPP_PORT_HTTP
  export "$1=$2"
  port=$2
  base="http://127.0.0.1:$port/api"
  GODEBUG="$3" "$UGAPP_INSTALL_DIR/bin/orange-encoder" &
  pid=$!
  trap 'kill -TERM "$pid" 2>/dev/null || true' EXIT
  for ((i=0;i<15;i++)); do
    kill -0 "$pid" || { wait "$pid"; exit 1; }
    if wget -qO- "$base/healthz" 2>/dev/null | grep -Fx 'ok'; then return 0; fi
    sleep 1
  done
  echo "Service did not become ready on $1=$2" >&2
  exit 1
}
stop_service() {
  kill -TERM "$pid"
  wait "$pid"
  trap - EXIT
}
api() {
  local url="$1"
  shift
  wget -qO- --header="X-Orange: 1" --header="Ugreen-User-ID: 1" --header="Ugreen-User-Type: admin" --header="Content-Type: application/json" "$@" "$base/$url"
}
expect_flag() {
  local result
  result=$(api "$1")
  if ! grep -Fq "\"$2\":$3" <<<"$result"; then
    echo "Expected $2=$3 from $1, got $result" >&2
    exit 1
  fi
}
# BusyBox wget 1.35 uses strlen for --post-file, truncating MP4 data at
# the first NUL. Stream the bytes to the guest's loopback socket instead.
post_chunk() (
  local file=$1 offset=$2 session=${3:-} expected=${4:-200} status line
  exec 3<>"/dev/tcp/127.0.0.1/$port"
  {
    printf 'POST /api/upload?name=clip.mp4&size=%s&offset=%s&id=%s HTTP/1.0\r\n' "$size" "$offset" "$session"
    printf 'Host: 127.0.0.1:%s\r\nX-Orange: 1\r\nUgreen-User-ID: 1\r\nUgreen-User-Type: admin\r\n' "$port"
    printf 'Content-Type: application/octet-stream\r\nContent-Length: %s\r\n\r\n' "$(stat -c %s "$file")"
    cat "$file"
  } >&3
  IFS= read -r -t 10 status <&3
  if [[ $status != *" $expected "* ]]; then
    echo "Unexpected upload response at offset $offset: $status" >&2
    exit 1
  fi
  while IFS= read -r -t 10 line <&3 && [[ $line != $'\r' ]]; do :; done
  cat <&3
)
expect_denied() {
  if api "$@" >/dev/null 2>denied.log; then
    echo "Unexpected access to $1" >&2
    exit 1
  fi
  grep -F '400 Bad Request' denied.log
}

# An installation with no NAS grants must still support local media.
UGAPP_SHARED_DIR=/tmp/no-grants start_service APP_HTTP_PORT 31739 tlskyber=0
api state | grep -F '"path":"/@Orange"' | grep -F '"local":true'
expect_denied 'list?path=/Movies'
expect_flag 'list?path=/@Orange' writable true
src=/tmp/movies/Locked/source.mp4
size=$(stat -c %s "$src")
test "$size" -gt 1024
dd if="$src" of=first.chunk bs=1024 count=1 2>/dev/null
dd if="$src" of=last.chunk bs=1024 skip=1 2>/dev/null
first=$(post_chunk first.chunk 0)
session=$(sed -n 's/.*"id":"\([0-9a-f]*\)".*/\1/p' <<<"$first")
[[ -n $session && $first == *'"offset":1024'* && $first != *'"path":'* ]]
api 'list?path=/@Orange' | grep -F '"entries":[]'
# Reject an out-of-order chunk without invalidating the real session.
post_chunk last.chunk 1 "$session" 400 | grep -F '"error":'
last=$(post_chunk last.chunk 1024 "$session")
[[ $last == *"\"id\":\"$session\""* && $last == *"\"offset\":$size"* && $last == *'"path":"/@Orange/clip.mp4"'* ]]
api 'list?path=/@Orange' | grep -F '"path":"/@Orange/clip.mp4"' | grep -F "\"size\":$size"
api 'download?path=/@Orange/clip.mp4' > downloaded.mp4
cmp "$src" downloaded.mp4
expect_denied 'download?path=/@Orange/../queue.json'
api add --post-data='{"paths":["/@Orange/clip.mp4"],"dest":"","options":{}}' | grep -F '"errors":[]'
expect_flag state outputWritable true
job=$(api state | sed -n 's/.*"id":"\([0-9a-f]*\)".*/\1/p')
test -n "$job"
expect_denied remove-local --post-data='{"path":"/@Orange/clip.mp4"}'
api action --post-data="{\"action\":\"remove\",\"id\":\"$job\"}"
api remove-local --post-data='{"path":"/@Orange/clip.mp4"}' | grep -F '"ok":true'
api 'list?path=/@Orange' | grep -F '"entries":[]'
expect_denied 'download?path=/@Orange/clip.mp4'
stop_service

start_service APP_HTTP_PORT 31741 tlskyber=0
if wget -qO- "$base/state"; then exit 1; fi
api state | grep -F "\"version\":\"${BUILD#v}\""
expect_flag 'list?path=/Movies' writable true
expect_flag 'list?path=/Movies/Locked' writable false
expect_flag 'list?path=/Export' writable false
expect_flag 'list?path=/Export/Writable' writable true
api 'list?path=/Movies/Locked' | grep -F '/Movies/Locked/source.mp4'
# A drop can carry the NAS path, the application mapping, or its picker path.
# Deduplicate these aliases without admitting an arbitrary path or a sibling.
api resolve --post-data='{"paths":["/tmp/movies/Locked/source.mp4","/tmp/orange-shared/Movies/Locked/source.mp4","/Movies/Locked/source.mp4"]}' \
  | grep -F '"paths":["/Movies/Locked/source.mp4"]' | grep -F '"errors":[]'
api resolve --post-data='{"paths":["/tmp/movies-old/Locked/source.mp4","/Movies/../Locked/source.mp4"]}' \
  | grep -F '"paths":[]' | grep -F '"errors":["'
expect_denied remove-local --post-data='{"path":"/Movies/Locked/source.mp4"}'
api add --post-data='{"paths":["/Movies/Locked/source.mp4"],"dest":"","options":{}}' | grep -F '"errors":[]'
# With no destination the job uses the source's parent. Then change the
# destination and verify its actual permissions, even after a live change.
expect_flag state outputWritable false
id=$(api state | sed -n 's/.*"id":"\([0-9a-f]*\)".*/\1/p')
test -n "$id"
api edit --post-data="{\"ids\":[\"$id\"],\"dest\":\"/Export/Writable\"}"
expect_flag state outputWritable true
chmod 0555 /tmp/export/Writable
expect_flag state outputWritable false
if api action --post-data='{"action":"start"}'; then
  echo 'Start accepted a read-only destination' >&2
  exit 1
fi
api state | grep -F '"status":"pending"'
chmod 0755 /tmp/export/Writable
expect_flag state outputWritable true
api action --post-data='{"action":"start"}'
for ((i=0;i<120;i++)); do
  state=$(api state)
  if [[ $state == *'"status":"done"'* || $state == *'"status":"failed"'* ]]; then break; fi
  sleep 1
done
grep -F '"status":"done"' <<<"$state" || { echo "$state" >&2; exit 1; }
output='/tmp/export/Writable/source - H.264.mp4'
test -s "$output"
ffprobe -v error -show_entries stream=codec_name "$output" | grep h264
sha256sum -c source.sha256
stop_service
test -s queue.json
# A new allocation with only the standard variable and no firmware setting
# must recover the same completed job, without reopening the old port.
previous=$base
start_service UGAPP_PORT_HTTP 32183 ''
if wget -qO- "$previous/healthz"; then exit 1; fi
api state | grep -F "\"id\":\"$id\"" | grep -F '"status":"done"'
expect_flag state outputWritable true

# File Manager may rewrite the basename and omit the original parent.
# Only a unique, size-matched video inside a grant can be selected here.
alias_name=abcd0123456789ef_source.mp4
resolve_opened() {
  api resolve --post-data="{\"files\":[{\"path\":\"$1\",\"name\":\"source.mp4\",\"size\":$2}]}"
}
resolve_opened "/temporary/$alias_name" "$size" \
  | grep -F '"paths":["/Movies/Locked/source.mp4"]' | grep -F '"errors":[]'
resolve_opened "/temporary/$alias_name" "$((size+1))" \
  | grep -F '"paths":[]' | grep -F '"errors":["'
api "thumb?id=$id" > original.jpg
ffprobe -v error -show_entries stream=codec_name original.jpg | grep mjpeg
api action --post-data='{"action":"clear"}'
stop_service

# A single file link gives no permission to browse its parent or write
# next to the input. Start with no directory grants and no configured output.
single=/tmp/orange-single
mkdir "$single"
ln -s "$src" "$single/$alias_name"
UGAPP_SHARED_DIR="$single" start_service APP_HTTP_PORT 32189 tlskyber=0
expect_denied 'list?path=/Movies'
result=$(resolve_opened "$single/$alias_name" "$size")
grep -F '"errors":[]' <<<"$result"
opened=$(sed -n 's|.*"paths":\["\(/@Opened/[A-Za-z0-9_-]\+/source\.mp4\)"\].*|\1|p' <<<"$result")
test -n "$opened"
expect_denied "list?path=${opened%/*}"
api add --post-data="{\"paths\":[\"$opened\"],\"dest\":\"\",\"options\":{}}" | grep -F '"errors":[]'
state=$(api state)
grep -F "\"src\":\"$opened\"" <<<"$state" | grep -F '"dest":"/@Orange"' | grep -F '"status":"pending"'
opened_id=$(sed -n 's/.*"id":"\([0-9a-f]*\)".*/\1/p' <<<"$state")
test -n "$opened_id"
api "thumb?id=$opened_id" > opened.jpg
cmp original.jpg opened.jpg
api action --post-data='{"action":"start"}'
for ((i=0;i<120;i++)); do
  state=$(api state)
  if [[ $state == *'"status":"done"'* || $state == *'"status":"failed"'* ]]; then break; fi
  sleep 1
done
grep -F "\"id\":\"$opened_id\"" <<<"$state" | grep -F '"status":"done"' | grep -F '"output":"/@Orange/source - H.264.mp4"'
output="$UGAPP_DATA_DIR/media/source - H.264.mp4"
test -s "$output"
ffprobe -v error -show_entries stream=codec_name "$output" | grep h264
sha256sum -c source.sha256
stop_service
TEST
