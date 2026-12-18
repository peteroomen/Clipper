// A dedicated Worker, never an AudioWorklet: all allocation/FFT setup stays here.
import createModule from './generated/clipper.js';
const modulePromise = createModule();
self.onmessage = async ({ data }) => {
  let mod, input = 0, compiled = 0;
  try {
    mod = await modulePromise;
    const { id, sampleRate, builtin = 0, samples } = data;
    if (samples && (!(samples instanceof Float32Array) || !samples.length || samples.length > 16384))
      throw new Error('IR must contain 1–16384 samples at the engine rate.');
    if (samples) {
      input = mod._malloc(samples.length * 4);
      mod.HEAPF32.set(samples, input >> 2);
    }
    compiled = mod._cab_compile(sampleRate, builtin, input, samples?.length ?? 0);
    if (!compiled) throw new Error('Invalid cabinet data or unsupported sample rate.');
    const partitions = mod._cab_compiled_partitions(compiled);
    const real = mod._cab_compiled_real(compiled) >> 3;
    const imag = mod._cab_compiled_imag(compiled) >> 3;
    const re = mod.HEAPF64.slice(real, real + partitions * 256);
    const im = mod.HEAPF64.slice(imag, imag + partitions * 256);
    self.postMessage({ id, partitions, re, im }, [re.buffer, im.buffer]);
  } catch (error) {
    self.postMessage({ id: data.id, error: error.message || 'Cabinet preparation failed.' });
  } finally {
    if (compiled) mod._cab_compiled_destroy(compiled);
    if (input) mod._free(input);
  }
};
