// SPDX-License-Identifier: GPL-3.0-only
// Run with node --test ugos/tools/incoming.test.mjs.
import test from 'node:test';
import assert from 'node:assert/strict';
import { File } from 'node:buffer';
import { incoming } from '../web/incoming.js';

const parse = data => incoming(data, s => /\.(?:mp4|mov|mkv)$/i.test(s));
const refs = data => parse(data).paths;
const name = '示例风景片_4K.mp4', size = 1234;
const temporary = 'abcd0123456789ef_' + name;
const path = '/volume1/素材/' + temporary;
const entry = {path, name, size};
const plain = {path:'',name,size:0};

test('UGOS open, packed JSON and metadata retain the alias and original name', () => {
  for (const value of [entry, {data:entry}, {file:entry}, {data:{openFiles:[entry]}},
    {text:JSON.stringify({file:entry})}, {payload:encodeURIComponent(JSON.stringify(entry))},
    {unfamiliar:{nodes:[entry]}}, {file:JSON.stringify(entry)}, {file:encodeURIComponent(JSON.stringify(entry))},
    {path:encodeURIComponent(path),fileName:name,fileSize:String(size)}]) {
    assert.deepEqual(refs(value), [entry]);
  }
});

test('a name, directory, relative path, and multi-selection are distinguished', () => {
  assert.deepEqual(refs(name), [plain]);
  assert.deepEqual(refs({file:name}), [plain]);
  assert.deepEqual(refs({name, size}), [{...plain,size}]);
  assert.deepEqual(refs({path:'/volume1/素材/',file:name, size}), [{path:'/volume1/素材/'+name,name,size}]);
  assert.deepEqual(refs({path:'素材',file:{name, size}}), [{path:'素材/'+name,name,size}]);
  assert.deepEqual(refs({path:'素材/'+temporary, name}), [{path:'素材/'+temporary,name,size:0}]);
  assert.deepEqual(refs({files:[entry,{path:'/volume2/'+name,name,size}]}), [entry,{path:'/volume2/'+name,name,size}]);
  assert.deepEqual(refs({file:'素材/文件.MOV'}), [{path:'素材/文件.MOV',name:'文件.MOV',size:0}]);
  assert.equal(refs({paths:['/one.mp4','/two.mkv','/three.txt']}).length,2);
});

test('native and SDK deliveries merge without creating an extra task', () => {
  for(const values of [[entry, path, temporary, name], [path, entry, path, entry],
    [{files:[entry]}, {text:JSON.stringify(entry)}, name], [name, entry, temporary], [entry, path.slice(1)]]) {
    assert.deepEqual(refs(values), [entry]);
  }
  const f = new File(['mock'],name);
  assert.deepEqual(parse([[f],{files:[f]},name]).files,[f]);
  assert.deepEqual(refs([f,entry]),[]);
});

test('unsafe, unrelated or unsupported values never reach resolve', () => {
  for (const value of ['https://bad.invalid/clip.mp4','file:///a.mp4','//evil/a.mp4','../a.mp4',
    '/foo/../secret.mp4','/foo/%2e%2e/secret.mp4','C:\\video.mp4','C:/video.mp4',
    '/file?token=unsafe.mp4','Bearer secret.mp4','/download/access_token=hidden.mp4',
    '/bad\u0000.mp4','/photo.png','/dir/','/video.mp4?token=private']) {
    assert.deepEqual(refs(value),[]);
    if (value!=='/photo.png' && value!=='/dir/') assert.deepEqual(refs({file:{path:value,name}}),[]);
  }
  for(const value of [{url:'https://bad.invalid/file.mp4',name}, {accessToken:{data:entry}},
    {token:name},{headers:{file:entry}},{custom:'secret.mp4'}]) assert.deepEqual(refs(value), []);
  const cyclic={}; cyclic.child=cyclic;
  assert.deepEqual(refs(cyclic),[]);
  assert.equal(parse({data:{}}).hint,false);
  assert.equal(parse({file:{path:'未识别路径'}}).hint,true);
});
