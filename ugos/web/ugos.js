// SPDX-License-Identifier: GPL-3.0-only
import UGOSCore from './sdk/ugos-core/index.js';
import cloudWindow from './sdk/cloudWindow/index.js';

let ready;
let tokenRequest;

export async function openFileManager() {
  await (ready ||= UGOSCore.init());
  return cloudWindow.useCapacity('openApp', {appId:'com.ugreen.filemgr'}, 8000);
}

export async function listenForFiles(drop, hover, open) {
  await (ready ||= UGOSCore.init());
  cloudWindow.on?.('dragEnter', () => hover(true));
  cloudWindow.on?.('dragOver', () => hover(true));
  cloudWindow.on?.('dragLeave', () => hover(false));
  cloudWindow.on?.('dragEnd', drop);
  cloudWindow.listenWindowData?.(open);
}

async function getToken() {
  try {
    await (ready ||= UGOSCore.init());
  } catch {
    ready = null;
    throw new Error('UGOS 桌面组件初始化失败，请刷新桌面后重新打开应用。');
  }
  let info;
  try {
    info = await cloudWindow.useCapacity('getThirdToken', undefined, 8000);
  } catch (error) {
    const reason = /timeout/i.test(error?.message) ? '获取登录凭据超时' : '无法获取登录凭据';
    throw new Error(reason + '。请使用管理员账户从 UGOS 桌面重新打开应用。');
  }
  if (!info?.third_token) throw new Error('UGOS 未返回登录凭据，请用管理员账户重新登录。');
  return info.third_token;
}

export async function apiFetch(path, options = {}) {
  const url = new URL(path, location.origin + '/');
  if (url.origin !== location.origin || !url.pathname.startsWith('/api/')) {
    throw new Error('应用请求地址无效');
  }
  const headers = new Headers(options.headers);
  headers.set('X-Orange', '1');
  for (let attempt = 0; attempt < 2; attempt++) {
    const current = tokenRequest ||= getToken();
    try {
      headers.set('Ugreen-Ttk', await current);
    } catch (error) {
      if (tokenRequest === current) tokenRequest = null;
      throw error;
    }
    const response = await fetch(url, {...options, headers, cache:'no-store', redirect:'error'});
    if (response.status !== 401 && response.status !== 403) return response;
    if (tokenRequest === current) tokenRequest = null;
    if (attempt) return response;
  }
}
