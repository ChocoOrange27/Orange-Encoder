// SPDX-License-Identifier: GPL-3.0-only
import { estimateJob, retainSamples, estimateLabel, estimateChange } from './estimate.js';

// Use the same scope as the edit action. A draft only overrides the active
// control, never the stored options of other versions or the shared queue.
export function queueEstimates(jobs, selectedID = '', hardware = false, draft = undefined) {
  retainSamples(jobs);
  const rows = new Map(), sources = new Set();
  const sum = {original: 0, expected: 0, low: 0, high: 0};
  let count = 0, missing = 0, sampled = 0;
  for (const job of jobs) {
    if (job.status !== 'pending') continue;
    const linked = selectedID ? job.id === selectedID : !job.independent;
    const options = linked && draft ? {...job.options, ...draft} : job.options;
    const part = linked && draft === null ? null : estimateJob(job, options, hardware);
    rows.set(job.id, part);
    if (!linked) continue;
    count++;
    if (!part) {
      missing++;
      continue;
    }
    if (!sources.has(job.src)) sum.original += part.original;
    sources.add(job.src);
    if (part.sampled) sampled++;
    sum.expected += part.expected;
    sum.low += part.low;
    sum.high += part.high;
  }
  return {rows, count, missing, sampled, total: count && !missing ? sum : null};
}

function ratioLabel(percent) {
  if (percent < 0.1) return '<0.1%';
  return percent.toFixed(percent < 10 ? 1 : 0) + '%';
}

function showTotal(box, result, single, field) {
  const {count, total, missing, sampled} = result;
  if (!total) {
    box.removeAttribute('title');
    box.removeAttribute('data-change');
    const reason = !count ? '没有跟随整批的输出，可在单独设置中查看预计大小。'
      : field && !field.validity.valid ? '请输入有效数值以估算大小。'
      : (count > 1 ? missing + ' 个输出暂无法估算，' : '暂无法估算，') +
        (field?.name === 'targetMB' ? '请检查目标大小、片长和音轨设置。' : '请检查媒体信息和音轨设置。');
    if (box.textContent !== reason) box.textContent = reason;
    return;
  }
  const {expected, original, low, high} = total;
  const percent = 100 * expected / original;
  const scope = single ? '预计大小 · 当前版本' : count > 1 ? '预计合计 · ' + count + ' 个输出' : '预计大小';
  const status = sampled ? '<span>' + (sampled === count ? '已试算' : '部分试算') + '</span>' : '';
  const change = estimateChange(total);
  const tone = Math.abs(percent - 100) < .5 ? 'same' : percent > 100 ? 'larger' : 'smaller';
  // When output is larger the bar shows the extra portion beyond the source.
  const share = 100 * Math.min(expected, original) / Math.max(expected, original);
  box.title = (single ? '仅计算当前版本。' : '仅计算跟随整批的待转码输出，同一原片只计一次。') +
    (sampled ? sampled + ' 个输出已参考试编码结果。' : '') +
    '根据媒体信息和编码设置估算，实际大小可能超出参考范围。';
  box.dataset.change = tone;
  const html = `<div class="estimate-heading"><span>${scope}</span>${status}<b>${change}</b></div>
    <div class="estimate-sizes"><span>原片 ${estimateLabel(original)}</span><span aria-hidden="true">→</span><b>约 ${estimateLabel(expected)}</b></div>
    <div class="estimate-track" aria-hidden="true"><div style="width:${share.toFixed(2)}%"></div></div>
    <div class="estimate-foot"><span>占原片 ${ratioLabel(percent).replace('<', '&lt;')}</span><span>参考 ${estimateLabel(low)} – ${estimateLabel(high)}</span></div>`;
  if (box.innerHTML !== html) box.innerHTML = html;
}

export function renderEstimates(jobs, selectedID, hardware) {
  // Read the visible value even on a state poll in the middle of a drag.
  const field = document.querySelector('#settings input:is([type="range"],[type="number"])');
  let draft;
  if (field && (!field.validity.valid || field.value !== field.defaultValue)) {
    draft = field.validity.valid ? {[field.name]: field.valueAsNumber} : null;
  }
  const result = queueEstimates(jobs, selectedID, hardware, draft);
  for (const label of document.querySelectorAll('#cards .row-estimate')) {
    const part = result.rows.get(label.closest('.row').dataset.id);
    label.hidden = !part;
    if (!part) continue;
    const text = (part.sampled ? '试算约 ' : '约 ') + estimateLabel(part.expected);
    if (label.textContent !== text) label.textContent = text;
    label.title = '预计大小 ' + text + ' · ' + estimateChange(part);
    if (part.sampled) {
      const time = new Date(part.sampledAt).toLocaleTimeString('zh-CN', {hour: '2-digit', minute: '2-digit'});
      label.title += '\n' + (part.exact ? '已试算当前画质' : '已参考其他画质的试算结果') + ' · 最近更新 ' + time;
    }
  }
  const box = document.getElementById('estimate');
  if (!box) return;
  box.hidden = !result.rows.size;
  const hint = document.querySelector('.slider p');
  if (hint) hint.hidden = !box.hidden;
  if (!box.hidden) showTotal(box, result, !!selectedID, field);
}
