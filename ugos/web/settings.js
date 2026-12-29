// SPDX-License-Identifier: GPL-3.0-only
import { $, escape as esc, icon } from './ui.js';

export const defaults = {
  format: 'mp4', codec: 'h264', device: 'cpu', mode: 'quality', quality: 3,
  targetMB: 100, bitrate: 4000, height: 0, fps: 0, audio: 'auto', audioKbps: 160,
  audioTracks: [], subtitles: [], speed: 'balanced'
};
const formats = {mp4: 'MP4', mov: 'MOV', mkv: 'MKV', webm: 'WebM'};
const codecs = {h264: 'H.264', hevc: 'H.265', av1: 'AV1', vp9: 'VP9', copy: '直接复制', prores: 'ProRes'};
const videoFor = {
  mp4: ['h264', 'hevc', 'av1', 'copy'], mov: ['h264', 'hevc', 'prores', 'copy'],
  mkv: ['h264', 'hevc', 'vp9', 'av1', 'copy'], webm: ['vp9', 'av1', 'copy']
};
const audioFor = {
  mp4: ['aac'], mov: ['aac', 'pcm'], mkv: ['aac', 'opus', 'pcm'], webm: ['opus']
};
const audioNames = {auto: '自动', mute: '静音', aac: 'AAC', opus: 'Opus', copy: '直接复制', pcm: 'PCM 24 位'};
const speeds = {fast: '快速', balanced: '均衡', slow: '精细'};
const devices = {cpu: 'CPU 软件编码', vaapi: 'Intel 核显 · VA-API', auto: '自动 · 核显优先，失败转 CPU'};
const modes = {quality: '按画质', size: '目标大小', bitrate: '指定码率'};
const quality = [
  ['强力压缩', '适合快速预览，纹理和小字可能模糊。'],
  ['节省空间', '适合手机分享，减少文件占用。'],
  ['均衡', '兼顾清晰度和文件大小，适合日常分享。'],
  ['清晰', '适合演示和录屏，保留更多文字细节。'],
  ['保留细节', '优先保留画面细节，文件可能比原片大。']
];
const presets = {
  'mp4-h264': '通用分享', 'mp4-hevc': '高效压缩', 'mkv-hevc': '多轨收藏',
  'webm-vp9': '网页视频', 'webm-av1': '网页视频', 'mov-prores': '剪辑素材', 'mov-h264': '视频交换'
};

export const plan = o => `${formats[o.format]} / ${codecs[o.codec]}`;
function audioChoices(o) {
  return ['auto', ...audioFor[o.format], ...(o.mode === 'size' ? [] : ['copy']), 'mute'];
}
const vaapi = o => ['h264', 'hevc'].includes(o.codec);
const fixed = o => ['copy', 'prores'].includes(o.codec);
export function summary(o) {
  if (o.codec === 'prores') return 'ProRes 422';
  if (o.codec === 'copy') return '保留原始视频';
  if (o.mode === 'quality') return quality[o.quality - 1][0];
  return o.mode === 'size' ? `${o.targetMB} MB` : `${o.bitrate} kb/s`;
}

function normalize(o) {
  if (!videoFor[o.format].includes(o.codec)) o.codec = videoFor[o.format][0];
  if (!vaapi(o)) o.device = 'cpu';
  if (o.codec === 'copy') o.height = o.fps = 0;
  if (fixed(o)) o.mode = 'quality';
  if (!audioChoices(o).includes(o.audio)) o.audio = 'auto';
  if (o.audio === 'mute') o.audioTracks = [];
  return o;
}

function select(o, key, title, labels, values = Object.keys(labels), disabled = false) {
  return `<label>${title}<select name="${key}" ${disabled ? 'disabled' : ''}>${values.map(v =>
    `<option value="${v}" ${String(o[key]) === String(v) ? 'selected' : ''}>${labels[v]}</option>`).join('')}</select></label>`;
}
const unitLabels = (list, unit, empty) => Object.fromEntries(list.map(x => [x, x ? x + unit : empty]));
function number(o, key, title, min, max, step) {
  return `<label>${title}<input name="${key}" type="number" value="${o[key]}" required min="${min}" max="${max}" step="${step}"></label>`;
}
function group(key, title, summary, body) {
  return `<details id="group-${key}">
    <summary>${icon(key)}<span><b>${title}</b><small>${summary}</small></span>${icon('down')}</summary>
    <div class="group">${body}</div>
  </details>`;
}

