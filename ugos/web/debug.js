// SPDX-License-Identifier: GPL-3.0-only
// Page-local history. Retain extracted path metadata, never a raw SDK object,
// request headers, the clipboard, or a File and its contents.
const entries = [];
const maxRecords = 24;
const maxInput = 16000;
const secret = /token|secret|auth|cookie|password|passwd|credential|signature|headers?|session|accesskey|apikey|url|uri|link|thumbnail|preview|ticket|privatekey/i;
const sensitiveValue = /(?:^|[\s/&#;])(?:bearer\s|(?:[a-z_-]*token|auth|authorization|signature|key|password|ticket|cookie|secret)\s*[:=])/i;
const nameOrPath = /(?:path|name|filename|folder|directory|basename|location|pathlist|file)$/i;
const media = /\.(?:mp4|m4v|mov|3gp|mkv|webm|avi|flv|ts|m2ts|mts|mpg|mpeg|vob|wmv|asf|ogv)$/i;
let sequence = 0, update = () => {};

function unescapePath(text) {
  try { return decodeURIComponent(text); } catch { return text; }
}

// Preserve the exact encoded value when safe. Strip URL queries and fragments,
// including escaped delimiters. Never log a remote URL or credentials.
function pathValue(raw, key) {
  if (raw.length > 8192 || /[\x00-\x1f]/.test(raw)) return '';
  let value = raw;
  let decoded = unescapePath(unescapePath(raw)).trim();
  // A malformed percent escape can defeat decoding of the entire value.
  if (/%(?:23|25|26|2f|3a|3d|3f|40|5c)/i.test(decoded)) return '';
  if (/(?:[a-z][\w+.-]*:)?[\\/]{2}/i.test(decoded.replace(/^file:\/\/\//i, '/'))) return '';
  if (sensitiveValue.test(decoded) || /^(?:data|blob|javascript|https?|ftp|smb):/i.test(decoded)) return '';
  if (/[?#]/.test(decoded)) {
    value = decoded = decoded.split(/[?#]/,1)[0];
  }
  if (!decoded || /[\x00-\x1f]/.test(decoded)) return '';
  if (!nameOrPath.test(key) && !media.test(decoded) && !/^(?:\/|file:\/\/\/|[a-z]:[\\/])/i.test(decoded)) return '';
  return value;
}

export function describePayload(input) {
  const seen = new Set(), lines = [];
  let remaining = maxInput, visits = 1000, cut = false;
  function emit(key, value) {
    const line = key + ' = ' + value;
    if (line.length > remaining) { cut = true; return; }
    lines.push(line);
    remaining -= line.length + 1;
  }
  function walk(item, field = 'data', key = '', depth = 0) {
    if (item == null || cut) return;
    if (depth > 10 || --visits < 0) { cut = true; return; }
    if (typeof item === 'string') {
      if (item.length > 1024 * 1024) { cut = true; return; }
      const text = item.trim();
      const json = /^[[{"]/.test(text) ? text : /^(?:%7b|%5b|%22|%25)/i.test(text) ? unescapePath(unescapePath(text)) : '';
      if (/^[[{"]/.test(json)) {
        try { walk(JSON.parse(json), field, key, depth+1); } catch {}
        return;
      }
      if (/^(?:file_?size|size)$/i.test(key) && /^\d{1,16}$/.test(text)) { emit(field,text); return; }
      const chunks = item.split(/\r?\n/, 101);
      for (const raw of chunks.slice(0,100)) {
        const p = pathValue(raw, chunks.length === 1 ? key : '');
        if (p) emit(field, p);
      }
      if (chunks.length > 100) cut = true;
      return;
    }
    if (typeof item === 'number' && /^(?:size|file_?size)$/i.test(key) && Number.isSafeInteger(item)) {
      emit(field, item);
      return;
    }
    if (typeof item !== 'object' || seen.has(item)) return;
    seen.add(item);
    if (Object.prototype.toString.call(item) === '[object File]') {
      walk(item.name, field+'.name', 'name', depth+1);
      walk(item.size, field+'.size', 'size', depth+1);
      if (item.webkitRelativePath) walk(item.webkitRelativePath,field+'.webkitRelativePath','path',depth+1);
      if (item.path) walk(item.path,field+'.path','path',depth+1);
      return;
    }
    if (Array.isArray(item) || Object.prototype.toString.call(item)==='[object FileList]') {
      for (let i=0; i<Math.min(item.length,200) && !cut; i++) walk(item[i],field+'['+i+']',key,depth+1);
      if (item.length>200) cut = true;
      return;
    }
    const keys=Object.keys(item);
    for (const k of keys.slice(0,100)) {
      if (secret.test(k) || !/^[\w.-]{1,64}$/.test(k)) continue;
      walk(item[k],field+'.'+k,k,depth+1);
      if (cut) break;
    }
    if (keys.length>100) cut=true;
  }
  try { walk(input); } catch { cut=true; }
  if (!lines.length) lines.push('没有收到可显示的文件名或路径');
  if (cut) lines.push('部分字段过长或不可读取，已省略');
  return lines.join('\n');
}

function beginRecord(source) {
  const now = new Date();
  const entry = {title: '#' + (++sequence) + '  ' + source + '  ·  ' +
    now.toLocaleString('zh-CN', {hour12:false}) + '.' + String(now.getMilliseconds()).padStart(3,'0'),
    lines: [], length:0};
  entries.unshift(entry);
  if (entries.length > maxRecords) entries.pop();
  function note(line) {
    if (!entries.includes(entry) || entry.length >= 48000) return;
    if (entry.length + line.length > 48000) {
      entry.lines.push('本次记录过长，后续内容已省略');
      entry.length = 48000;
    } else {
      entry.lines.push(line);
      entry.length += line.length + 1;
    }
    update();
  }
  update();
  return {
    note,
    input(label, payload) {
      note(label + '\n' + describePayload(payload));
    },
    paths(label, values) {
      if (values.length) note(label + '\n' + describePayload(values.map(path => ({path}))));
    }
  };
}

export const beginImport = beginRecord;

// The server returns a short, filtered failure summary. Never serialize the
// whole job, command line, media tags or process output into this report.
export function diagnosticText(value) {
  if (typeof value !== 'string') return '';
  return value.slice(0, 8192).split(/\r?\n/).map(line => {
    const decoded = unescapePath(unescapePath(line));
    if (sensitiveValue.test(decoded) || /[\\/]{2}|[\x00-\x08\x0b-\x1f]|[?&#]\S+=|%(?:23|25|26|2f|3a|3d|3f|40|5c)/i.test(decoded)) {
      return '已省略可能含敏感信息的内容';
    }
    return line;
  }).join('\n').trim();
}

// Keep this separate from the bounded history. Clearing or evicting a log
// must not re-add a still-failed job on the next poll. A retry leaves failed
// status before the same job ID can fail again.
let failedIDs = new Set();
export function trackFailures(jobs, location = path => path) {
  const current = new Set();
  for (const job of jobs) {
    if (job.status !== 'failed' || !job.id || current.has(job.id)) continue;
    current.add(job.id);
    if (failedIDs.has(job.id)) continue;
    const record = beginRecord('转码失败');
    const source = pathValue(location(job.src || ''), 'path');
    const dest = job.dest ? pathValue(location(job.dest), 'path') : '原文件所在文件夹';
    const options = job.options || {};
    const settings = [options.format, options.codec, options.device].filter(v => /^[a-z0-9]{1,12}$/i.test(v || ''));
    record.note([
      source && '原片　' + source,
      dest && '输出位置　' + dest,
      settings.length && '设置　' + settings.join(' / '),
      job.progress?.pipeline && '转码方式　' + diagnosticText(job.progress.pipeline),
      job.progress?.encoder && '编码器　' + diagnosticText(job.progress.encoder),
      job.progress?.fallback && '回退原因　' + diagnosticText(job.progress.fallback),
      diagnosticText(job.error) || '任务未能完成，请检查转码设置和输出位置。',
      diagnosticText(job.diagnostic)
    ].filter(Boolean).join('\n'));
  }
  failedIDs = current;
}

export function historyText() {
  return entries.map(e => [e.title,...e.lines].join('\n')).join('\n\n');
}
export function clearHistory() {
  entries.length=0;
  update();
}

export function setupDiagnostics(versions) {
  const get = id => document.getElementById(id);
  const dialog = get('debug-log'), content = get('debug-content');
  const status = get('debug-status'), copy = get('debug-copy'), save = get('debug-export'), clear = get('debug-clear');
  const report = () => 'Orange Encoder · ' + versions() + '\n\n' + historyText();
  update = () => {
    if (!dialog.open) return;
    copy.disabled = save.disabled = clear.disabled = !entries.length;
    status.textContent = entries.length ? '最近 ' + entries.length + ' 条记录' : '暂无记录';
    content.textContent = entries.length ? report() :
      '从绿联文件管理拖入视频，或右键选择「打开方式 → Orange Encoder」，即可查看导入记录。\n转码失败时，这里也会显示错误原因和诊断信息。';
  };
  get('diagnostics').onclick = () => {
    dialog.showModal();
    update();
    content.scrollTop=0;
  };
  dialog.addEventListener('close',()=>{content.textContent='';});
  clear.onclick = clearHistory;
  copy.onclick = async () => {
    const text = report();
    try {
      await navigator.clipboard.writeText(text);
      status.textContent = '已复制';
    } catch {
      const range = document.createRange();
      range.selectNodeContents(content);
      const selection = window.getSelection();
      selection.removeAllRanges();
      selection.addRange(range);
      let copied=false;
      try { copied=document.execCommand('copy'); } catch {}
      status.textContent = copied ? '已复制' : '已选中，请手动复制';
      if (copied) selection.removeAllRanges();
    }
  };
  save.onclick = () => {
    const a=document.createElement('a');
    a.href=URL.createObjectURL(new Blob(['\ufeff',report()],{type:'text/plain;charset=utf-8'}));
    a.download='Orange-Encoder-debug-'+new Date().toISOString().replace(/\D/g,'').slice(0,14)+'.txt';
    dialog.appendChild(a);
    a.click();
    a.remove();
    setTimeout(()=>URL.revokeObjectURL(a.href),60000);
    status.textContent='已请求导出';
  };
}
