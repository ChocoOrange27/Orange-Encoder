// SPDX-License-Identifier: GPL-3.0-only
import { estimateLabel, estimateChange } from './estimate.js';

const levels = ['强力压缩', '节省空间', '均衡', '清晰', '保留细节'];
const codecs = {h264:'H.264', hevc:'H.265', vp9:'VP9', av1:'AV1'};
let active;

function sampleTime(seconds) {
  const n = Math.floor(seconds), pad = v => String(v).padStart(2, '0');
  return (n >= 3600 ? pad(Math.floor(n / 3600)) + ':' : '') + pad(Math.floor(n / 60) % 60) + ':' + pad(n % 60);
}

function buildDialog(job) {
  const dialog = document.createElement('dialog');
  dialog.id = 'preview';
  dialog.setAttribute('aria-labelledby','preview-title');
  dialog.innerHTML = `
    <div class="dialog-head">
      <h2 id="preview-title">画质对比</h2>
      <span id="preview-format"></span>
      <span id="preview-name" class="clip"></span>
      <button id="preview-close" class="plain" aria-label="关闭画质对比" title="关闭">
        <svg class="icon" viewBox="0 0 24 24" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" aria-hidden="true"><path d="M5 5l14 14M19 5 5 19"/></svg>
      </button>
    </div>
    <div class="preview-body">
      <div id="preview-stage">
        <div id="preview-picture" hidden>
          <img id="preview-original" alt="原片" draggable="false">
          <img id="preview-encoded" alt="转码后" draggable="false">
          <input id="preview-split" type="range" aria-label="左右拖动对比原片与转码画面" min="0" max="100" value="50" step="1">
          <div class="preview-divider" aria-hidden="true">
            <svg viewBox="0 0 32 32"><path d="M12 12l-4 4 4 4m8-8 4 4-4 4" fill="none" stroke="currentColor" stroke-linecap="round" stroke-linejoin="round" stroke-width="2"/></svg>
          </div>
        </div>
        <span class="preview-tag original" aria-hidden="true" hidden>原片</span>
        <span class="preview-tag encoded" aria-hidden="true" hidden>转码后</span>
        <div id="preview-state">
          <div class="preview-spinner" aria-hidden="true"></div>
          <p id="preview-status" role="status"></p>
          <button id="preview-retry" hidden>重新试算</button>
        </div>
      </div>
      <div class="preview-controls">
      <div id="preview-levels" class="segments" role="group" aria-label="画质档位">
        ${levels.map((label, i) => `<button type="button" data-quality="${i + 1}">${label}</button>`).join('')}
      </div>
      <div id="preview-info" aria-live="polite">
        <div><div id="preview-estimate"></div><div id="preview-range"></div></div>
        <div><div id="preview-encoder"></div><div id="preview-sample"></div></div>
      </div>
      <p id="preview-fallback" hidden></p>
      <p id="preview-batch" hidden></p>
      <p id="preview-save-error" role="alert" hidden></p>
      </div>
    </div>
    <div class="dialog-foot">
      <span id="preview-hint"></span>
      <button id="preview-cancel">取消</button>
      <button id="preview-apply" class="primary" disabled>使用此画质</button>
    </div>`;
  const name = dialog.querySelector('#preview-name');
  name.textContent = name.title = job.src.split('/').pop();
  const {format, codec} = job.options;
  dialog.querySelector('#preview-format').textContent = format.toUpperCase() + ' · ' + (codecs[codec] || codec);
  document.body.append(dialog);
  return dialog;
}

// Both frames occupy the exact same rectangle. Clipping reveals the original
// without re-scaling either image, including for portrait and resized outputs.
function comparison(get) {
  const stage = get('stage'), picture = get('picture'), split = get('split');
  const original = get('original'), encoded = get('encoded');
  const left = stage.querySelector('.original'), right = stage.querySelector('.encoded');
  const urls = [];
  function position() {
    const n = split.valueAsNumber;
    picture.style.setProperty('--split', n + '%');
    split.setAttribute('aria-valuetext', `原片 ${n}%，转码后 ${100 - n}%`);
    left.hidden = picture.hidden || n === 0;
    right.hidden = picture.hidden || n === 100;
  }
  function move(e) {
    const rect = picture.getBoundingClientRect();
    if (rect.width) {
      split.value = 100 * (e.clientX - rect.left) / rect.width;
      position();
    }
  }
  split.oninput = position;
  split.onpointerdown = e => {
    if (e.button !== 0 || !e.isPrimary) return;
    e.preventDefault();
    split.focus({preventScroll:true});
    split.setPointerCapture(e.pointerId);
    move(e);
  };
  split.onpointermove = e => {
    if (split.hasPointerCapture(e.pointerId)) move(e);
  };
  function fit() {
    if (picture.hidden || !original.naturalWidth || !original.naturalHeight) return;
    const scale = Math.min(stage.clientWidth / original.naturalWidth, stage.clientHeight / original.naturalHeight);
    picture.style.width = original.naturalWidth * scale + 'px';
    picture.style.height = original.naturalHeight * scale + 'px';
  }
  const observer = new ResizeObserver(fit);
  observer.observe(stage);
  function clear() {
    picture.hidden = left.hidden = right.hidden = true;
    original.removeAttribute('src');
    encoded.removeAttribute('src');
    for (const url of urls.splice(0)) URL.revokeObjectURL(url);
  }
  async function load(result) {
    for (const [image,blob] of [[original,result.original],[encoded,result.encoded]]) {
      const url = URL.createObjectURL(blob);
      urls.push(url);
      image.src = url;
    }
    try { await Promise.all([original.decode(), encoded.decode()]); }
    catch { throw new Error('无法读取对比画面，请重新试算。'); }
  }
  return {
    load, clear,
    show() {
      stage.classList.toggle('portrait', original.naturalHeight > original.naturalWidth);
      picture.hidden = false;
      fit();
      position();
    },
    destroy() { observer.disconnect(); clear(); }
  };
}

