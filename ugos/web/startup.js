// SPDX-License-Identifier: GPL-3.0-only
// Kept outside the module graph so a missing SDK/bundle still has a visible
// error state. Leave the official SDK's iframe loading handshake untouched.
(() => {
  const version = new URL(document.currentScript.src).pathname.match(/\/v([\d.]+)\//)?.[1];
  const startup = () => {
    if (document.documentElement.dataset.started) return;
    const box = document.getElementById('notice');
    document.getElementById('status').textContent = '页面加载失败';
    document.getElementById('notice-text').textContent =
      'Orange Encoder' + (version ? ' ' + version : '') +
      ' 的界面组件未能加载。请刷新 UGOS 桌面后重新打开，若仍失败，请检查应用是否已更新完整。';
    box.hidden = false;
    box.querySelector('button').textContent = '重新加载';
    box.querySelector('button').onclick = () => location.reload();
  };
  document.querySelector('script[type="module"]').addEventListener('error', startup);
  setTimeout(startup, 10000);
})();
