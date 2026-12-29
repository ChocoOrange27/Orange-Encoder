// SPDX-License-Identifier: GPL-3.0-only

// Instant and calibrated estimates from src/estimate.cpp. The NAS quality slider
// stores a 1-based step, not the CRF/QP used by the desktop estimator.
const qualityDelta = [-12, -6, 0, 4, 8];
const relativeRate = new Map([
  ['hevc', .72], ['av1', .56], ['vp9', .76], ['prores', 18],
  ['dnxhd', 18], ['rawvideo', 18], ['mpeg2video', 2.5], ['mjpeg', 2.5]
]);
const formats = new Map([
  ['mp4', ['h264', 'hevc', 'av1']], ['mov', ['h264', 'hevc']],
  ['webm', ['vp9', 'av1']], ['mkv', ['h264', 'hevc', 'av1', 'vp9']]
]);
const textSubs = ['subrip', 'ass', 'ssa', 'webvtt', 'mov_text', 'text', 'srt'];
const imageSubs = ['hdmv_pgs_subtitle', 'dvd_subtitle', 'dvb_subtitle'];
const positive = n => Number.isFinite(n) && n > 0;
const integer = (n, lo, hi) => Number.isInteger(n) && n >= lo && n <= hi;
const validIDs = ids => Array.isArray(ids) && ids.length <= 16 &&
  ids.every(id => integer(id, 0, 127)) && new Set(ids).size === ids.length;

function trackRate(track) {
  if (positive(track.bitRate)) return track.bitRate;
  const channels = Math.min(32, Math.max(1, track.channels || 1));
  if (track.codec?.startsWith('pcm')) {
    const bits = track.codec.includes('24') ? 24 : 16;
    return bits * channels * (positive(track.sampleRate) ? track.sampleRate : 48000);
  }
  return 80000 * channels;
}

function qualityCurve(quality) {
  const delta = qualityDelta[quality - 1];
  return 2 ** (delta / (delta > 0 ? 8.7 : 7));
}

function calibratedRate(quality, rates) {
  if (rates.has(quality)) return rates.get(quality);
  let lower = quality - 1, upper = quality + 1;
  while (lower > 0 && !rates.has(lower)) lower--;
  while (upper <= 5 && !rates.has(upper)) upper++;
  if (lower === 0 || upper > 5) {
    // Outside the samples only the quality factor of qualityRate changes.
    const anchor = lower || upper;
    return rates.get(anchor) * qualityCurve(quality) / qualityCurve(anchor);
  }
  // Interpolate in CRF/QP space. Steps 1..5 are not equally spaced.
  const a = qualityDelta[lower - 1], b = qualityDelta[upper - 1];
  const t = (qualityDelta[quality - 1] - a) / (b - a);
  return rates.get(lower) * (rates.get(upper) / rates.get(lower)) ** t;
}

function qualityRate(m, o, inputAudio) {
  const fps = positive(m.fps) ? m.fps : 30;
  const total = m.size * 8 / m.duration;
  const input = positive(m.videoBitRate) ? m.videoBitRate : Math.max(total * .05, total * .99 - inputAudio);
  const ref = 5200000 * (m.width * m.height / (1920 * 1080)) ** .77 * (fps / 30) ** .66;
  const normalized = input / (relativeRate.get(m.codec) ?? 1);
  const base = Math.min(normalized * 1.20, ref * Math.min(4, normalized / ref) ** .55);
  const scale = o.height ? Math.min(1, o.height / m.height) : 1;
  const speed = o.fps ? o.fps / fps : 1;
  const vaapi = o.device !== 'cpu' && ['h264', 'hevc'].includes(o.codec);
  const hardware = vaapi ? 1.10 : .84;
  const precision = m.depth > 8 && o.codec !== 'h264' ? 1.09 : 1;
  const preset = vaapi ? 1 : o.speed === 'fast' ? 1.10 : o.speed === 'slow' ? .95 : 1;
  return base * (relativeRate.get(o.codec) ?? 1) * qualityCurve(o.quality) * scale ** 1.54 *
    speed ** .66 * hardware * precision * preset;
}

