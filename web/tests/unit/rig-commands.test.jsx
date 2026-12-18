import React from 'react';
import Renderer, { act } from 'react-test-renderer';
import { test } from 'node:test';
import assert from 'node:assert/strict';
import App from '../../src/App';
import { executeTool, TOOLS } from '../../src/assistant/tools';
import { AVAILABLE_AMP_TYPES, AVAILABLE_CABS, freshDefaultRig } from '../../src/rig';
import { AMP_PARAM_ID } from '../../src/params';
import { startEngine } from '../../src/audio';

globalThis.window = {};
globalThis.document = { documentElement: { removeAttribute() {}, setAttribute() {} } };
globalThis.localStorage = { getItem() { return null; }, setItem() {} };
globalThis.Worker = class {
  postMessage({ id, builtin }) { queueMicrotask(() => this.onmessage({ data: { id, partitions: 1, re: new Float64Array(256).fill(builtin ?? 0), im: new Float64Array(256) } })); }
  terminate() {}
};

test('actual App controller preserves batched edits and reports accepted capabilities', () => {
  let app;
  act(() => { app = Renderer.create(<App />); });
  const controller = app.root.findByType('stub-Chat').props.controller;
  try {
    act(() => {
      for (const type of AVAILABLE_AMP_TYPES) {
        assert.ok(JSON.parse(executeTool(controller, 'set_amp', { type }).content).applied);
        assert.equal(controller.getRig().amp.type, type);
      }
      for (const cab of AVAILABLE_CABS) {
        assert.ok(JSON.parse(executeTool(controller, 'set_cab', { cab }).content).applied);
        assert.equal(controller.getRig().amp.cabModel, cab);
      }
      const first = JSON.parse(executeTool(controller, 'add_pedal', { type: 'ts' }).content);
      executeTool(controller, 'add_pedal', { type: 'delay' });
      assert.deepEqual(controller.getRig().pedals.map(p => p.type), ['rat', 'ts', 'delay']);
      executeTool(controller, 'set_param', { unit: 'pedal', pedal: 1, param: 'drive', value: 0.23 });
      assert.equal(controller.getRig().pedals[1].params.distortion, 0.23);
      controller.setParam('amp', 'champVolume', 0.17);
      controller.addPedal('eq');
      assert.equal(controller.getRig().amp.params.champVolume, 0.17);
      controller.movePedal(1, 3);
      assert.equal(controller.getRig().pedals[3].type, 'ts');
      controller.removePedal(3);
      assert.deepEqual(controller.getRig().pedals.map(p => p.type), ['rat', 'delay', 'eq']);
      assert.ok(first.applied);
    });
    const before = controller.getRig();
    assert.ok(JSON.parse(executeTool(controller, 'set_amp', { type: 'unknown' }).content).error);
    assert.ok(JSON.parse(executeTool(controller, 'set_cab', { cab: 'unknown' }).content).error);
    assert.equal(controller.getRig(), before);
    assert.deepEqual(TOOLS.find(t => t.name === 'set_cab').input_schema.properties.cab.enum, AVAILABLE_CABS);
    const inert = { ...controller, setAmp() {} };
    assert.ok(JSON.parse(executeTool(inert, 'set_amp', { type: 'clean120' }).content).error);
  } finally { act(() => app.unmount()); }
});

test('actual startup sends every saved amp parameter and all builtin cabinets', async () => {
  const messages = [];
  globalThis.AudioContext = class {
    sampleRate = 48000; destination = {}; audioWorklet = { addModule: async () => {} };
    async resume() {} async close() {}
  };
  globalThis.AudioWorkletNode = class {
    constructor() { this.port = { postMessage: d => messages.push(d) }; queueMicrotask(() => this.port.onmessage({ data: { type: 'ready' } })); }
    connect() { return this; } disconnect() {}
  };
  globalThis.OscillatorNode = class { start() {} stop() {} connect(n) { return n; } disconnect() {} };
  const r = freshDefaultRig();
  for (const cabModel of AVAILABLE_CABS) {
    messages.length = 0;
    const engine = await startEngine({ source: 'test', inputTrim: r.input.trim, pedals: r.pedals, amp: r.amp.params, ampType: 'champ', ampEngaged: true, cabModel, oversampling: 4 });
    for (const [name, id] of Object.entries(AMP_PARAM_ID)) {
      assert.ok(messages.some(m => m.type === 'param' && m.unit === 'amp' && m.id === id && m.value === r.amp.params[name]), name);
    }
    assert.ok(messages.some(m => m.type === 'cabPrepared' && m.re[0] === AVAILABLE_CABS.indexOf(cabModel)), cabModel);
    await engine.stop();
  }
});

