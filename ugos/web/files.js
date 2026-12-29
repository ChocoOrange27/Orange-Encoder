// SPDX-License-Identifier: GPL-3.0-only
import { $, escape as esc, api, icon, size } from './ui.js';

const picker = $('#picker');
const explorer = $('#explorer');
const crumbs = $('#crumbs');
const info = $('#picker-info');
const pick = $('#pick');
let revision = 0;
let replaceRoots;

export function refreshPicker(roots, target) {
  if (!picker.open) return false;
  replaceRoots(roots, target);
  return true;
}

// Older services only report the grant itself. A descendant can have a
// different ACL, so leave an unknown subdirectory to the server to validate.
export function directoryWritable(path, roots, reported) {
  return reported ?? roots.find(r => r.path === path)?.writable;
}
export const parentDir = path => path.slice(0, path.lastIndexOf('/'));

// Only server-provided paths are sent back. The visible directory names may
// differ from virtual paths, and are never used to reconstruct a NAS path.
export function browse(mode, roots, dest, available, accept, download, remove, initial) {
  const output = mode === 'dest';
  const folder = mode === 'folder';
  const videos = mode === 'videos';
  const selected = new Set();
  const permissions = new Map();
  let stack = [];
  let entries = [];
  let truncated = false;
  const current = () => stack.at(-1);
  const writable = () => permissions.get(current()?.path);
  const files = () => entries.filter(e => !e.dir);

  $('#picker-title').textContent = output ? '选择输出位置' : folder ? '添加文件夹' : '选择视频';
  picker.dataset.mode = mode;
  $('#upload-zone').hidden = !videos;
  $('#same-folder').hidden = !output;
  $('#same-folder').onclick = () => finish('');
  pick.textContent = output ? '使用此文件夹' : folder ? '添加此文件夹' : '添加';
  picker.showModal();

  function finish(result) {
    ++revision;
    picker.close();
    accept(result);
  }

  function update() {
    const count = folder ? files().length : selected.size;
    const problem = truncated ? '目录太大，仅显示部分内容。' : '';
    pick.disabled = output ? !current() || writable() === false : !count || count > available || (folder && truncated);
    if (output) {
      info.textContent = problem + (!current() ? '请选择可写的文件夹。' :
        writable() === false ? '当前文件夹只读，可进入可写的子文件夹。点击上方当前目录名可重新检查。' :
        '应用到所有待转码版本。同名文件自动编号。');
    } else {
      const readonly = folder ? (writable() === false ? count : 0) :
        [...selected].filter(path => permissions.get(parentDir(path)) === false).length;
      info.textContent = problem + (count > available ? `已选择 ${count} 个视频，队列还可添加 ${available} 个。` :
        folder ? `仅添加当前目录中的 ${count} 个视频，不包含子文件夹。` : `已选择 ${count} 个视频。`) +
        (readonly && !dest ? `${readonly} 个视频所在目录不可写，请在转码前另选输出位置。` : '');
      const all = $('#all-files');
      if (all) {
        const chosen = files().filter(e => selected.has(e.path)).length;
        all.checked = chosen === files().length;
        all.indeterminate = chosen > 0 && !all.checked;
      }
    }
  }
  pick.onclick = () => finish(output ? current().path : folder ? files().map(e => e.path) : [...selected]);

  function render() {
    const local = stack[0]?.local === true;
    $('#grant-help').hidden = !!current() && roots.some(r => !r.local);
    $('#space-help').hidden = !local && !!current();
    $('#library-guide').hidden = $('#grant-help').hidden && $('#space-help').hidden;
    const rows = entries.map((e, i) => {
      const name = `<span class="clip" title="${esc(e.name)}">${esc(e.name)}</span>`;
      if (e.dir) {
        const locked = !current() && (permissions.get(e.path) ?? e.writable) === false;
        const scope = !current() && e.scope && !e.local ? `<small class="root-scope clip">${esc(e.scope)}</small>` : '';
        return `<button class="plain entry" data-index="${i}">${icon('folder')}${name}${scope}
          ${e.local ? '<small>上传与成片</small>' : locked ? '<small>本层只读</small>' : ''}${icon('next')}</button>`;
      }
      if (!videos) return '';
      const label = `<label class="entry"><input type="checkbox" data-index="${i}" ${selected.has(e.path) ? 'checked' : ''}>
        ${icon('video')}${name}<small>${size(e.size)}</small></label>`;
      if (!local || !e.path.startsWith('/@Orange/')) return label;
      return `<div class="local-item">${label}
        <button class="plain" data-save="${i}" aria-label="下载 ${esc(e.name)}" title="下载">${icon('download')}</button>
        <button class="plain" data-remove="${i}" aria-label="删除应用空间副本 ${esc(e.name)}" title="删除应用空间副本">${icon('trash')}</button></div>`;
    }).join('');
    const empty = !current() ? '没有可访问的目录，请检查应用的文件夹权限。'
      : videos && local ? '应用空间中暂无视频。可从本机上传或拖入视频。'
      : videos ? '此处没有可添加的视频或子文件夹。' : '没有子文件夹。';
    explorer.innerHTML = (videos && files().length
      ? `<label class="entry all"><input type="checkbox" id="all-files">全选当前目录的 ${files().length} 个视频</label>` : '')
      + (rows || `<div class="empty">${empty}</div>`);
    update();
  }

  async function enter(path) {
    const requested = ++revision;
    stack = path;
    pick.disabled = true;
    info.textContent = '';
    crumbs.innerHTML = [{name: '全部位置'}, ...stack].map((part, i) =>
      `${i ? icon('next') : ''}<button class="plain clip" data-level="${i}" title="${esc(part.name)}">${esc(part.name)}</button>`).join('');
    crumbs.scrollLeft = crumbs.scrollWidth;
    explorer.innerHTML = '<div class="empty">正在读取目录…</div>';
    explorer.scrollTop = 0;
    try {
      const result = current() ? await api('list?path=' + encodeURIComponent(current().path))
        : {entries: roots.map(r => ({...r, dir: true})), truncated: false};
      if (!picker.open || requested !== revision) return;
      if (current()) permissions.set(current().path, directoryWritable(current().path, roots, result.writable));
      entries = result.entries || [];
      truncated = !!result.truncated;
      render();
    } catch (error) {
      if (!picker.open || requested !== revision) return;
      explorer.innerHTML = `<div class="empty">${esc(error.message)}<button id="reload">重试</button></div>`;
      $('#reload').onclick = () => enter(stack);
    }
  }
  crumbs.onclick = e => {
    const button = e.target.closest('[data-level]');
    if (button) enter(stack.slice(0, +button.dataset.level));
  };
  explorer.onclick = e => {
    const button = e.target.closest('button');
    if (!button) return;
    const {index, save, remove: del} = button.dataset;
    if (index !== undefined) enter([...stack, entries[index]]);
    if (save !== undefined) download(entries[save].path, entries[save].size);
    if (del !== undefined) {
      const file = entries[del];
      remove(file, () => {
        selected.delete(file.path);
        if (picker.open) enter(stack);
      });
    }
  };
  explorer.onchange = e => {
    const toggle = entry => e.target.checked ? selected.add(entry.path) : selected.delete(entry.path);
    if (e.target.id === 'all-files') {
      files().forEach(toggle);
      render();
    } else {
      toggle(entries[e.target.dataset.index]);
      update();
    }
  };
  replaceRoots = (next, target) => {
    roots = next;
    const root = roots.find(r => r.path === stack[0]?.path);
    for (const r of roots) permissions.set(r.path, r.writable);
    enter(target ? [target] : root ? [root, ...stack.slice(1)] : []);
  };
  enter(initial ? [initial] : []);
}