export function estimateSize(media, options = {}, rates = null) {
  if (!media || !positive(media.size) || !positive(media.duration) ||
      !positive(media.width) || !positive(media.height) ||
      !options || typeof options !== 'object' || Array.isArray(options)) return null;
  const o = {
    format: 'mp4', codec: 'h264', mode: 'quality', device: 'cpu', speed: 'balanced',
    quality: 3, height: 0, fps: 0, audio: 'auto', audioKbps: 160, ...options
  };
  // Go normalizes zero-value options and can return nil slices as JSON null.
  if (o.quality === 0) o.quality = 3;
  if (o.audioKbps === 0) o.audioKbps = 160;
  const audioIDs = o.audioTracks ?? [];
  const subIDs = o.subtitles ?? [];
  const audio = media.audio ?? [];
  const subtitles = media.subtitles ?? [];
  // Copy and ProRes have no quality curve. Don't advertise a size for a
  // combination that the NAS encoder will reject.
  if (!formats.get(o.format)?.includes(o.codec) || !['cpu', 'auto', 'vaapi'].includes(o.device) ||
      (o.device === 'vaapi' && !['h264', 'hevc'].includes(o.codec)) ||
      !['fast', 'balanced', 'slow'].includes(o.speed) || !integer(o.quality, 1, 5) ||
      !integer(o.height, 0, 8192) || o.height % 2 ||
      (o.fps !== 0 && !(positive(o.fps) && o.fps >= 1 && o.fps <= 240)) ||
      !['auto', 'mute', 'aac', 'opus', 'copy', 'pcm'].includes(o.audio) ||
      (o.audio === 'aac' && o.format === 'webm') ||
      (o.audio === 'opus' && !['mkv', 'webm'].includes(o.format)) ||
      (o.audio === 'pcm' && !['mkv', 'mov'].includes(o.format)) ||
      !integer(o.audioKbps, 32, 512) || !validIDs(audioIDs) || !validIDs(subIDs) ||
      (o.audio === 'mute' && audioIDs.length) || !Array.isArray(audio) || !Array.isArray(subtitles)) return null;

  let inputAudio = 0, outputAudio = 0, subs = 0;
  const preferred = audio.find(t => t?.default) ?? audio[0];
  const selected = audioIDs.length || !preferred || o.audio === 'mute' ? audioIDs : [preferred.index];
  for (const track of audio) {
    if (!track || typeof track.codec !== 'string') return null;
    inputAudio += trackRate(track);
  }
  for (const id of selected) {
    const track = audio.find(t => t.index === id);
    if (!track) return null;
    if (o.audio === 'copy') {
      if (o.format === 'webm' && !['opus', 'vorbis'].includes(track.codec)) return null;
      outputAudio += trackRate(track);
    } else if (o.audio === 'pcm') {
      outputAudio += 24 * Math.max(1, track.channels || 1) * 48000;
    } else {
      outputAudio += o.audioKbps * 1000;
    }
  }
  for (const id of subIDs) {
    const track = subtitles.find(t => t?.index === id);
    if (!track || (o.format !== 'mkv' && !textSubs.includes(track.codec))) return null;
    subs += positive(track.bitRate) ? track.bitRate : imageSubs.includes(track.codec) ? 48000 : 1000;
  }

  let video;
  if (o.mode === 'quality') {
    video = rates?.size ? calibratedRate(o.quality, rates) : qualityRate(media, o, inputAudio);
  } else if (o.mode === 'bitrate') {
    if (!integer(o.bitrate, 48, 1000000)) return null;
    video = o.bitrate * 1000;
  } else if (o.mode === 'size') {
    if (o.audio === 'copy' || !positive(o.targetMB) || o.targetMB < .01 || o.targetMB > 1000000) return null;
    // Match makePlan's decimal MB budget, including the order of rounding.
    const kbps = o.targetMB * 8000 * .985 / media.duration - outputAudio / 1000;
    if (kbps < 48 || kbps > 1000000) return null;
    video = Math.round(kbps) * 1000;
  } else return null;

  const videoBytes = video * media.duration / 8;
  const fixed = (outputAudio + subs) * media.duration / 8 + 1024;
  const factor = ['webm', 'mkv'].includes(o.format) ? 1.015 : 1.01;
  // Single-pass bitrate targets can drift. Use a narrower reference range
  // than for a quality setting with no encoded samples.
  const margin = o.mode !== 'quality' ? .15 : !rates?.size ? .58 : rates.has(o.quality) ? .30 : .45;
  const expected = (videoBytes + fixed) * factor;
  const low = (videoBytes * (1 - margin) + fixed * .92) * factor;
  const high = (videoBytes * (1 + margin) + fixed * 1.08) * factor;
  if (!positive(videoBytes) || !positive(low) || !positive(high) || high > 9e18) return null;
  return {original: media.size, expected, low, high};
}

