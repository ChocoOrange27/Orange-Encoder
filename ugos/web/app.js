// SPDX-License-Identifier: GPL-3.0-only
import { $, escape as esc, api, icon, size, duration } from './ui.js';
import { apiFetch } from './ugos.js';
import { defaults, plan, summary, renderSettings, settingsEvents } from './settings.js';
import { renderEstimates } from './size-panel.js';
import { openPreview } from './preview.js';
import { applySamples, previewEstimate } from './estimate.js';
import { browse, directoryWritable, parentDir, refreshPicker } from './files.js';
import { setupDirectories } from './directories.js';
import { fileInput, upload, saveFile } from './transfer.js';
import { setupDiagnostics, trackFailures, diagnosticText } from './debug.js';

const clientVersion = new URL(import.meta.url).pathname.match(/\/v([\d.]+)\//)?.[1];
const pending = j => j.status === 'pending';
const finished = j => ['done', 'failed', 'canceled'].includes(j.status);
const name = path => path.split('/').pop();
function locationLabel(path) {
  if (!path) return '';
  if (path.startsWith('/@Opened/')) return '文件管理 · ' + name(path);
  const grant = state.roots.find(r => path === r.path || path.startsWith(r.path + '/'));
  if (!grant) return path;
  const sameName = grant.scope && state.roots.some(r => r !== grant && r.name === grant.name);
  return (sameName ? grant.scope + ' · ' : '') + grant.name + path.slice(grant.path.length);
}
const queue = $('#cards');
const modal = $('#message');
const thumbnails = new Map();
let state = {jobs: [], roots: [], running: false, hardware: false};
let ready = false, busy = '', epoch = 0, poll;
let batch = defaults, dest = '', selectedID = '', queueSignature = '';
const selected = () => state.jobs.find(j => j.id === selectedID && pending(j));
const supportsParallel = () => [1, 2, 3].includes(state.parallel);
const queueActive = () => state.running || state.jobs.some(j => j.status === 'running' || j.status === 'queued');
const outputDir = j => j.dest || parentDir(j.src);
const blocked = (j, roots) => pending(j) && directoryWritable(outputDir(j), roots, j.outputWritable) === false;
let permissionWarning = false;

function notice(text, permission = false) {
  permissionWarning = permission;
  $('#notice-text').textContent = text;
  $('#notice').hidden = !text;
}
function message(title, lines, button, confirm) {
  $('#message-title').textContent = title;
  $('#body').innerHTML = lines.filter(Boolean).map(line => `<p>${esc(line)}</p>`).join('');
  $('#no').hidden = !confirm;
  $('#yes').textContent = button || '知道了';
  $('#yes').onclick = () => {
    modal.close();
    if (confirm) confirm();
  };
  modal.showModal();
}

function theme(mode) {
  document.documentElement.dataset.theme = mode;
  $('#theme').innerHTML = icon(mode === 'light' ? 'sun' : 'moon');
  $('#theme').title = mode === 'light' ? '切换到深色' : '切换到浅色';
  try { localStorage.setItem('orange-encoder-theme', mode); } catch {}
}
function mobileSettings(show) {
  $('main').classList.toggle('show-settings', show);
  $('#queue-tab').setAttribute('aria-pressed', !show);
  $('#settings-tab').setAttribute('aria-pressed', show);
}

// Keep one URL per source across polls. Limit thumbnail requests on the NAS.
let activeThumbs = 0;
const requests = [];
function processThumbs() {
  while (requests.length && activeThumbs < 2) {
    const entry = requests.shift();
    if (entry !== thumbnails.get(entry.src)) continue;
    activeThumbs++;
    apiFetch('./api/thumb?id=' + encodeURIComponent(entry.id), {headers: {'X-Orange': '1'}})
      .then(async response => {
        if (!response.ok || !response.headers.get('Content-Type')?.startsWith('image/')) return;
        const blob = await response.blob();
        if (entry !== thumbnails.get(entry.src)) return;
        entry.url = URL.createObjectURL(blob);
        entry.img.src = entry.url;
      }).catch(() => {})
      .finally(() => { activeThumbs--; processThumbs(); });
  }
}
function updateThumbs(groups) {
  for (const [src, entry] of thumbnails) {
    if (!groups.has(src)) {
      if (entry.url) URL.revokeObjectURL(entry.url);
      thumbnails.delete(src);
    }
  }
  const imgs = queue.querySelectorAll('img');
  let i = 0;
  for (const [src, jobs] of groups) {
    const img = imgs[i++];
    const cached = thumbnails.get(src);
    if (cached) {
      cached.img = img;
      if (cached.url) img.src = cached.url;
    } else {
      const entry = {src, id: jobs[0].id, img};
      thumbnails.set(src, entry);
      requests.push(entry);
    }
  }
  processThumbs();
}

function actionButton(action, label, image, words = '', disabled = false) {
  return `<button class="${words && !image ? '' : 'plain'}" data-action="${action}" aria-label="${label}" title="${label}" ${disabled ? 'disabled' : ''}>
    ${image ? icon(image) : ''}${words ? `<span>${words}</span>` : ''}</button>`;
}
function jobStatus(job) {
  const p = job.progress || {};
  const percent = Math.floor(p.percent || 0);
  switch (job.status) {
    case 'pending': return blocked(job, state.roots) ? '输出目录不可写 · 请更改输出位置' :
      `${job.independent ? '单独设置' : '跟随整批'} · ${summary(job.options)}`;
    case 'queued': return '等待转码';
    case 'running': return [percent + '%', diagnosticText(p.encoder), p.speed > 0 && `${+p.speed.toFixed(2)}×`,
      p.fallback && !p.pipeline && '已转 CPU'].filter(Boolean).join(' · ');
    case 'done': {
      const saved = job.info.size ? Math.round((1 - job.outputSize / job.info.size) * 100) : 0;
      return `已完成 · ${size(job.outputSize)}` + (saved ? ` · ${saved > 0 ? '节省' : '增大'} ${Math.abs(saved)}%` : '')
        + (p.fallback && !p.pipeline ? ' · 已用 CPU' : '');
    }
    case 'failed': return '转码失败';
    case 'canceled': return '已取消';
    default: return '';
  }
}
const canPreview = j => j && pending(j) && j.options.mode === 'quality' &&
  !['copy', 'prores'].includes(j.options.codec) && j.info.duration > 0;
function cardRow(j, i) {
  const m = j.info;
  const source = i === 0 ? `
    <div class="thumb">${icon('video')}<img alt=""><time>${duration(m.duration)}</time></div>
    <div class="source" title="${esc(locationLabel(j.src))}">
      <b class="clip">${esc(name(j.src))}</b>
      <small>${m.width} × ${m.height} · ${esc(m.codec.toUpperCase())} · <span>${size(m.size)}</span></small>
    </div>` :
    `<span class="version">${icon('version')}版本 ${i + 1}</span>`;
  const status = esc(jobStatus(j));
  const pipeline = esc(diagnosticText(j.progress?.pipeline));
  const title = pipeline ? status + ' · ' + pipeline : status;
  const livePipeline = j.status === 'running' && pipeline ? '<br>' + pipeline : '';
  let actions = '';
  if (canPreview(j)) actions = actionButton('preview', '画质对比 · 单独试算', 'compare', '', state.running);
  if (pending(j)) actions += actionButton('edit', '单独设置', 'adjust');
  if (pending(j) || finished(j)) {
    if (finished(j)) actions += actionButton('details', '任务详情', 'info', j.status === 'done' ? '' : '详情');
    if (j.status === 'done' && j.output) actions += actionButton('download', '下载成片', 'download', '下载');
    if (j.status === 'failed' || j.status === 'canceled') actions += actionButton('retry', '重新加入待转码队列', '', '重试');
    else actions += actionButton('duplicate', '添加独立版本', 'plus', j.status === 'done' ? '' : '版本', state.jobs.length >= 200);
    actions += actionButton('remove', '从队列移除此版本', 'close');
  } else {
    actions += actionButton('cancel', '取消这个任务', '', '取消');
  }
  return `<section class="row ${j.status} ${selectedID === j.id ? 'selected' : ''}" data-id="${esc(j.id)}">
    ${source}
    <div class="plan"><b>${plan(j.options)}</b>${pending(j) ? '<span class="row-estimate" hidden></span>' : ''}
      <small title="${title}">${status}${livePipeline}</small></div>
    <div class="actions">${actions}</div>
    ${j.status === 'running' ? `<progress max="100" value="${Number(j.progress?.percent) || 0}" aria-label="${esc(name(j.src))} 版本 ${i + 1} 转码进度"></progress>` : ''}
  </section>`;
}
function renderQueue() {
  const signature = JSON.stringify([state.jobs, state.roots, selectedID]);
  if (signature === queueSignature) return;
  queueSignature = signature;
  const groups = new Map();
  for (const j of state.jobs) {
    if (!groups.has(j.src)) groups.set(j.src, []);
    groups.get(j.src).push(j);
  }
  $('#count').textContent = groups.size;
  $('#welcome').hidden = groups.size !== 0;
  $('#queue').hidden = !groups.size;
  const focus = document.activeElement;
  const id = focus?.closest('.row')?.dataset.id;
  queue.innerHTML = [...groups.values()].map(jobs =>
    `<article>${jobs.map(cardRow).join('')}</article>`).join('');
  updateThumbs(groups);
  if (id) {
    const row = [...queue.querySelectorAll('.row')].find(r => r.dataset.id === id);
    row?.querySelector(`[data-action="${focus.dataset.action}"]`)?.focus({preventScroll: true});
  }
}
function updateEstimates() {
  renderEstimates(state.jobs, selectedID, state.hardware);
}
function render() {
  const job = selected();
  if (!job) selectedID = '';
  renderQueue();
  const version = job && state.jobs.filter(j => j.src === job.src).indexOf(job) + 1;
  renderSettings(job?.options || batch, job, version, state.hardware);
  updateEstimates();
  const jobs = state.jobs;
  const count = jobs.filter(pending).length;
  const running = jobs.filter(j => j.status === 'running');
  const queued = jobs.filter(j => j.status === 'queued').length;
  const active = queueActive();
  const parallel = supportsParallel();
  const compare = $('#compare');
  if (compare) {
    const first = job || jobs.find(j => pending(j) && !j.independent);
    compare.hidden = !canPreview(first);
    compare.disabled = active;
    compare.title = active ? '等转码结束后再试算' : first ? '手动试编码一小段 · ' + name(first.src) : '';
  }
  const denied = jobs.filter(j => blocked(j, state.roots));
  if (permissionWarning) {
    notice(denied.length ? `${denied.length} 个任务的输出目录不可写（${outputDir(denied[0])}）。请选择其他输出位置，或在授权后重新开始转码。` : '', !!denied.length);
  }
  const status = parallel && (active || (count && !denied.length))
    ? `${running.length} 个运行中 · ${queued} 个等待 · ${count} 个待处理`
    : active ? `还剩 ${running.length + queued} 个输出${running.length ? ' · ' + Math.floor(running[0].progress?.percent || 0) + '%' : ''}`
    : denied.length ? `${denied.length} 个任务无法写入`
    : count ? `${count} 个输出 · 依次处理` : jobs.length ? `${jobs.filter(j => j.status === 'done').length} / ${jobs.length} 已完成` : '';
  $('#status').textContent = busy || (offline ? '连接失败 · 将自动重试' : ready ? status : '正在连接 NAS…');
  const mixed = jobs.some(j => pending(j) && (j.dest || '') !== dest);
  const local = count && jobs.filter(pending).every(j => j.src.startsWith('/@Orange/'));
  $('#dest').textContent = $('#dest').title = mixed ? '多个输出位置，点击统一更改' :
    (dest === '/@Orange' || (!dest && local) ? '应用空间 · 卸载时清空' : locationLabel(dest) || '原文件所在文件夹');
  $('footer').classList.toggle('with-parallel', parallel);
  $('#parallel-control').hidden = !parallel;
  if (parallel && !busy) $('#parallel').value = state.parallel;
  $('#parallel').disabled = !ready || !!busy;
  $('#stop-all').hidden = !parallel || !active;
  $('#stop-all').disabled = !ready || !!busy;
  const legacyStop = !parallel && active;
  $('#start').hidden = parallel && active && !count;
  $('#start').classList.toggle('primary', !legacyStop);
  $('#start').innerHTML = legacyStop ? icon('stop') + '停止全部' : icon('play') + (active ? '加入转码' : '开始转码');
  $('#start').title = legacyStop ? '' : denied.length ? '点击重新检查输出权限，全部可写后开始转码'
    : active ? `将 ${count} 个待处理输出加入队列，不打断正在转码的任务` : '';
  $('#start').disabled = !ready || !!busy || (!legacyStop && !count);
  $('#clear').disabled = !!busy || !jobs.some(finished);
  $('#refresh').disabled = !!busy;
  $('#directory-access').disabled = !ready || !!busy;
  for (const button of document.querySelectorAll('[data-pick], [data-upload]')) {
    button.disabled = !ready || !!busy || (button.dataset.pick !== 'dest' && jobs.length >= 200);
  }
  $('main').toggleAttribute('inert', !!busy || !ready);
  $('main').setAttribute('aria-busy', !!busy);
}

function applyState(next) {
  state = next;
  state.jobs ||= [];
  state.roots ||= [];
  trackFailures(state.jobs, locationLabel);
  const first = state.jobs.find(j => pending(j) && !j.independent);
  if (first) batch = first.options;
  const waiting = state.jobs.find(pending);
  if (waiting) dest = waiting.dest || '';
  ready = true;
}

function schedule() {
  clearTimeout(poll);
  poll = setTimeout(refresh, document.hidden || offline ? 15000 : queueActive() ? 1200 : 6000);
}
let offline = false;
function connectionFailed(error) {
  offline = true;
  ready = false;
  notice((clientVersion ? `v${clientVersion}　` : '') + error.message);
  render();
}
async function refresh(manual = false) {
  if (busy) return;
  clearTimeout(poll);
  const current = ++epoch;
  try {
    const next = await api('state');
    if (current !== epoch) return;
    if (offline || manual) notice('');
    offline = false;
    applyState(next);
    render();
  } catch (error) {
    if (current !== epoch) return;
    connectionFailed(error);
  } finally {
    if (current === epoch) {
      schedule();
      receiveNext();
    }
  }
}

// Reconcile after each write, including interrupted imports. Stale polls
// are discarded so that a previous response cannot clobber a newer edit.
async function write(label, send, done, log) {
  if (!ready || busy) return;
  ++epoch;
  clearTimeout(poll);
  busy = label;
  notice('');
  render();
  let result, failure;
  try { result = await send(); }
  catch (error) { failure = error; log?.note('导入请求未完成，请检查界面错误提示。'); }
  try {
    applyState(await api('state'));
    if (!failure && done) done(result);
  } catch (error) {
    log?.note('无法刷新队列状态。');
    connectionFailed(error);
    failure = null;
  } finally {
    busy = '';
    render();
    if (failure) notice(failure.message);
    schedule();
    receiveNext();
  }
}

function change(options) {
  const job = selected();
  const ids = job ? [job.id] : state.jobs.filter(j => pending(j) && !j.independent).map(j => j.id);
  if (!ids.length) {
    batch = options;
    render();
    return;
  }
  write('正在保存…', () => api('edit', {ids, options: options || batch, independent: !!job && !!options}));
}
function comparisonFrame(encoded, mime) {
  if (mime !== 'image/png' || !encoded || encoded.length > 16 * 1024 * 1024) {
    throw new Error('试算画面格式无效，请重试。');
  }
  const bytes = atob(encoded);
  const data = new Uint8Array(bytes.length);
  for (let i=0; i<bytes.length; i++) data[i] = bytes.charCodeAt(i);
  return new Blob([data], {type: mime});
}

function compareQuality(job, wholeBatch) {
  if (!ready || busy || state.running || !canPreview(job)) return;
  const batchIDs = wholeBatch ? state.jobs.filter(j => pending(j) && !j.independent).map(j => j.id) : [];
  const samples = new Map();
  const payload = quality => ({id:job.id, options:job.options, quality});
  const dialog = openPreview(job, {
    batchCount: batchIDs.length,
    async run(quality, signal) {
      const result = await api('preview', payload(quality), signal);
      if (signal.aborted) throw new Error('已取消试算。');
      const estimate = previewEstimate(job, quality, result.videoRate);
      const original = comparisonFrame(result.original, result.mime);
      const encoded = comparisonFrame(result.encoded, result.mime);
      // Save only measurements, never the preview image data.
      samples.delete(quality);
      samples.set(quality, {quality, videoRate:result.videoRate, encoder:result.encoder});
      return {...result, original, encoded, estimate};
    },
    async apply(quality) {
      if (!samples.has(quality)) throw new Error('请先试算这个画质档位。');
      ++epoch;
      clearTimeout(poll);
      try {
        await api('preview/apply', {...payload(quality), batchIDs});
        applySamples(job, [...samples.values()]);
        if (!wholeBatch) selectedID = job.id;
        await refresh();
      } finally {
        schedule();
      }
    }
  });
  dialog.addEventListener('close', receiveNext, {once:true});
}
$('#settings').addEventListener('click', event => {
  if (!event.target.closest('#compare')) return;
  const single = selected();
  compareQuality(single || state.jobs.find(j => pending(j) && !j.independent), !single);
});

function destination(path) {
  const ids = state.jobs.filter(pending).map(j => j.id);
  if (!ids.length) {
    dest = path;
    render();
  } else {
    write('正在保存…', () => api('edit', {ids, dest: path}));
  }
}
// A desktop "open with" event can arrive before the first state request.
const inbox = [];
function receiveNext() {
  if (!ready || busy || !inbox.length || document.querySelector('dialog[open]')) return;
  const {files, paths, log} = inbox.shift();
  if (state.jobs.length + files.length + paths.length > 200) {
    log?.note('队列容量不足，未导入。');
    message('队列容量不足', ['队列最多保留 200 个输出。请先清理已结束的记录，或减少本次添加的文件数。']);
    return;
  }
  add([], files, paths, log);
}
// A translated path may only carry a name. Never guess between copies or
// silently choose a file when the search could not check every location.
function confirmMatches(choices) {
  const dialog = $('#matches'), list = $('#matches-list'), use = $('#use-matches');
  const rows = [...new Map(choices.flatMap(c => c.matches.map(m => [m.path, m]))).values()];
  list.innerHTML = rows.map((m, i) => `<label>
    <input type="checkbox" value="${i}" ${rows.length === 1 ? 'checked' : ''}>
    <span><b>${esc(name(m.path))}</b><small>${esc(locationLabel(parentDir(m.path)))}</small></span>
    <small>${size(m.size)}</small></label>`).join('');
  list.scrollTop = 0;
  const selected = () => [...list.querySelectorAll('input:checked')].map(el => rows[Number(el.value)].path);
  list.onchange = () => {
    const count = selected().length;
    use.disabled = !count;
    use.textContent = count ? `添加 ${count} 个视频` : '添加所选';
  };
  list.onchange();
  return new Promise(resolve => {
    let result = [];
    use.onclick = () => { result = selected(); dialog.close(); };
    dialog.addEventListener('close', () => resolve(result), {once:true});
    dialog.showModal();
  });
}

function add(paths, files = [], nas = [], log) {
  const before = new Set(state.jobs.map(j => j.id));
  write(files.length ? '正在上传…' : nas.length ? '正在检查 NAS 文件…' : `正在读取 0 / ${paths.length}…`, async () => {
    const errors = [], choices = [];
    for (let i = 0; i < nas.length; i += 20) {
      const result = await api('resolve', {files: nas.slice(i, i + 20), debug: !!log});
      log?.note(`后端匹配 · 第 ${i+1} 至 ${Math.min(i+20,nas.length)} 项`);
      for (const trace of result.trace || []) log?.note(trace);
      if (result.errors?.length) log?.note('未匹配 ' + result.errors.length + ' 项。');
      log?.paths('匹配到的应用路径', (result.paths || []).map(locationLabel));
      paths.push(...(result.paths || []));
      choices.push(...(result.choices || []));
      errors.push(...(result.errors || []));
    }
    if (choices.length) {
      log?.note('需要确认原片的项目数 · ' + choices.length);
      const confirmed = await confirmMatches(choices);
      if (!confirmed.length) log?.note('已跳过原片确认。');
      paths.push(...confirmed);
    }
    if (files.length) {
      const result = await upload(files);
      paths.push(...result.paths);
      errors.push(...result.errors);
    }
    paths = [...new Set(paths)];
    log?.paths('已提交的队列路径', paths.map(locationLabel));
    if (paths.length + state.jobs.length > 200) throw new Error('队列最多保留 200 个输出，请减少所选视频数量。');
    const step = 2; // Each file probe may take up to 20 seconds.
    for (let i = 0; i < paths.length; i += step) {
      const result = await api('add', {paths: paths.slice(i, i + step), dest, options: batch});
      errors.push(...(result.errors || []));
      $('#status').textContent = `正在读取 ${Math.min(i + step, paths.length)} / ${paths.length}…`;
    }
    return errors;
  }, errors => {
    log?.note('已加入队列 ' + state.jobs.filter(j => !before.has(j.id) && paths.includes(j.src)).length + ' 项，导入错误 ' + errors.length + ' 项。');
    selectedID = '';
    mobileSettings(false);
    if (errors.length) message('导入提示', errors);
    requestAnimationFrame(() => {
      const row = [...queue.querySelectorAll('.row')].find(r => !before.has(r.dataset.id));
      row?.scrollIntoView({block: 'nearest'});
    });
  }, log);
}

function select(id) {
  selectedID = id;
  if (id) mobileSettings(true);
  render();
}
function details(job) {
  const m = job.info;
  const p = job.progress;
  message(name(job.src), [
    jobStatus(job), diagnosticText(job.error), diagnosticText(p?.fallback),
    `原片　${locationLabel(job.src)}`,
    `${m.width} × ${m.height} · ${duration(m.duration)} · ${size(m.size)} · ${m.codec.toUpperCase()}` +
      (m.fps ? ` · ${+m.fps.toFixed(3)} fps` : '') + (m.depth ? ` · ${m.depth} 位` : ''),
    `设置　${plan(job.options)} · ${summary(job.options)}`,
    p?.pipeline && `转码方式　${diagnosticText(p.pipeline)}`,
    p?.encoder && `编码器　${diagnosticText(p.encoder)}`,
    job.output ? `输出　${locationLabel(job.output)}` : `输出位置　${locationLabel(job.dest) || '原文件所在文件夹'}`
  ]);
  const diagnostic = job.status === 'failed' && diagnosticText(job.diagnostic);
  if (diagnostic) {
    const section = document.createElement('pre');
    section.className = 'job-diagnostic';
    section.textContent = '失败诊断\n' + diagnostic;
    $('#body').append(section);
  }
}
function download(path, bytes) {
  saveFile(path, bytes, error => message('无法下载', [error]));
}
function removeLocal(file, done) {
  message('删除应用空间副本？', [file.name, '仅删除应用空间内的此文件，不影响本机原片或其他 NAS 目录。删除后无法恢复。'],
    '确认删除', async () => {
      try {
        await api('remove-local', {path: file.path});
        done();
        refresh();
      } catch (error) {
        message('未能删除', [error.message]);
      }
    });
}
function action(action, id = '') {
  const before = new Set(state.jobs.map(j => j.id));
  write(action === 'start' ? '正在检查输出位置…' : '正在处理…', async () => {
    // ACLs can change after the picker closes. Check a fresh queue in both
    // directions and leave final write authorization to the service.
    if (action === 'start') {
      const latest = await api('state');
      if (latest.jobs.some(j => blocked(j, latest.roots))) return {denied: true};
    }
    return api('action', {action, id});
  }, result => {
    if (result.denied) {
      if (!state.jobs.some(j => blocked(j, state.roots))) {
        notice('输出权限或队列已发生变化，请核对后再次开始转码。');
        return;
      }
      permissionWarning = true;
      requestAnimationFrame(() => $('[data-pick="dest"]').focus());
      return;
    }
    if (action === 'duplicate') {
      const copy = state.jobs.find(j => !before.has(j.id) && pending(j));
      if (copy) {
        selectedID = copy.id;
        mobileSettings(true);
      }
    }
    if (action === 'start') mobileSettings(false);
  });
}
queue.addEventListener('click', e => {
  const button = e.target.closest('button[data-action]');
  if (!button || busy) return;
  const id = button.closest('.row').dataset.id;
  const job = state.jobs.find(j => j.id === id);
  const key = button.dataset.action;
  if (key === 'preview') compareQuality(job, false);
  else if (key === 'edit') select(id);
  else if (key === 'details') details(job);
  else if (key === 'download') download(job.output, job.outputSize);
  else if (key === 'cancel' && job.status === 'running') {
    message('取消当前转码？', [name(job.src), '将丢弃当前进度，其他任务继续处理。'], '取消转码', () => action(key, id));
  } else action(key, id);
});
function stopAll() {
  message('停止整个队列？', ['所有正在转码的任务将丢弃进度，等待中的任务会回到待转码状态。已导出的文件保留。'],
    '停止全部', () => action('stop'));
}
$('#stop-all').onclick = stopAll;
$('#start').onclick = () => !supportsParallel() && queueActive() ? stopAll() : action('start');
$('#parallel').onchange = e => {
  const limit = Number(e.target.value);
  if (!supportsParallel() || state.parallel === limit) return;
  write('正在调整并发…', () => api('action', {action: 'parallel', limit}));
};
$('#parallel-help').onclick = () => message('并发转码', [
  '此设置保存在 NAS 上，所有管理员共享。默认关闭，每次转码 1 条。',
  '调高并发会让等待中的任务开始转码。调低不会打断正在转码的任务，等空出名额后再启动下一条。',
  '新添加的视频会先留在待处理列表。点「加入转码」即可继续处理，不影响正在转码的任务。',
  '同时转码多条视频会占用更多 NAS 资源。'
]);
$('#clear').onclick = () => message('清理已结束的任务？',
  ['将移除已完成、失败和已取消的记录。原片和已导出的文件保留。'], '清理记录', () => action('clear'));
$('#queue-tab').onclick = () => mobileSettings(false);
$('#settings-tab').onclick = () => mobileSettings(true);
$('#refresh').onclick = () => refresh(true);
$('#notice button').onclick = () => notice('');
$('#theme').onclick = () => theme(document.documentElement.dataset.theme === 'light' ? 'dark' : 'light');
$('#about').onclick = () => message('Orange Encoder', [
  `UGOS Pro · 界面 ${clientVersion || '开发版'} · 服务 ${state.version || '未连接'}`,
  '文件和转码任务都在 NAS 上处理。浏览器关闭后，已启动的队列会继续运行。',
  '选择视频或添加文件夹。点每个输出旁的调节按钮可单独设置音轨和字幕，点「＋ 版本」为同一原片增加另一种输出。',
  '所有管理员共用队列，最多保留 200 个输出。清理已结束的记录不会删除文件。',
  '在「控制面板 → 关于本机 → 应用 → Orange Encoder」中修改素材目录、输出目录和更多素材目录。保存后重启应用即可生效。',
  '上传到应用空间的文件会在卸载时清空。在「选择视频 → 应用空间」里可下载或删除副本。大型成片建议直接保存到已授权的 NAS 目录。',
  'Orange Encoder · GPL-3.0-only · FFmpeg'
]);
function openPicker(mode, initial) {
  browse(mode, state.roots, dest, 200 - state.jobs.length, mode === 'dest' ? destination : add, download, removeLocal, initial);
}
for (const button of document.querySelectorAll('[data-pick]')) {
  button.onclick = () => openPicker(button.dataset.pick);
}
setupDirectories(roots => {
  // A poll started before the permissions refresh may still contain old roots.
  if (!busy) { ++epoch; schedule(); }
  state.roots = roots;
  render();
  refreshPicker(roots);
}, root => {
  if (!refreshPicker(state.roots, root)) openPicker('videos', root);
});
for (const button of document.querySelectorAll('[data-dismiss]')) button.onclick = () => button.closest('dialog').close();
$('#notice button').textContent = '';
notice('');
for (const el of document.querySelectorAll('[data-icon]')) el.insertAdjacentHTML('afterbegin', icon(el.dataset.icon));
document.addEventListener('visibilitychange', () => { if (!document.hidden) refresh(); });
try { theme(localStorage.getItem('orange-encoder-theme') === 'light' ? 'light' : 'dark'); }
catch { theme('dark'); }
settingsEvents(change, () => select(''), notice, updateEstimates);
for (const dialog of document.querySelectorAll('dialog')) dialog.addEventListener('close', receiveNext);
setupDiagnostics(() => '界面 ' + (clientVersion || '开发版') + ' · 服务 ' + (state.version || '未连接'));
fileInput((files, paths, log) => {
  if (!ready || busy || document.querySelector('dialog[open]')) log?.note('等待应用就绪或对话框关闭后继续导入。');
  inbox.push({files, paths, log});
  receiveNext();
}, error => {
  if ($('#picker').open) $('#picker-info').textContent = error;
  else notice(error);
});
render();
document.documentElement.dataset.started = 'true';
refresh();
