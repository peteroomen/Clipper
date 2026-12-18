export interface PreparedCab {
  partitions: number;
  re: Float64Array;
  im: Float64Array;
}
export class CabCompiler {
  private worker = new Worker('/cab-compiler.js', { type: 'module' });
  private serial = 0;
  private pending = new Map<number, { resolve: (cab: PreparedCab) => void; reject: (error: Error) => void; timer: ReturnType<typeof setTimeout> }>();
  constructor() {
    this.worker.onmessage = ({ data }) => {
      const request = this.pending.get(data.id);
      if (!request) return;
      this.pending.delete(data.id);
      clearTimeout(request.timer);
      if (data.error) request.reject(new Error(data.error));
      else request.resolve(data);
    };
    this.worker.onerror = () => this.dispose(new Error('Cabinet compiler failed. Restart the rig.'));
  }
  compile(sampleRate: number, request: { builtin?: number; samples?: Float32Array }): Promise<PreparedCab> {
    const id = ++this.serial;
    return new Promise((resolve, reject) => {
      const timer = setTimeout(() => {
        this.pending.delete(id);
        reject(new Error('Cabinet preparation timed out.'));
      }, 15_000);
      this.pending.set(id, { resolve, reject, timer });
      this.worker.postMessage({ id, sampleRate, ...request });
    });
  }
  dispose(error = new Error('Cabinet preparation cancelled.')) {
    this.worker.terminate();
    for (const request of this.pending.values()) { clearTimeout(request.timer); request.reject(error); }
    this.pending.clear();
  }
}
