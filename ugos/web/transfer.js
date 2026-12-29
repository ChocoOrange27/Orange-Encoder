// SPDX-License-Identifier: GPL-3.0-only
import { $, api, size } from './ui.js';
import { apiFetch, listenForFiles } from './ugos.js';
import { incoming } from './incoming.js';
import { beginImport } from './debug.js';

const transfer = $('#transfer');
const cancel = $('#cancel-transfer');
const retry = $('#retry-upload');
const meter = $('#transfer progress');
const status = $('#transfer-status');
const chunkSize = 4 * 1024 * 1024;
const extensions = new Set($('#local-files').accept.split(','));
const video = path => extensions.has(path.slice(path.lastIndexOf('.')).toLowerCase());

export function fileInput(receive, warn) {
  const input = $('#local-files');
  const picker = $('#picker');
  let timeout, nativeDrop, last = '', previous = 0;
  function hover(active) {
    clearTimeout(timeout);
    const show = active && !transfer.open && !$('#message').open && !$('#directories').open && (!picker.open || picker.dataset.mode === 'videos');
    document.body.classList.toggle('dragging', show);
    if (show) timeout = setTimeout(() => hover(false), 750);
  }
  function deliver(data, opening, log) {
    hover(false);
    const {files, paths, hint} = incoming(data, video);
    if (!files.length && !paths.length) {
      log?.note('前端没有识别出可导入的视频，未请求后端。');
      if (hint || (!opening && data)) warn('未识别到可添加的视频。请在「选择视频」中浏览已授权的目录，或在绿联文件管理器用「打开方式」选择 Orange Encoder。');
      return false;
    }
    const signature = JSON.stringify([paths.map(p => p.path || p.name).sort(),
      files.map(f => [f.name, f.size, f.lastModified])]);
    if (signature === last && performance.now() - previous < 400) {
      log?.note('短时间内重复收到相同视频，已忽略。');
      return true;
    }
    last = signature;
    previous = performance.now();
    if (!opening && (transfer.open || $('#message').open || $('#directories').open || (picker.open && picker.dataset.mode !== 'videos'))) {
      log?.note('有其他对话框或传输任务，未添加。');
      return true;
    }
    if (paths.length) log?.input('前端识别结果（发往 NAS）', paths);
    if (files.length) log?.note('收到本机文件 ' + files.length + ' 个，浏览器可能只提供文件名。');
    if (picker.open && picker.dataset.mode === 'videos') picker.close();
    receive(files, paths, log);
    return true;
  }
  for (const button of document.querySelectorAll('[data-upload]')) button.onclick = () => input.click();
  input.onchange = () => {
    const files = [...input.files];
    input.value = '';
    if (files.length) deliver(files, false);
  };
  window.addEventListener('dragover', event => {
    event.preventDefault();
    hover(true);
  }, true);
  window.addEventListener('dragleave', event => { if (!event.relatedTarget) hover(false); }, true);
  window.addEventListener('drop', event => {
    event.preventDefault();
    hover(false);
    const dt = event.dataTransfer;
    const log = beginImport('拖入视频');
    if (!dt) { log.note('浏览器未提供 DataTransfer。'); return; }
    const types = [...dt.types].filter(t => /^(?:Files|text\/(?:plain|uri-list)|application\/json)$/i.test(t));
    if (types.length) log.note('浏览器拖放类型 · ' + types.join('、'));
    if (types.includes('text/uri-list')) {
      const uris = dt.getData('text/uri-list').split(/\r?\n/, 100).filter(line => /^file:\/\/\//i.test(line));
      if (uris.length) log.input('浏览器提供的文件 URI', uris);
    }
    const data = dt.files.length ? [...dt.files] : [...dt.types]
      .filter(type => !/html|uri-list|url|token|auth|credential|cookie|password|secret/i.test(type))
      .map(type => dt.getData(type));
    // The SDK handles drop on document and can supply richer metadata than
    // DataTransfer. Keep the native snapshot until its listener has run.
    log.input('浏览器拖放 · 原始数据', data);
    const snapshot = nativeDrop = {data, log};
    setTimeout(() => {
      if (nativeDrop !== snapshot) return;
      nativeDrop = null;
      deliver(snapshot.data, false, snapshot.log);
    }, 0);
  }, true);
  listenForFiles(data => {
    const fallback = nativeDrop;
    nativeDrop = null;
    const log = fallback?.log || beginImport('拖入视频');
    log.input('绿联 dragEnd · 原始数据', data);
    deliver(fallback ? [data, ...fallback.data] : data, false, log);
  }, hover, data => {
    if (data == null) return;
    const log = beginImport('右键打开 · 窗口数据');
    log.input('绿联 listenWindowData · 原始数据', data);
    deliver(data, true, log);
  })
    .catch(() => warn('未能加载绿联文件拖放组件，仍可通过「选择视频」导入。'));
}

function openProgress(title, help) {
  const controller = new AbortController();
  $('#transfer-title').textContent = title;
  $('#transfer-help').textContent = help;
  $('#transfer-name').textContent = '';
  status.textContent = '正在准备…';
  meter.removeAttribute('value');
  cancel.disabled = false;
  retry.hidden = true;
  cancel.onclick = () => {
    cancel.disabled = true;
    status.textContent = '正在取消…';
    controller.abort();
  };
  transfer.oncancel = e => { e.preventDefault(); cancel.click(); };
  transfer.showModal();
  return controller.signal;
}
function progress(sent, total) {
  if (total) meter.value = 100 * sent / total;
  status.textContent = total ? `${size(sent)} / ${size(total)}　${Math.floor(meter.value)}%` : size(sent);
}
async function failure(response) {
  const result = await response.json().catch(() => null);
  return new Error(result?.error || (response.status === 401 || response.status === 403
    ? '请重新登录 UGOS，并确认应用访问权限。' : `传输失败（HTTP ${response.status}）。请检查网络及应用状态。`));
}
async function uploadOne(file, signal) {
  let id = '', offset = 0;
  progress(0, file.size);
  try {
    while (offset < file.size) {
      if (signal.aborted) throw new Error('已取消');
      const end = Math.min(offset + chunkSize, file.size);
      const query = new URLSearchParams({name: file.name, size: file.size, offset, id});
      const request = new AbortController();
      const interrupt = () => request.abort();
      signal.addEventListener('abort', interrupt);
      const timer = setTimeout(interrupt, 120000);
      let next;
      try {
        const response = await apiFetch('./api/upload?' + query, {
          method: 'POST', body: file.slice(offset, end), signal: request.signal
        });
        if (!response.ok) throw await failure(response);
        next = await response.json();
      } finally {
        clearTimeout(timer);
        signal.removeEventListener('abort', interrupt);
      }
      if (!id) id = next.id;
      if (!id || next.id !== id || next.offset !== end) throw new Error('上传进度与 NAS 不一致，请重新上传。');
      offset = end;
      progress(offset, file.size);
      if (end === file.size && next.path) return next.path;
    }
    throw new Error('NAS 未返回已保存的视频，请在应用空间检查。');
  } catch (error) {
    if (id) await api('upload/cancel', {id}).catch(() => {});
    throw error;
  }
}

export async function upload(files) {
  const paths = [], errors = [];
  const signal = openProgress('上传到应用空间', '上传时请保持页面打开。应用空间中的文件会在卸载时清空，建议将大型成片输出到 NAS 目录。');
  try {
    for (const [i, file] of files.entries()) {
      if (signal.aborted) break;
      if (!video(file.name) || !file.size) {
        errors.push(`${file.name} · 文件为空或格式不支持`);
        continue;
      }
      $('#transfer-name').textContent = `${i + 1} / ${files.length}　${file.name}`;
      while (!signal.aborted) {
        try {
          paths.push(await uploadOne(file, signal));
          break;
        } catch (error) {
          if (signal.aborted) break;
          status.textContent = error instanceof TypeError || error.name === 'AbortError'
            ? '上传中断，请检查网络后重试。' : error.message;
          retry.hidden = false;
          await new Promise(resolve => {
            retry.onclick = resolve;
            signal.addEventListener('abort', resolve, {once: true});
          });
          retry.hidden = true;
        }
      }
    }
    if (signal.aborted) errors.push(`已取消上传。${paths.length} 个已上传的视频将保留在应用空间。`);
    return {paths, errors};
  } finally {
    transfer.close();
  }
}

export async function saveFile(path, bytes, report) {
  if (transfer.open) return;
  const name = path.split('/').pop();
  const signal = openProgress('下载到本机', '大文件建议直接输出到 NAS 目录，避免浏览器临时存储不足。');
  $('#transfer-name').textContent = name;
  let writer;
  try {
    // A UGOS iframe may not be allowed to open the native save picker.
    if (window.showSaveFilePicker) {
      try {
        const file = await window.showSaveFilePicker({suggestedName: name});
        writer = await file.createWritable();
      } catch (error) {
        if (error.name === 'AbortError') return;
        if (error.name !== 'SecurityError' && error.name !== 'NotAllowedError') throw error;
      }
    }
    const response = await apiFetch('./api/download?path=' + encodeURIComponent(path), {signal});
    if (!response.ok) throw await failure(response);
    if (/^(text\/html|application\/json)/i.test(response.headers.get('Content-Type') || '')) throw new Error('下载未通过验证，请重新登录 UGOS。');
    const total = Number(response.headers.get('Content-Length')) || bytes;
    let loaded = 0;
    const body = response.body && window.TransformStream ? response.body.pipeThrough(new TransformStream({
      transform(chunk, output) {
        loaded += chunk.byteLength;
        progress(loaded, total);
        output.enqueue(chunk);
      }
    })) : null;
    if (writer && body) {
      await body.pipeTo(writer, {signal});
    } else if (writer) {
      await writer.write(await response.blob());
      await writer.close();
    } else {
      const blob = await (body ? new Response(body) : response).blob();
      if (signal.aborted) return;
      const anchor = document.createElement('a');
      anchor.download = name;
      anchor.href = URL.createObjectURL(blob);
      document.body.appendChild(anchor);
      anchor.click();
      anchor.remove();
      setTimeout(() => URL.revokeObjectURL(anchor.href), 60000);
    }
  } catch (error) {
    if (writer) await writer.abort().catch(() => {});
    if (!signal.aborted) report(error instanceof TypeError ? '下载失败，请检查网络和浏览器存储空间。' : error.message);
  } finally {
    transfer.close();
  }
}
