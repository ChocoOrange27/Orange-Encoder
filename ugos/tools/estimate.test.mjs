// SPDX-License-Identifier: GPL-3.0-only
import test from 'node:test';
import assert from 'node:assert/strict';
import {estimateSize, estimateLabel, estimateChange, estimateJob, previewEstimate, applySamples} from '../web/estimate.js';

const clip = {
  size: 67000000, duration: 100, width: 1920, height: 1080, fps: 30,
  codec: 'h264', depth: 8, videoBitRate: 5200000,
  audio: [{index: 1, codec: 'aac', channels: 2, bitRate: 160000}]
};
const close = (a, b) => assert.ok(Math.abs(a - b) < 1e-6, a + ' != ' + b);

test('A manual preview is isolated until applied and an exact anchor uses the desktop 30% range', () => {
  const job = {src: '/video.mp4', info: clip, options: {device: 'cpu', quality: 3}};
  const part = previewEstimate(job, 3, 1000000);
  const video = 12500000, fixed = 2001024;
  close(part.expected, (video + fixed) * 1.01);
  close(part.low, (video * .70 + fixed * .92) * 1.01);
  close(part.high, (video * 1.30 + fixed * 1.08) * 1.01);
  assert.deepEqual(estimateJob(job, job.options), estimateSize(clip));
  assert.equal(applySamples(job, [{quality: 3, videoRate: 1000000, encoder: 'libx264'}]), 1);
  const applied = estimateJob(job, job.options);
  assert.ok(applied.sampled && applied.exact);
  for (const key of ['expected', 'low', 'high']) close(applied[key], part[key]);
  const muted = estimateJob(job, {...job.options, audio: 'mute'});
  close(muted.expected, (video + 1024) * 1.01);
  const mkv = estimateJob(job, {...job.options, format: 'mkv', audioKbps: 320});
  close(mkv.expected, (video + 4001024) * 1.015);
  assert.equal(previewEstimate(job, 0, 1000000), null);
  assert.equal(previewEstimate(job, 3, Infinity), null);
  assert.equal(applySamples(job, [null, {quality: 3, videoRate: 0, encoder: 'libx264'},
    {quality: 3, videoRate: 1000000, encoder: 'h264_vaapi'}]), 0);
  assert.deepEqual(estimateJob(job, job.options), applied);
});

test('Interpolate in CRF space and extrapolate from the nearest anchor with the 45% reference range', () => {
  const job = {src: '/anchors.mp4', info: clip, options: {codec: 'h264', quality: 2}};
  const sample = (quality, videoRate) => ({quality, videoRate, encoder: 'libx264'});
  applySamples(job, [sample(4, 3000000), sample(2, 1000000)]);
  applySamples(job, [sample(4, 4000000)]);
  for (const [quality, rate] of [
    [1, 1000000 * 2 ** (-6 / 7)],
    [3, 1000000 * 4 ** .6], // CRF 22 lies six tenths of the way from 28 to 18.
    [5, 4000000 * 2 ** (4 / 8.7)]
  ]) {
    const part = estimateJob(job, {...job.options, quality});
    assert.ok(part.sampled && !part.exact);
    const video = rate * 100 / 8;
    close(part.expected, (video + 2001024) * 1.01);
    close(part.low, (video * .55 + 2001024 * .92) * 1.01);
    close(part.high, (video * 1.45 + 2001024 * 1.08) * 1.01);
  }
});

test('An auto fallback never joins GPU and CPU samples into one curve', () => {
  const job = {src: '/auto.mp4', info: clip, options: {device: 'auto', quality: 3}};
  applySamples(job, [{quality: 2, videoRate: 1000000, encoder: 'h264_vaapi'}]);
  assert.ok(estimateJob(job, job.options, true).sampled);
  assert.deepEqual(estimateJob(job, job.options, false), estimateSize(clip));
  applySamples(job, [{quality: 4, videoRate: 4000000, encoder: 'libx264'}]);
  const cpuOnly = estimateJob(job, job.options, true);
  close(cpuOnly.expected, (4000000 * 2 ** (-4 / 8.7) * 100 / 8 + 2001024) * 1.01);
  assert.deepEqual(estimateJob(job, {device: 'cpu'}, true), estimateSize(clip));
});

test('Windows instant estimate at the reference 1080p30 rate', () => {
  // Balanced H.264 is 5.2 Mb/s times .84 or 1.10. Both include one AAC track.
  const cpu = estimateSize(clip, {device: 'cpu', quality: 3});
  assert.equal(cpu.original, clip.size);
  close(cpu.expected, 57167034.24);
  close(cpu.low, 25020671.5008);
  close(cpu.high, 89313396.9792);
  const gpu = estimateSize(clip, {device: 'vaapi'});
  close(gpu.expected, 74236034.24);
  close(gpu.low, 32189651.5008);
  close(gpu.high, 116282416.9792);
  assert.deepEqual(estimateSize(clip), cpu);
  assert.deepEqual(estimateSize(clip, {device: 'auto'}), gpu);
  assert.deepEqual(estimateSize(clip, {device: 'vaapi', speed: 'slow'}), gpu);
  assert.deepEqual(estimateSize(clip, {codec: 'av1', device: 'auto'}), estimateSize(clip, {codec: 'av1'}));
});