function modesPanel(o) {
  if (o.codec === 'copy') return '<p>直接复制原始视频流，不改变分辨率与帧率。请确认视频编码与输出格式兼容。</p>';
  if (o.codec === 'prores') return '<p>ProRes 422 适合后期剪辑，文件可能比原片大。请留意 NAS 剩余空间。</p>';
  return `<div class="segments" aria-label="转码模式">
    ${Object.entries(modes).map(([key, title]) =>
      `<button data-mode="${key}" aria-pressed="${o.mode === key}">${title}</button>`).join('')}
    </div>
    ${o.mode === 'quality' ? `<div class="slider" data-quality="${o.quality}">
      <div class="quality-head">
        <label for="quality">画质 <strong>${summary(o)}</strong></label>
        <button id="compare" class="plain" hidden>${icon('compare')}画质对比 · 试算</button>
      </div>
      <input type="range" id="quality" name="quality" min="1" max="5" step="1" value="${o.quality}" aria-valuetext="${summary(o)}">
      <div aria-hidden="true" class="ticks"><i></i><i></i><i></i><i></i><i></i></div>
      <div aria-hidden="true" class="steps"><span>更小体积</span><span>均衡</span><span>更清晰</span></div>
      <p>${quality[o.quality - 1][1]}</p>
    </div>` : o.mode === 'size'
    ? `${number(o, 'targetMB', '每个文件的目标大小（MB）', 0.01, 1000000, 0.01)}<p>实际大小会有偏差，上传限额严格时请预留余量。</p>`
    : `${number(o, 'bitrate', '视频码率（kb/s）', 48, 1000000, 1)}<p>仅指定视频码率，音频另计。</p>`}`;
}

function videoPanel(o, hardware) {
  const accel = vaapi(o);
  const details = o.codec === 'copy' ? '原始视频' :
    [o.height ? `最高 ${o.height}p` : '原始尺寸', accel ? {auto: '优先硬件', cpu: 'CPU', vaapi: '核显'}[o.device] : 'CPU'].join(' · ');
  const hint = !accel || o.device === 'cpu' ? '' :
    (hardware ? '' : '未检测到可用核显。') +
    '优先尝试用 Intel 核显解码和编码。无法硬件解码时，改用 CPU 解码、核显编码。' +
    (o.device === 'auto' ? '核显编码也不可用时，自动切换到 CPU 编码。' : '核显编码不可用时，任务会失败。');
  const fps = [0, 23.976, 24, 25, 29.97, 30, 48, 50, 59.94, 60, 120];
  const heights = [0, 360, 480, 540, 720, 1080, 1440, 2160, 4320];
  return group('video', '视频设置', `${formats[o.format]} · ${codecs[o.codec]} · ${details}`,
    `<div class="pair">
      ${select(o, 'format', '输出格式', formats)}
      ${select(o, 'codec', '视频编码', codecs, videoFor[o.format])}
      ${o.codec === 'copy' ? '' : `
        ${select(o, 'height', '最大高度', unitLabels(heights, 'p', '原始尺寸'))}
        ${select(o, 'fps', '帧率', unitLabels(fps, ' fps', '跟随原片'), fps)}`}
    </div>
    ${o.codec === 'copy' ? '' : select(o, 'device', '编码设备', devices, accel ? Object.keys(devices) : ['cpu'], !accel)}
    ${hint ? `<small>${hint}</small>` : ''}`);
}

function trackList(o, key, title, tracks, empty) {
  if (!tracks?.length) return `<small>${empty}</small>`;
  const selected = o[key] || [];
  return `<fieldset><legend>${title}</legend>` + tracks.map(t => {
    const label = [`#${t.index}`, t.language, t.codec?.toUpperCase(), t.channels && `${t.channels} 声道`,
                   t.title, t.default && '默认'].filter(Boolean).join(' · ');
    return `<label class="check"><input type="checkbox" name="${key}" value="${t.index}" ${selected.includes(t.index) ? 'checked' : ''}>${esc(label)}</label>`;
  }).join('') + '</fieldset>';
}
function audioPanel(o, media) {
  const codec = o.audio !== 'auto' ? o.audio : o.format === 'webm' ? 'opus' : o.codec === 'prores' ? 'pcm' : 'aac';
  const hasRate = codec === 'aac' || codec === 'opus';
  const tracks = o.audioTracks?.length ? `${o.audioTracks.length} 条音轨` : '首选音轨';
  const audio = o.audio === 'mute' ? '静音' : media && !media.audio?.length ? '无音轨' :
    [o.audio === 'auto' && '自动', audioNames[codec], hasRate && `${o.audioKbps} kb/s`].filter(Boolean).join(' ') + ' · ' + tracks;
  const rates = [32, 48, 64, 96, 128, 160, 192, 256, 320, 384, 512];
  return group('audio', '音频与字幕', audio + (o.subtitles?.length ? ` · ${o.subtitles.length} 条字幕` : ''),
    `<div class="pair">
      ${select(o, 'audio', '音频编码', audioNames, audioChoices(o))}
      ${select(o, 'audioKbps', '音频码率', unitLabels(rates, ' kb/s'), rates, !hasRate)}
    </div>
    ${media ? `
      ${o.audio === 'mute' ? '' : trackList(o, 'audioTracks', '保留音轨（不选时保留首选音轨）', media.audio, '原片没有音轨。')}
      ${trackList(o, 'subtitles', '内封字幕', media.subtitles, '原片没有内封字幕。')}
    ` : '<small>在每个版本的「单独设置」中选择音轨和内封字幕。</small>'}
    ${o.subtitles?.length ? '<small>图片字幕建议使用 MKV，其他格式可能不兼容。</small>' : ''}`);
}

