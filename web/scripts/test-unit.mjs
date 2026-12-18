import { build } from 'esbuild';
import { createRequire } from 'node:module';
const require = createRequire(import.meta.url);
import { mkdtemp, readdir, rm } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join, resolve } from 'node:path';
import { spawnSync } from 'node:child_process';
const dir = await mkdtemp(join(tmpdir(), 'clipper-unit-'));
try {
  const tests = (await readdir('tests/unit')).filter(f => /\.test\.[jt]sx?$/.test(f));
  for (const file of tests) {
    await build({
      entryPoints: [join('tests/unit', file)], bundle: true, platform: 'node',
      format: 'cjs', outfile: join(dir, file + '.cjs'),
      define: { __BUILD_STAMP__: '"test"' }, loader: { '.css': 'empty' },
      plugins: [{ name: 'visual-child-stubs', setup(b) {
        // Keep React's Node scheduler intact (bundling selects its browser MessageChannel fallback).
        b.onResolve({ filter: /^(react|react-test-renderer)(\/.*)?$/ }, args => ({ path: require.resolve(args.path), external: true }));
        b.onLoad({ filter: /src\/components\/.*\.tsx$/ }, args => {
          const name = args.path.split('/').pop().split('.')[0];
          return { contents: `import React from 'react'; export function ${name}(props) { return React.createElement('stub-${name}', props); }`, loader: 'jsx', resolveDir: resolve('src/components') };
        });
      } }],
    });
  }
  const result = spawnSync(process.execPath, ['--test', ...tests.map(f => join(dir, f + '.cjs'))], { stdio: 'inherit' });
  process.exitCode = result.status ?? 1;
} finally { await rm(dir, { recursive: true, force: true }); }