test('failed audio starts close resources and late microphone permission is cancelled', async () => {
  const contexts = [];
  let failModule = false;
  globalThis.AudioContext = class {
    sampleRate = 48000; destination = {}; state = 'running';
    audioWorklet = { addModule: async () => { if (failModule) throw Error('module failed'); } };
    constructor() { contexts.push(this); }
    async resume() {} async close() { this.state = 'closed'; }
    createMediaStreamSource() { return { connect(n) { return n; }, disconnect() {} }; }
  };
  const r = freshDefaultRig();
  const opts = { source: 'live', inputTrim: r.input.trim, pedals: r.pedals, amp: r.amp.params, ampType: 'champ', ampEngaged: true, cabModel: 'tweed8', oversampling: 4 };
  Object.defineProperty(globalThis, 'navigator', { configurable: true, value: { mediaDevices: { getUserMedia: async () => { throw Error('permission denied'); } } } });
  await assert.rejects(startEngine(opts), /permission denied/);
  assert.equal(contexts.at(-1).state, 'closed');
  failModule = true;
  await assert.rejects(startEngine(opts), /module failed/);
  assert.equal(contexts.at(-1).state, 'closed');
  failModule = false;
  let resolvePermission;
  navigator.mediaDevices.getUserMedia = () => new Promise(resolve => { resolvePermission = resolve; });
  const abort = new AbortController();
  const pending = startEngine({ ...opts, signal: abort.signal });
  while (!resolvePermission) await new Promise(resolve => setTimeout(resolve, 0));
  abort.abort();
  let stopped = 0;
  resolvePermission({ getTracks() { return [{ stop() { stopped++; } }]; } });
  await assert.rejects(pending, /cancelled/);
  assert.equal(stopped, 1);
  assert.equal(contexts.at(-1).state, 'closed');
});

test('double Start creates one engine and reconciles edits made during startup', async () => {
  let resumes = 0, resume;
  const messages = [];
  globalThis.AudioContext = class {
    sampleRate = 48000; destination = {}; state = 'running'; audioWorklet = { addModule: async () => {} };
    resume() { resumes++; return new Promise(resolve => { resume = resolve; }); }
    async close() { this.state = 'closed'; }
    createMediaStreamSource() { return { connect(n) { return n; }, disconnect() {} }; }
  };
  navigator.mediaDevices.getUserMedia = async () => ({ getTracks: () => [] });
  globalThis.AudioWorkletNode = class {
    constructor() { this.port = { postMessage: d => messages.push(d) }; queueMicrotask(() => this.port.onmessage({ data: { type: 'ready' } })); }
    connect() { return this; } disconnect() {}
  };
  let app;
  act(() => { app = Renderer.create(<App />); });
  const start = app.root.findAllByType('button').find(b => b.children.includes('Start audio')).props.onClick;
  const controller = app.root.findByType('stub-Chat').props.controller;
  await act(async () => {
    const first = start(); const second = start();
    assert.equal(resumes, 1);
    controller.setAmp('champ'); controller.setParam('amp', 'champVolume', 0.17);
    resume(); await Promise.all([first, second]);
  });
  assert.ok(messages.some(m => m.type === 'ampModel' && m.model === 7));
  assert.ok(messages.some(m => m.type === 'param' && m.id === 17 && m.value === 0.17));
  act(() => app.unmount());
});