const panel = $('#settings');
let lastRender, current;
export function renderSettings(o, selected, version, hardware) {
  const signature = JSON.stringify([o, selected?.id, selected?.independent, version, hardware]);
  if (signature === lastRender) return;
  current = o;
  const focused = panel.contains(document.activeElement) ? document.activeElement : null;
  const open = [...panel.querySelectorAll('details[open]')].map(el => el.id);
  const same = panel.dataset.selected === (selected?.id || '');
  const scroll = same ? panel.scrollTop : 0;
  panel.dataset.selected = selected?.id || '';
  lastRender = signature;
  const preset = `${o.format}-${o.codec}`;
  panel.innerHTML = `
    <div class="panel-title ${selected ? 'single' : ''}">
      ${selected ? `<button id="back" class="plain" title="返回整批设置" aria-label="返回整批设置">${icon('back')}</button>` : ''}
      <h2>${selected ? '单独设置' : '输出设置'}</h2>
      <span class="clip">${selected ? esc(selected.src.split('/').pop()) + ` · 版本 ${version}` : '应用到整批'}</span>
    </div>
    <div class="panel-body">
      ${selected ? `<button id="follow" ${selected.independent ? '' : 'disabled'}>
        ${icon('refresh')}${selected.independent ? '恢复跟随整批' : '跟随整批 · 修改后独立'}</button>` : ''}
      <label class="preset">${icon('share')}<b>${presets[preset] || '自定义'}</b>
        <span>${formats[o.format]} · ${codecs[o.codec]}</span>${icon('down')}
        <select name="preset" aria-label="转码预设">
          ${presets[preset] ? '' : '<option disabled selected>自定义</option>'}
          ${Object.entries(presets).map(([k, title]) => {
            const [format, codec] = k.split('-');
            return `<option value="${k}" ${preset === k ? 'selected' : ''}>${title}　${plan({format, codec})}</option>`;
          }).join('')}
        </select>
      </label>
      ${modesPanel(o)}
      ${fixed(o) ? '' : '<section id="estimate" aria-live="polite" aria-atomic="true" hidden></section>'}
      ${videoPanel(o, hardware)}
      ${audioPanel(o, selected?.info)}
      ${fixed(o) || o.device === 'vaapi' ? '' : group('adjust', '编码速度', speeds[o.speed],
        `${select(o, 'speed', '软件编码速度', speeds)}<small>精细模式更耗时，适合对压缩效率要求较高的任务。</small>`)}
    </div>`;
  for (const id of open) if ($('#' + id)) $('#' + id).open = true;
  if (same && focused) {
    const target = focused.name ? panel.querySelector(`[name="${focused.name}"][value="${focused.value}"]`)
      || panel.querySelector(`[name="${focused.name}"]`) : panel.querySelector(`[data-mode="${focused.dataset.mode}"]`);
    target?.focus({preventScroll: true});
  }
  panel.scrollTop = scroll;
}

export function settingsEvents(change, back, warn, updateEstimates) {
  panel.addEventListener('input', event => {
    const t = event.target;
    if (t.type === 'range' || t.type === 'number') updateEstimates();
    if (t.name !== 'quality') return;
    const [title, hint] = quality[t.value - 1];
    t.setAttribute('aria-valuetext', title);
    $('.slider').dataset.quality = t.value;
    $('.slider strong').textContent = title;
    $('.slider p').textContent = hint;
  });
  panel.addEventListener('click', event => {
    const t = event.target.closest('button');
    if (!t) return;
    if (t.id === 'back') back();
    if (t.id === 'follow') change(null);
    if (t.dataset.mode) change(normalize({...current, mode: t.dataset.mode}));
  });
  panel.addEventListener('change', event => {
    const t = event.target;
    const o = {...current};
    if (!t.reportValidity()) {
      t.value = current[t.name];
      updateEstimates();
      warn('输入值无效，已恢复之前的设置。');
      return;
    }
    if (t.name === 'preset') {
      const [format, codec] = t.value.split('-');
      Object.assign(o, defaults, {format, codec, device: current.device});
    } else if (t.type === 'checkbox') {
      o[t.name] = [...panel.querySelectorAll(`[name="${t.name}"]:checked`)].map(box => +box.value);
      if (o[t.name].length > 16) {
        t.checked = false;
        warn('每类最多选择 16 条轨道。');
        return;
      }
    } else {
      o[t.name] = typeof defaults[t.name] === 'number' ? +t.value : t.value;
    }
    if (JSON.stringify(o) !== JSON.stringify(current)) {
      lastRender = null;
      change(normalize(o));
    }
  });
}
