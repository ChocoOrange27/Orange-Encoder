// SPDX-License-Identifier: GPL-3.0-only
import test from 'node:test';
import assert from 'node:assert/strict';
import { File } from 'node:buffer';
import { describePayload, beginImport, historyText, clearHistory, trackFailures } from '../web/debug.js';

const alias = '/shared/abcd0123456789ef_示例风景片_4K.mp4';
test('Preserves system path, encoding and original file fields before normalization', () => {
  const name = '示例风景片_4K.mp4';
  const s = describePayload({data:{files:[{path:alias,name,size:7800000000}]}});
  assert.ok(s.includes(alias) && s.includes('data.files[0].path'));
  assert.ok(s.includes(name) && s.includes('7800000000'));
  const encoded = encodeURIComponent(alias);
  assert.ok(describePayload(JSON.stringify({thing:{filePath:encoded}})).includes(encoded));
  assert.ok(describePayload({unknown:{hiddenPath:'/cache/broken.xyz'}}).includes('/cache/broken.xyz'));
  assert.ok(describePayload({files:[new File(['mock'], 'local.mp4')]}).includes('local.mp4'));
});

test('Avoids secrets and unrelated values, including strings in unfamiliar payloads', () => {
  const payload = {files:[{path:alias+'?token=SECRET',name:'safe.mp4'}], accessToken:'/SECRET.mp4',
    headers:{path:'/SECRET.mp4'}, user:'SECRET', Cookie:'SECRET', secret:{path:'/SECRET.mp4'},
    text:'https://user:SECRET@host/token/SECRET.mp4?auth=SECRET', uri:'https://host/SECRET.mp4',
    other:{fullpath:'/private?signature=SECRET',path:encodeURIComponent('/films?token=SECRET')},
    data:['Bearer SECRET.mp4','/nas/access_token=SECRET/file.mp4','/a.mkv#SECRET','file:///tmp/b.mkv?key=SECRET']};
  payload.circular = payload;
  const report = describePayload(payload);
  assert.ok(report.includes(alias));
  assert.ok(!report.includes('SECRET'),report);
  assert.ok(!describePayload({extra: 'private unrelated text'}).includes('private unrelated text'));
});

test('Logs are bounded, independent per import, and never resurrect a cleared entry', () => {
  clearHistory();
  const first = beginImport('右键打开');
  first.input('SDK', {path:alias});
  const next = beginImport('拖入');
  next.input('SDK', {name:'other.mov'});
  first.note('匹配完成');
  const text=historyText();
  assert.ok(text.includes('右键打开') && text.includes('拖入') && text.includes(alias));
  clearHistory();
  first.note('晚到的结果');
  assert.equal(historyText(),'');
  for(let i=0;i<50;i++) beginImport('event-'+i).input('SDK', {path:'/movie/'+i+'.mp4'});
  assert.ok(!historyText().includes('/movie/0.mp4') && historyText().includes('/movie/49.mp4'));
  const huge=describePayload(Array.from({length:4000},()=>({path:'/'+ 'b'.repeat(4100)+'.mp4'})));
  assert.ok(huge.length<25000);
});

test('Rejects remote links with whitespace and encoded separators in malformed paths', () => {
  const links = ['  https://user:SECRET@host/demo.mp4', '%20https%3A%2F%2Fhost%2FSECRET.mp4',
    '/volume/file%xy.mp4%3Ftoken%3DSECRET', '  //user:SECRET@host/demo.mp4',
    '  '+encodeURIComponent(encodeURIComponent('https://host/SECRET.mp4'))];
  const report = describePayload(links.map(path => ({path})));
  assert.ok(!report.includes('SECRET'),report);
  assert.ok(describePayload({path:'/素材/100%完成.mp4'}).includes('/素材/100%完成.mp4'));
});

test('Records failed jobs on first load or transition, once per attempt despite polling and clearing', () => {
  clearHistory();
  trackFailures([]);
  const first = {id:'one',status:'failed',src:alias,dest:'/output',error:'请检查写入权限',
    diagnostic:'写入策略　临时文件\n阶段　创建输出\nFFmpeg · Permission denied'};
  const second = {id:'two',status:'running',src:'/movies/短片.mp4'};
  trackFailures([first,second]);
  const initial = historyText();
  assert.ok(initial.includes('转码失败') && initial.includes(alias) && initial.includes('/output'));
  assert.ok(initial.includes(first.error) && initial.includes(first.diagnostic));
  assert.ok(!initial.includes('短片.mp4'));
  trackFailures([{...first},{...second}]);
  assert.equal(historyText(),initial);
  trackFailures([first,{...second,status:'failed',error:'旧版本错误'}]);
  assert.ok(historyText().includes('旧版本错误'));
  assert.equal(historyText().match(/转码失败/g).length,2);
  clearHistory();
  trackFailures([first,{...second,status:'failed'}]);
  assert.equal(historyText(),'');
  trackFailures([{...first,status:'pending'},second]);
  trackFailures([{...first,status:'running'},second]);
  assert.equal(historyText(),'');
  trackFailures([first,second]);
  assert.equal(historyText().match(/转码失败/g).length,1);
  assert.ok(historyText().includes(first.diagnostic));
});

test('Failures share the history cap without resurfacing and omit credentials and unrelated job metadata', () => {
  clearHistory();
  trackFailures([]);
  const failed = Array.from({length:30},(_,id)=>({id:String(id),status:'failed',src:'/videos/'+id+'.mp4',
    dest:'/dest?key=SECRET', diagnostic:'阶段　编码\nBearer SECRET\nhttps://host/SECRET\nFFmpeg · Invalid argument',
    error:'请重试',info:{title:'SECRET'},options:{format:'mp4',codec:'h264',device:'cpu',key:'SECRET'}}));
  trackFailures(failed);
  const before = historyText();
  assert.equal(before.match(/转码失败/g).length,24);
  assert.ok(before.includes('FFmpeg · Invalid argument') && before.includes('mp4 / h264 / cpu'));
  assert.ok(!before.includes('SECRET'));
  trackFailures(failed);
  assert.equal(historyText(),before);
  beginImport('拖入视频').note('已添加');
  trackFailures(failed);
  assert.ok(historyText().includes('已添加'));
  assert.equal(historyText().match(/转码失败/g).length,23);
});

test('Reports the actual decode and encode devices independently from the requested device', () => {
  clearHistory();
  trackFailures([]);
  const job = {id:'hybrid',status:'failed',src:alias,options:{device:'auto'},
    progress:{pipeline:'CPU 解码 + 核显编码',encoder:'h264_vaapi',fallback:'核显解码不可用'}};
  trackFailures([job]);
  const text = historyText();
  assert.ok(text.includes('CPU 解码 + 核显编码') && text.includes('h264_vaapi'));
  assert.ok(text.includes('核显解码不可用') && !text.includes('已转 CPU'));
  clearHistory();
  trackFailures([{...job,id:'legacy',progress:{encoder:'libx264'}}]);
  assert.ok(historyText().includes('libx264') && !historyText().includes('转码方式'));
  clearHistory();
  trackFailures([{...job,id:'private',progress:{pipeline:'https://host/SECRET',fallback:'Bearer SECRET'}}]);
  assert.ok(!historyText().includes('SECRET'));
});
