// SPDX-License-Identifier: GPL-3.0-only
import { $, escape as esc, api, icon } from './ui.js';
import { openFileManager } from './ugos.js';

// Full NAS locations belong only in this dialog. Browse by the virtual roots
// returned in the same response, never by a label, location or search text.
export function setupDirectories(update, browse) {
  const dialog = $('#directories');
  const search = $('#directory-search');
  const list = $('#directory-list');
  const status = $('#directory-status');
  const refresh = $('#directory-refresh');
  const manager = $('#file-manager');
  let revision = 0, directories = [], source = '';

  function report(text, warning = false) {
    status.textContent = text;
    status.classList.toggle('warning', warning);
  }

  function render() {
    const query = search.value.trim().toLowerCase();
    const rows = directories.map(({folder:f, root}, index) => {
      if (query && ![f.name, f.location, f.scope, f.origin].some(s => s?.toLowerCase().includes(query))) return '';
      const kind = !root ? 'invalid' : f.writable ? 'write' : 'read';
      const permission = !root ? '不可用' : f.writable ? '可读写' : '只读';
      const where = f.local ? '上传与成片 · 卸载时清空' : [f.scope,f.origin].filter(Boolean).join(' · ');
      const issue = f.issue || (!root ? '当前无法浏览，请刷新授权后重试。' : '');
      return `<div class="directory-row ${kind}">
        <div class="directory-info">
          <div class="directory-name">${icon('folder')}<b>${esc(f.name)}</b><small>${permission}</small></div>
          ${where ? `<small>${esc(where)}</small>` : ''}
          ${f.location && !f.local ? `<p>${esc(f.location)}</p>` : ''}
          ${issue ? `<p class="warning">${esc(issue)}</p>` : ''}
        </div>
        <button data-browse="${index}" ${root ? '' : 'disabled'} aria-label="浏览 ${esc(f.name)}">浏览${icon('next')}</button>
      </div>`;
    }).join('');
    const nas = directories.filter(x => !x.folder.local);
    const count = nas.filter(x => x.root).length;
    if (source === 'unavailable') report('系统未响应，暂时无法确认 NAS 授权。请稍后刷新。', true);
    else if (source === 'links') report('系统接口未返回授权清单，当前按系统映射列出目录。', true);
    else if (!nas.length) report('暂无 NAS 目录。已设置权限时，请确认已重启应用，再刷新授权。', true);
    else report(`可浏览 ${count} 个 NAS 目录` + (nas.length > count ? ` · ${nas.length - count} 个不可用` : ''));
    list.innerHTML = rows || `<div class="empty">${query ? '没有匹配的目录，请更换关键词。' : '未找到可浏览的目录。'}</div>`;
    list.scrollTop = 0;
  }

  async function load() {
    const request = ++revision;
    directories = [];
    source = '';
    refresh.disabled = true;
    report('正在读取授权目录…');
    list.replaceChildren();
    try {
      const result = await api('directories');
      if (!dialog.open || request !== revision) return;
      const roots = result.roots || [];
      source = result.source;
      directories = (result.folders || []).map(folder => ({
        folder, root: !folder.issue && roots.find(r => r.path === folder.path)
      }));
      update(roots);
      render();
    } catch (error) {
      if (dialog.open && request === revision) report(error.message + ' 请点「刷新授权」重试。', true);
    } finally {
      if (request === revision) refresh.disabled = false;
    }
  }
  for (const button of document.querySelectorAll('[data-directories]')) {
    button.onclick = () => {
      dialog.showModal();
      load();
    };
  }
  refresh.onclick = load;
  search.oninput = () => { if (source) render(); };
  list.onclick = event => {
    const button = event.target.closest('[data-browse]');
    const root = button && directories[+button.dataset.browse]?.root;
    if (!root) return;
    dialog.close();
    browse(root);
  };
  manager.onclick = async () => {
    const current = revision;
    manager.disabled = true;
    try {
      const result = await openFileManager();
      if (result === false || result instanceof Error || result?.error) throw new Error();
      if (dialog.open && current === revision) dialog.close();
    } catch {
      if (dialog.open && current === revision) report('无法打开文件管理。请从 UGOS 桌面手动打开。', true);
    } finally { manager.disabled = false; }
  };
  dialog.onclose = () => {
    ++revision;
    directories = [];
    search.value = '';
    list.replaceChildren();
    report('');
  };
}