test('Five quality stops, HEVC depth, preset, scaling and frame rate', () => {
  const media = {...clip, depth: 10};
  const opts = {codec: 'hevc', audio: 'mute', height: 720, fps: 24, speed: 'slow'};
  const video = 54600000 * .72 * 1.09 * .95 * (2 / 3) ** 1.54 * .8 ** .66;
  for (const [i, power] of [-12 / 7, -6 / 7, 0, 4 / 8.7, 8 / 8.7].entries()) {
    const e = estimateSize(media, {...opts, quality: i + 1});
    close(e.expected, (video * 2 ** power + 1024) * 1.01);
    assert.ok(e.low < e.expected && e.expected < e.high);
  }
  // H.264 always encodes at 8 bits, and height never causes upscaling.
  assert.deepEqual(estimateSize(media, {height: 2160}), estimateSize(clip));
  assert.ok(estimateSize(media, {speed: 'fast'}).expected > estimateSize(media).expected);
});

test('No video rate: deduct all input audio, include only selected output tracks', () => {
  const audio = [
    {index: 4, codec: 'pcm_s24le', sampleRate: 44100, channels: 2},
    {index: 7, codec: 'aac', default: true, bitRate: 96000},
    {index: 10, codec: 'ac3', channels: 6}
  ];
  const media = {...clip, fps: 0, videoBitRate: 0, audio};
  const rate = 5360000 * .99 - 24 * 44100 * 2 - 96000 - 480000;
  const explicit = {...media, videoBitRate: rate, fps: 30};
  const preferred = estimateSize(media, {audio: 'copy'});
  assert.deepEqual(preferred, estimateSize(explicit, {audio: 'copy', audioTracks: [7]}));
  const muted = estimateSize(media, {audio: 'mute'});
  close(preferred.expected - muted.expected, 96000 * 100 / 8 * 1.01);
  const multi = estimateSize(media, {audioTracks: [4, 10], audio: 'copy'});
  close(multi.expected - muted.expected, (24 * 44100 * 2 + 480000) * 100 / 8 * 1.01);
  const pcm = estimateSize(media, {audio: 'pcm', format: 'mov', audioTracks: [4]});
  close(pcm.expected - muted.expected, 24 * 48000 * 2 * 100 / 8 * 1.01);
});

test('Bitrate and size follow NAS decimal kb/s and single pass budgeting', () => {
  const bitrate = estimateSize(clip, {mode: 'bitrate', bitrate: 1000});
  close(bitrate.expected, ((1000000 + 160000) * 100 / 8 + 1024) * 1.01);
  assert.ok(bitrate.low < bitrate.expected && bitrate.expected < bitrate.high);
  const sized = estimateSize(clip, {mode: 'size', targetMB: 10});
  close(sized.expected, 9949534.24);
  assert.deepEqual(sized, estimateSize(clip, {mode: 'bitrate', bitrate: 628}));
  const pcm = {format: 'mkv', audio: 'pcm'};
  assert.deepEqual(estimateSize(clip, {...pcm, mode: 'size', targetMB: 50}),
    estimateSize(clip, {...pcm, mode: 'bitrate', bitrate: 1636}));
  const longer = {...clip, duration: 120};
  assert.deepEqual(estimateSize(longer, {mode: 'size', targetMB: 100}),
    estimateSize(longer, {mode: 'bitrate', bitrate: 6407}));
});

test('Subtitle fallback rates, explicit bit rates and compatible WebM audio', () => {
  const media = {...clip, subtitles: [
    {index: 2, codec: 'hdmv_pgs_subtitle'}, {index: 3, codec: 'subrip'},
    {index: 4, codec: 'ass', bitRate: 3200}
  ]};
  const mkv = estimateSize(media, {format: 'mkv', subtitles: [2, 3, 4]});
  close(mkv.expected - estimateSize(media, {format: 'mkv'}).expected,
    (48000 + 1000 + 3200) * 100 / 8 * 1.015);
  assert.equal(estimateSize(media, {subtitles: [2]}), null);
  const webm = {format: 'webm', codec: 'vp9', audio: 'copy'};
  assert.equal(estimateSize(media, webm), null);
  assert.ok(estimateSize({...media, audio: [{index: 1, codec: 'opus', bitRate: 96000}]}, webm));
});

test('No estimate for invalid metadata, incompatible tracks or impossible targets', () => {
  for (const bad of [null, {}, {...clip, size: 0}, {...clip, duration: NaN}, {...clip, height: Infinity}]) {
    assert.equal(estimateSize(bad, {}), null);
  }
  for (const bad of [
    {codec: 'copy'}, {codec: 'prores', format: 'mov'}, {codec: 'av1', device: 'vaapi'},
    {mode: 'size', targetMB: 1}, {mode: 'size', targetMB: 1000000},
    {mode: 'size', targetMB: 20, audio: 'copy'}, {mode: 'size', targetMB: 10, audio: 'pcm', format: 'mov'},
    {mode: 'bitrate', bitrate: 47}, {mode: 'bitrate', bitrate: Infinity}, {quality: 6}, {height: 719},
    {audio: 'pcm'}, {audio: 'mute', audioTracks: [1]}, {audioTracks: [1, 1]},
    {audioTracks: [9]}, {subtitles: [1]}, {format: 'webm'}, {format: 'constructor'}
  ]) assert.equal(estimateSize(clip, bad), null, JSON.stringify(bad));
});

test('Decimal sizes and Chinese change labels follow the desktop rounding thresholds', () => {
  for (const [n, label] of [[NaN, '—'], [0, '—'], [1e19, '—'], [999, '999 B'],
    [1000, '1.00 KB'], [12000000, '12.0 MB'], [456789000, '457 MB'], [1e18, '1.00 EB']]) {
    assert.equal(estimateLabel(n), label);
  }
  for (const [expected, label] of [[996, '大小相近'], [1004, '大小相近'], [995, '节省 0.5%'],
    [1023, '增大 2.3%'], [1100, '增大 10%'], [697, '节省 30%']]) {
    assert.equal(estimateChange({original: 1000, expected}), label);
  }
  assert.equal(estimateChange(null), '');
});