// Keep only rates in this page's memory. Queue polls replace job objects,
// and multiple versions of the same source may use different video settings.
const cache = new Map();
const cpuEncoders = new Map([
  ['h264', 'libx264'], ['hevc', 'libx265'], ['vp9', 'libvpx-vp9'], ['av1', 'libsvtav1']
]);

function sourceKey(job) {
  const m = job?.info;
  if (!job?.src || !m) return null;
  return JSON.stringify([job.src, job.previewKey, m.size, m.duration, m.codec, m.width, m.height, m.fps, m.depth]);
}

function settingsKey(o) {
  // Audio, subtitles and container are accounted for after the video rate.
  return JSON.stringify([o.codec ?? 'h264', o.device ?? 'cpu', o.speed ?? 'balanced',
    o.height ?? 0, o.fps ?? 0, o.depth, o.chroma, o.gop, o.matrix]);
}

export function retainSamples(jobs) {
  if (!cache.size) return;
  const sources = new Set(jobs.map(sourceKey));
  for (const key of cache.keys()) if (!sources.has(key)) cache.delete(key);
}

// A preview is not a commit. Compare several qualities without changing
// estimates on the queue until the user explicitly applies the samples.
export function previewEstimate(job, quality, videoRate) {
  if (!job?.options || (job.options.mode ?? 'quality') !== 'quality' ||
      !integer(quality, 1, 5) || !positive(videoRate)) return null;
  return estimateSize(job.info, {...job.options, quality}, new Map([[quality, videoRate]]));
}

export function applySamples(job, samples) {
  const source = sourceKey(job), o = job?.options;
  if (!source || !o || !Array.isArray(samples)) return 0;
  const settings = settingsKey(o);
  const codec = o.codec ?? 'h264', device = o.device ?? 'cpu';
  const versions = cache.get(source) ?? new Map();
  let count = 0;
  for (const sample of samples) {
    if (!sample) continue;
    const {quality, videoRate, encoder} = sample;
    const software = device !== 'vaapi' && encoder === cpuEncoders.get(codec);
    const hardware = device !== 'cpu' && ['h264', 'hevc'].includes(codec) && encoder === codec + '_vaapi';
    if ((!software && !hardware) || !previewEstimate(job, quality, videoRate)) continue;
    // Auto may fall back between runs. Never interpolate across encoders.
    let entry = versions.get(settings);
    if (entry?.encoder !== encoder) {
      entry = {encoder, rates: new Map()};
      versions.set(settings, entry);
    }
    entry.rates.set(quality, videoRate);
    entry.updated = Date.now();
    count++;
  }
  if (count) cache.set(source, versions);
  return count;
}

export function estimateJob(job, options, hardware) {
  const autoCPU = options.device === 'auto' && !hardware;
  const entry = (options.mode ?? 'quality') === 'quality' &&
    cache.get(sourceKey(job))?.get(settingsKey(options));
  const use = entry && !(autoCPU && entry.encoder.endsWith('_vaapi'));
  const part = estimateSize(job.info, autoCPU ? {...options, device: 'cpu'} : options, use ? entry.rates : null);
  if (!part || !use) return part;
  return {...part, sampled: true, exact: entry.rates.has(options.quality || 3), sampledAt: entry.updated};
}

export function estimateLabel(bytes) {
  if (!positive(bytes) || bytes > 9e18) return '—';
  const units = ['B', 'KB', 'MB', 'GB', 'TB', 'PB', 'EB'];
  let i = 0;
  while (bytes >= 1000 && i < units.length - 1) {
    bytes /= 1000;
    i++;
  }
  return bytes.toFixed(!i || bytes >= 100 ? 0 : bytes < 10 ? 2 : 1) + ' ' + units[i];
}

export function estimateChange(estimate) {
  if (!positive(estimate?.original) || !positive(estimate.expected)) return '';
  const delta = 100 * estimate.expected / estimate.original - 100;
  if (!Number.isFinite(delta)) return '';
  const n = Math.abs(delta);
  if (n < .5) return '大小相近';
  return (delta < 0 ? '节省 ' : '增大 ') + n.toFixed(n < 10 ? 1 : 0) + '%';
}
