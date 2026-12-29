// SPDX-License-Identifier: GPL-3.0-only
// UGOS provides a File for a local upload, but NAS selections are metadata.
// Send only video candidates. The service must resolve them inside its grants.
const pathKeys = ['path', 'fullPath', 'fullpath', 'filePath', 'filepath', 'file_path', 'full_path', 'nasPath', 'realPath', 'sourcePath', 'originalPath'];
const nameKeys = ['originalName', 'originName', 'fileName', 'filename', 'file_name', 'name'];
const container = /^(?:data|payload|dragData|paths|filePaths|file|files|fileList|items|list|text|text\/plain|application\/json|selection|openFiles|selectedFiles|nodes|videos?)$/i;
const privateKey = /token|secret|authorization|cookie|password|credential|signature|headers?|session|accesskey|url|uri|link|thumbnail/i;
const base = path => path.slice(path.lastIndexOf('/') + 1);
const alias = (a, b) => a === b || (/^[a-f\d]{16}_/i.test(a) && a.slice(17) === b);
const field = (obj, keys) => keys.map(key => obj[key]).find(s => typeof s === 'string' && s.trim());

function decode(text) {
  let result = text.trim();
  // Some clients serialize the entire JSON payload, others escape path fields.
  for (let i = 0; i < 2 && /%[\da-f]{2}/i.test(result); i++) {
    try { result = decodeURIComponent(result); } catch { break; }
  }
  return result;
}

function safe(text) {
  return text && text.length <= 4096 && !/[:\\\x00-\x1f?<>]|\/\/|(?:^|\/)\.{1,2}(?:\/|$)/.test(text)
    && !/(?:^|[\s/&#;])(?:bearer\s|(?:[a-z_-]*token|auth|authorization|signature|key|password)=)/i.test(text);
}

function bytes(value) {
  if (typeof value !== 'string' && typeof value !== 'number') return 0;
  const n = Number(value);
  return Number.isSafeInteger(n) && n > 0 ? n : 0;
}

export function incoming(payload, isVideo) {
  const files = new Map(), refs = new Map(), seen = new Set();
  let budget = 4000, hint = false;

  function candidate(path, name = '', size = 0) {
    if (path && !safe(path)) return;
    if (name && (!safe(name) || name.includes('/') || !isVideo(name))) name = '';
    if (path && !isVideo(path)) {
      if (!name) return;
      path = path.replace(/\/$/, '') + '/' + name;
    }
    if (!name) name = base(path);
    if (!isVideo(name) || path.length > 4096) return;
    if (path === name) path = '';
    const key = path.replace(/^\//, '') || name;
    const prior = refs.get(key);
    // Keep the complete path, including any UGOS-generated prefix. Prefer
    // the separate original name over the basename of a temporary alias.
    if (prior) {
      if (path.startsWith('/')) prior.path = path;
      if (name !== base(path)) prior.name = name;
      prior.size ||= size;
    } else refs.set(key, {path, name, size});
  }

  function visit(item, depth = 0, parent = '', allowString = true) {
    if (!item || --budget < 0 || depth > 10 || files.size + refs.size > 200) return;
    if (typeof item === 'string') {
      if (item.length > 1024 * 1024) return;
      const text = /^[[{"]/.test(item.trim()) ? item.trim() : decode(item);
      if (/^[[{"]/.test(text)) {
        try { visit(JSON.parse(text), depth + 1, parent); } catch {}
      } else if (allowString) {
        for (const line of text.split(/\r?\n/, 201)) {
          const raw = line.trim();
          if (!isVideo(raw) || !safe(raw)) continue;
          if (parent && !raw.includes('/')) candidate(parent, raw);
          else candidate(raw);
        }
      }
      return;
    }
    if (typeof item !== 'object' || seen.has(item)) return;
    seen.add(item);
    // Files can be created in another same-origin frame.
    const tag = Object.prototype.toString.call(item);
    if (tag === '[object File]' && typeof item.slice === 'function') {
      files.set(JSON.stringify([item.name, item.size, item.lastModified]), item);
      return;
    }
    if (Array.isArray(item) || tag === '[object FileList]') {
      for (let i = 0; i < Math.min(item.length, 201); i++) visit(item[i], depth + 1, parent);
      return;
    }
    const path = field(item, pathKeys);
    const rawFile = typeof item.file === 'string' ? decode(item.file) : '';
    const file = /^[[{"]/.test(rawFile) ? '' : rawFile;
    const name = field(item, nameKeys);
    const address = file.includes('/') ? file : decode(path || parent);
    const title = name ? decode(name) : file.includes('/') ? '' : file;
    if (path || file || name) {
      hint ||= !!(path || file || isVideo(title));
      if (address && !safe(address)) return;
      if (!address && (item.url || item.uri || item.href || item.link || item.downloadUrl)) return;
      candidate(address, title, bytes(item.size ?? item.fileSize ?? item.file_size));
    }
    const folder = address && !isVideo(address) ? address : '';
    // Recurse through unfamiliar wrappers, but never forward the wrappers,
    // unrelated string fields, URLs or credentials to the application API.
    for (const key of Object.keys(item).slice(0, 128)) {
      if ((pathKeys.includes(key) && typeof item[key] === 'string') || nameKeys.includes(key) ||
          privateKey.test(key) || (key === 'file' && file)) continue;
      visit(item[key], depth + 1, folder, container.test(key));
    }
  }

  visit(payload);
  const candidates = [...refs.values()];
  const paths = candidates.filter(v => v.path);
  for (const ref of candidates) {
    if (ref.path) continue;
    const matching = paths.filter(v => alias(v.name, ref.name) || alias(ref.name, v.name) || base(v.path) === ref.name);
    if (!matching.length) paths.push(ref);
    else if (matching.length === 1) {
      matching[0].size ||= ref.size;
      if (matching[0].path && alias(matching[0].name, ref.name)) matching[0].name = ref.name;
    }
  }
  // Native files already contain their own bytes. Never reinterpret text
  // alongside one as permission to import a second NAS copy.
  return {files:[...files.values()], paths:files.size ? [] : paths, hint};
}
