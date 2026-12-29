// SPDX-License-Identifier: GPL-3.0-only
import test from 'node:test';
import assert from 'node:assert/strict';
import { queueEstimates, renderEstimates } from '../web/size-panel.js';
import { applySamples } from '../web/estimate.js';

const info = {size: 5940000000, duration: 651, width: 3840, height: 2016, codec: 'hevc',
  depth: 10, fps: 24, audio: [{index: 1, channels: 2, codec: 'aac'}], subtitles: []};
const options = {format: 'mp4', codec: 'h264', device: 'cpu', mode: 'quality', quality: 3,
  audio: 'auto', audioKbps: 160, audioTracks: [], subtitles: [], height: 0, fps: 0, speed: 'balanced'};
const make = (id, changes) => ({id, src: '/素材/示例风景片_4K.mp4', status: 'pending', info, options, ...changes});

test('sum linked outputs only, count a shared input once and retain individual row estimates', () => {
  const jobs = [make('one'), make('two', {options: {...options, quality: 4}}),
    make('single', {independent: true}), make('complete', {status: 'done'}), make('live', {status: 'running'})];
  const {rows, count, total} = queueEstimates(jobs, '', true);
  assert.equal(rows.size, 3);
  assert.equal(count, 2);
  assert.equal(total.original, info.size);
  for (const key of ['expected','low','high']) assert.equal(total[key], rows.get('one')[key] + rows.get('two')[key]);
  assert.ok(rows.get('two').expected > rows.get('one').expected);
  const other = make('other', {src: '/另一个文件夹/示例风景片_4K.mp4'});
  assert.equal(queueEstimates([...jobs, other]).total.original, 2 * info.size);
});

test('live edits affect only the current scope, including a selected linked version', () => {
  const jobs = [make('one'), make('two'), make('single', {independent: true})];
  const base = queueEstimates(jobs).rows.get('one').expected;
  const draft = {quality: 1};
  for (const id of ['one', 'single']) {
    const {rows, total, count} = queueEstimates(jobs, id, true, draft);
    assert.equal(count, 1);
    assert.equal(total.expected, rows.get(id).expected);
    assert.ok(total.expected < base);
    assert.equal(rows.get('two').expected, base);
  }
  const batch = queueEstimates(jobs, '', true, draft);
  assert.ok(batch.rows.get('two').expected < base);
  assert.equal(batch.rows.get('single').expected, base);
  assert.equal(options.quality, 3);
});

test('missing estimates never produce a partial or stale total', () => {
  const single = make('single', {independent: true});
  const broken = make('broken', {info: {...info, duration: 0}});
  assert.equal(queueEstimates([single]).total, null);
  assert.equal(queueEstimates([make('one'), broken]).total, null);
  assert.equal(queueEstimates([make('one'), single], '', false, null).total, null);
  assert.ok(queueEstimates([single, broken], 'single').total.expected > 0);
  assert.equal(queueEstimates([make('one', {status: 'failed'})]).rows.size, 0);
});

test('auto without a detected render node uses the CPU estimate', () => {
  const jobs = [make('auto', {options: {...options, device: 'auto'}})];
  const cpu = queueEstimates([make('one')]).total.expected;
  assert.equal(queueEstimates(jobs, '', false).total.expected, cpu);
  assert.ok(queueEstimates(jobs, '', true).total.expected > cpu);
});

const samples = [{quality: 3, videoRate: 4000000, encoder: 'libx264'}];
test('Only matching source versions and video settings share anchors, including live edits', () => {
  const job = make('a', {previewKey: 'first'});
  applySamples(job, samples);
  const jobs = [job, {...job, id: 'second', options: {...options, quality: 1, audio: 'mute'}},
    {...job, id: 'otherPath', src: '/different.mp4'},
    {...job, id: 'replaced', previewKey: 'second'},
    {...job, id: 'resized', info: {...info, size: info.size + 1}},
    {...job, id: 'longer', info: {...info, duration: info.duration + 1}},
    ...[{device: 'vaapi'}, {speed: 'fast'}, {fps: 25}, {height: 1080}, {codec: 'hevc'},
      {mode: 'bitrate', bitrate: 1000}, {mode: 'size', targetMB: 100}]
      .map(change => ({...job, id: Object.keys(change)[0] + JSON.stringify(change), options: {...options, ...change}}))];
  const batch = queueEstimates(jobs);
  assert.equal(batch.sampled, 2);
  assert.ok(batch.rows.get('a').exact);
  assert.ok(batch.rows.get('second').sampled && !batch.rows.get('second').exact);
  const live = queueEstimates(jobs, 'a', false, {quality: 5});
  assert.equal(live.sampled, 1);
  assert.ok(live.total.expected > batch.rows.get('a').expected);
  assert.equal(queueEstimates([jobs[1]]).sampled, 1);
  queueEstimates([]);
  assert.equal(queueEstimates([job]).sampled, 0);
});

test('Applied samples are marked per row and for the current scope, with no stale status after removal', t => {
  const first = make('a'), other = make('b', {src: '/another.mkv'});
  const box = {dataset: {}};
  const row = {closest: () => ({dataset: {id: first.id}})};
  const old = globalThis.document;
  t.after(() => {
    if (old === undefined) delete globalThis.document;
    else globalThis.document = old;
  });
  globalThis.document = {
    querySelector: () => null, querySelectorAll: () => [row], getElementById: () => box
  };
  applySamples(first, samples);
  renderEstimates([first, other], '', true);
  assert.match(box.innerHTML, /部分试算/);
  assert.match(row.title, /已试算当前画质/);
  renderEstimates([first, other], 'a', true);
  assert.match(box.innerHTML, /已试算/);
  renderEstimates([other], '', true);
  renderEstimates([first], '', true);
  assert.doesNotMatch(box.innerHTML + row.textContent + row.title, /试算/);
});