export function openPreview(job, {run, apply, batchCount = 0}) {
  if (active?.open) return active;
  const dialog = active = buildDialog(job);
  const get = id => dialog.querySelector('#preview-' + id);
  const frame = comparison(get);
  const choices = [...get('levels').querySelectorAll('button')];
  const status = get('status'), retry = get('retry'), state = get('state');
  const estimate = get('estimate'), sample = get('sample'), fallback = get('fallback');
  const save = get('apply'), error = get('save-error'), hint = get('hint');
  let quality = 0, current, applying = false, closed = false;
  const applyLabel = batchCount > 1 ? '整批使用此画质' : '使用此画质';
  if (batchCount > 1) {
    get('batch').hidden = false;
    get('batch').textContent = '将画质应用到整批 ' + batchCount + ' 个输出，仅校准当前原片';
  }

  function showResult(result) {
    const {estimate: prediction, duration, offset, videoRate} = result;
    if (prediction?.expected > 0) {
      const change = document.createElement('small');
      change.textContent = estimateChange(prediction);
      change.className = prediction.expected > prediction.original ? 'larger' : 'smaller';
      estimate.replaceChildren('本片预计 ' + estimateLabel(prediction.expected), change);
      get('range').textContent = '样片校准' + (prediction.low > 0 && prediction.high > 0
        ? ' · 参考 ' + estimateLabel(prediction.low) + ' – ' + estimateLabel(prediction.high) : ' · 仅供参考');
    } else estimate.textContent = '暂无法估算整片大小';
    const rate = videoRate >= 1e6 ? +(videoRate / 1e6).toFixed(2) + ' Mb/s' : Math.round(videoRate / 1000) + ' kb/s';
    sample.textContent = [
      Number.isFinite(offset) && sampleTime(offset) + ' 起',
      duration > 0 && +duration.toFixed(2) + ' 秒样片',
      videoRate > 0 && rate
    ].filter(Boolean).join(' · ');
    get('encoder').textContent = [result.encoder,result.pipeline].filter(Boolean).join(' · ');
    fallback.hidden = !result.fallback;
    fallback.textContent = result.fallback || '';
    hint.textContent = '拖动分隔线或按 ← → 对比画面，点击档位重新试算。';
    frame.show();
    state.hidden = true;
    save.disabled = false;
  }
  function stop() {
    current?.abort();
    current = null;
    frame.clear();
  }
  function fail(message) {
    stop();
    state.hidden = false;
    state.removeAttribute('aria-busy');
    status.textContent = message;
    retry.hidden = false;
    save.disabled = true;
    hint.textContent = '可以重新试算，或选择其他画质。';
  }
  async function trial(next, force = false) {
    if (!dialog.open || applying || (!force && next === quality)) return;
    stop();
    quality = next;
    for (const button of choices) button.setAttribute('aria-pressed', String(+button.dataset.quality === quality));
    save.disabled = true;
    save.textContent = applyLabel;
    error.hidden = fallback.hidden = retry.hidden = true;
    estimate.textContent = sample.textContent = get('range').textContent = get('encoder').textContent = '';
    state.hidden = false;
    state.setAttribute('aria-busy','true');
    status.textContent = '正在试编码样片 · ' + levels[quality - 1];
    hint.textContent = '关闭窗口可取消试算，不会修改队列。';
    if (document.hidden) return fail('页面不可见，未开始试算。返回后请重新试算。');
    const request = current = new AbortController();
    try {
      const result = await run(quality, request.signal);
      if (request.signal.aborted || !dialog.open) return;
      await frame.load(result);
      if (request.signal.aborted || !dialog.open) return;
      current = null;
      state.removeAttribute('aria-busy');
      showResult(result);
    } catch (err) {
      if (!request.signal.aborted && dialog.open) fail(err?.message || '试算失败，请检查 NAS 连接。');
    }
  }

  function visibility() {
    if (document.hidden && current) fail('页面已转到后台，试算已取消。');
  }
  function dispose() {
    if (closed) return;
    closed = true;
    current?.abort();
    frame.destroy();
    document.removeEventListener('visibilitychange', visibility);
    window.removeEventListener('pagehide', close);
    dialog.remove();
    if (active === dialog) active = null;
  }
  function close() {
    if (dialog.open) dialog.close();
    dispose();
  }
  for (const button of choices) button.onclick = () => trial(+button.dataset.quality);
  retry.onclick = () => trial(quality, true);
  get('cancel').onclick = get('close').onclick = close;
  dialog.oncancel = event => { event.preventDefault(); if (!applying) close(); };
  dialog.addEventListener('close', dispose, {once:true});
  save.onclick = async () => {
    if (applying || save.disabled) return;
    applying = true;
    for (const button of dialog.querySelectorAll('button')) button.disabled = true;
    error.hidden = true;
    save.textContent = '正在应用…';
    try {
      await apply(quality);
      close();
    } catch (err) {
      if (!dialog.open) return;
      applying = false;
      for (const button of dialog.querySelectorAll('button')) button.disabled = false;
      error.textContent = err?.message || '应用失败，请重试。';
      error.hidden = false;
      save.textContent = '重新应用';
      error.scrollIntoView({block:'nearest'});
    }
  };
  document.addEventListener('visibilitychange', visibility);
  window.addEventListener('pagehide', close);
  dialog.showModal();
  trial(levels[job.options.quality - 1] ? Number(job.options.quality) : 3);
  return dialog;
}
