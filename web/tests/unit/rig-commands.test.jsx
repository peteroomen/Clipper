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
    assert.ok(messages.some(m => m.type === 'cab' && m.builtin === AVAILABLE_CABS.indexOf(cabModel)), cabModel);
    await engine.stop();
  }
});
