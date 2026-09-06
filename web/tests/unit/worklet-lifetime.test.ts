import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { runInNewContext } from 'node:vm';

test('removed pedal handles are reset and reused without a render-thread free', () => {
  let Processor: any;
  const source = readFileSync('worklet/clipper-processor.js', 'utf8').replace("import createModule from './clipper.js';", '');
  runInNewContext(source, { AudioWorkletProcessor: class {}, registerProcessor(_name: string, ctor: any) { Processor = ctor; }, console });
  const processor = Object.create(Processor.prototype);
  const calls: string[] = [];
  let handles = 0;
  processor._module = new Proxy({}, { get(_target, name) { return () => { calls.push(String(name)); return ++handles; }; } });
  processor._retiredPedals = new Map(); processor._sr = 48000; processor._oversampling = 4;
  const first = processor._createPedal('first', 'rat', null, true);
  processor._destroyPedal(first);
  const second = processor._createPedal('second', 'rat', null, true);
  assert.equal(second.handle, first.handle);
  assert.equal(second.id, 'second');
  assert.equal(calls.filter(c => c === '_rat_create').length, 1);
  assert.equal(calls.filter(c => c === '_rat_destroy').length, 0);
  assert.equal(calls.filter(c => c === '_rat_reset').length, 1);
});
