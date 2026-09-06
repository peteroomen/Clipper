import { test } from 'node:test';
import assert from 'node:assert/strict';
import { runAssistant } from '../../src/assistant/client';
import { freshDefaultRig } from '../../src/rig';
const callbacks = { onTextDelta() {}, onToolChips() {}, onNotice() {} };
function reply(events: unknown[], delimiter = '\n\n') {
  return new Response(events.map(event => 'data: ' + JSON.stringify(event) + delimiter).join(''), { status: 200 });
}
test('HTTP 200 SSE errors and incomplete tools reject without changing the rig/history', async () => {
  let edits = 0;
  const controller = { getRig: freshDefaultRig, setAmp() { edits++; } } as any;
  for (const events of [
    [{ type: 'error', error: { type: 'overloaded_error', message: 'Overloaded' } }],
    [{ type: 'content_block_start', index: 0, content_block: { type: 'tool_use', id: 't', name: 'set_amp' } }],
    [{ type: 'message_delta', delta: { stop_reason: 'tool_use' } }],
  ]) {
    globalThis.fetch = async () => reply(events);
    const history: any[] = [];
    await assert.rejects(runAssistant(controller, [], [], history, callbacks));
    assert.deepEqual(history, []);
    assert.equal(edits, 0);
  }
});
test('completed CRLF SSE preserves text and partial failures stay visible through deltas', async () => {
  let text = '';
  const events = [
    { type: 'content_block_start', index: 0, content_block: { type: 'text', text: '' } },
    { type: 'content_block_delta', index: 0, delta: { type: 'text_delta', text: 'Try less gain.' } },
    { type: 'content_block_stop', index: 0 },
    { type: 'message_delta', delta: { stop_reason: 'end_turn' } },
    { type: 'message_stop' },
  ];
  globalThis.fetch = async () => reply(events, '\r\n\r\n');
  const result = await runAssistant({} as any, [], [], [], { ...callbacks, onTextDelta: d => { text += d; } });
  assert.equal(text, 'Try less gain.');
  assert.equal(result.length, 1);
  text = '';
  globalThis.fetch = async () => reply(events.slice(0, 2).concat({ type: 'error', error: { message: 'busy' } } as any));
  await assert.rejects(runAssistant({} as any, [], [], [], { ...callbacks, onTextDelta: d => { text += d; } }), /busy/);
  assert.equal(text, 'Try less gain.');
});
test('cancellation reaches fetch and is reported explicitly', async () => {
  globalThis.fetch = async (_url, init) => {
    assert.ok(init?.signal?.aborted);
    throw new DOMException('aborted', 'AbortError');
  };
  const abort = new AbortController(); abort.abort();
  await assert.rejects(runAssistant({} as any, [], [], [], { ...callbacks, signal: abort.signal }), /Reply stopped/);
});
