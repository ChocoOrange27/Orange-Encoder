// SPDX-License-Identifier: GPL-3.0-only
import { apiFetch } from './ugos.js';
export const $ = selector => document.querySelector(selector);
export const escape = text => String(text ?? '').replace(/[&<>"']/g, ch =>
  ({'&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;'})[ch]);

const paths = {
  compare: 'M10 4H4v16h6M14 4h6v16h-6M12 2v20M4 16l4-4 2 2M14 12l1-1 5 5',
  access: 'M4 8V5a2 2 0 0 1 2-2h5l3 3h5a2 2 0 0 1 2 2v2M11 20H5a2 2 0 0 1-2-2V9h10M15 16v-2a2.5 2.5 0 0 1 5 0v2M14 16h7v5h-7z',
  log: 'M4 3h16v18H4zM8 8h8M8 12h8M8 16h5',
  upload: 'M12 16V3M6 9l6-6 6 6M3 15v4q0 2 2 2h14q2 0 2-2v-4',
  download: 'M12 3v13M6 10l6 6 6-6M3 15v4q0 2 2 2h14q2 0 2-2v-4',
  plus: 'M12 3v18M3 12h18',
  close: 'm5 5 14 14M19 5 5 19',
  folder: 'M3 19V5a2 2 0 0 1 2-2h5l3 3h6a2 2 0 0 1 2 2v1M3 19l2-9a1.3 1.3 0 0 1 1-1h15a1.4 1.4 0 0 1 1 2l-2 8q0 1-2 1H5q-2 0-2-1Z',
  refresh: 'M3 8a9.5 9.5 0 0 1 16-2l2 3m0-6v6h-6M21 16a9.5 9.5 0 0 1-16 2l-2-3m0 6v-6h6',
  info: 'M22 12A10 10 0 1 1 2 12a10 10 0 1 1 20 0ZM12 11v6M12 7v.5',
  moon: 'M9 2a9 9 0 0 1-5 15A10 10 0 1 0 9 2Z',
  sun: 'M17 12a5 5 0 1 1-10 0 5 5 0 0 1 10 0ZM12 2v2m0 16v2M2 12h2m16 0h2M5 5l1.4 1.4M19 5l-1.4 1.4m0 11.2L19 19M5 19l1.4-1.4',
  trash: 'M2 6h20M5 6l1 14q0 1 1 1h10q1 0 1-1l1-14M9 6V4q0-1 1-1h4q1 0 1 1v2M10 10v7m4-7v7',
  share: 'M2 10 22 2l-8 20-3-9-9-3ZM11 13 22 2',
  video: 'M2 6a2 2 0 0 1 2-2h10a2 2 0 0 1 2 2v12a2 2 0 0 1-2 2H4a2 2 0 0 1-2-2ZM16 10l6-4v12l-6-4',
  audio: 'M3 10v4M8 5v14M13 2v20M18 7v10M22 10v4',
  adjust: 'M2 6h11m5 0h4M2 18h4m5 0h11M18 6a2.5 2.5 0 1 1-5 0 2.5 2.5 0 0 1 5 0ZM11 18a2.5 2.5 0 1 1-5 0 2.5 2.5 0 0 1 5 0Z',
  next: 'm9 5 7 7-7 7',
  down: 'm5 9 7 7 7-7',
  back: 'M20 12H4m8 8-8-8 8-8',
  check: 'm5 12 5 5L20 6',
  play: 'M6 4v16l13-8Z',
  stop: 'M5 5h14v14H5Z',
  version: 'M4 4v9h16m-6-6 6 6-6 6'
};
export function icon(key) {
  const fill = key === 'play' || key === 'stop' ? 'currentColor' : 'none';
  return `<svg aria-hidden="true" class="icon" viewBox="0 0 24 24" fill="${fill}" stroke="currentColor" stroke-width="1.65" stroke-linecap="round" stroke-linejoin="round"><path d="${paths[key]}"/></svg>`;
}

export function size(bytes) {
  if (!bytes) return '0 B';
  const index = Math.min(4, Math.max(0, Math.floor(Math.log(bytes) / Math.log(1000))));
  return `${Number((bytes / (1000 ** index)).toFixed(2))} ${['B','KB','MB','GB','TB'][index]}`;
}

export function duration(seconds) {
  const t = Math.round(seconds);
  const pad = v => String(v).padStart(2, '0');
  return (t >= 3600 ? Math.floor(t / 3600) + ':' : '') + pad(Math.floor(t / 60) % 60) + ':' + pad(t % 60);
}

export async function api(path, data, signal) {
  const headers = {'X-Orange': '1'};
  const controller = new AbortController();
  const init = {headers, cache: 'no-store', signal: controller.signal};
  if (data !== undefined) {
    headers['Content-Type'] = 'application/json';
    init.method = 'POST';
    init.body = JSON.stringify(data);
  }
  const abort = () => controller.abort();
  if (signal?.aborted) abort();
  else signal?.addEventListener('abort', abort, {once:true});
  const timeout = path === 'preview' ? 105000 : path === 'state' ? 12000 : path === 'add' ? 65000 : 30000;
  let timer;
  const deadline = new Promise((_, reject) => {
    timer = setTimeout(() => {
      reject(new Error(path === 'preview' ? '试算超时，请降低分辨率或选择更快的编码速度。' : '连接应用服务超时。请在应用中心检查 Orange Encoder 是否正在运行，然后点右上角刷新。'));
      controller.abort();
    }, timeout);
  });
  try {
    return await Promise.race([request(path, init), deadline]);
  } catch (error) {
    if (error instanceof TypeError || error.name === 'AbortError') {
      throw new Error('无法连接到 NAS，请检查网络和 UGOS 登录状态，然后点右上角刷新。');
    }
    throw error;
  } finally {
    signal?.removeEventListener('abort', abort);
    clearTimeout(timer);
  }
}

async function request(path, init) {
  const response = await apiFetch('./api/' + path, init);
  if (response.status === 401) {
    throw new Error('UGOS 未通过身份验证（401），请重新登录并从桌面打开应用。');
  }
  if (response.status === 403) {
    throw new Error('UGOS 拒绝访问（403），请确认使用管理员账户，并从 UGOS 桌面打开应用。');
  }
  if (response.status >= 500 || response.status === 404 && path === 'state') {
    throw new Error(`应用服务暂不可用（HTTP ${response.status}）。请在应用中心确认 Orange Encoder 已启动，再点右上角刷新。`);
  }
  const body = await response.json().catch(() => null);
  if (!response.ok && body?.error) throw new Error(body.error);
  if (!response.ok || !body || path === 'state' && (!Array.isArray(body.jobs) || !Array.isArray(body.roots))) {
    throw new Error(`应用接口返回异常（HTTP ${response.status}）。请重新登录 UGOS，确认已安装完整版本后再打开应用。`);
  }
  return body;
}
