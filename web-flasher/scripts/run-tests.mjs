#!/usr/bin/env node
// Compiles `tests/suite.ts` + full production TSX/TS modules with `esbuild` and runs under `node`

import { execFileSync } from 'node:child_process';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const rootDir = path.resolve(__dirname, '..');

function findEsbuildBin() {
  const candidates = [
    path.join(rootDir, 'node_modules', '.bin', 'esbuild'),
    '/app/node_modules/.bin/esbuild',
  ];
  for (const c of candidates) {
    if (fs.existsSync(c)) return c;
  }
  throw new Error('Cannot locate esbuild binary in node_modules or /app/node_modules');
}

const nodePaths = [
  path.join(rootDir, 'node_modules'),
  '/app/node_modules',
].filter((p) => fs.existsSync(p));

const tmpDir = fs.mkdtempSync(path.join(os.tmpdir(), 'r2mote-web-tests-'));
const outBundle = path.join(tmpDir, 'suite.cjs');
const bridgePath = path.join(rootDir, 'src', 'lib', 'esptoolBridge.builtin.ts');

try {
  execFileSync(
    findEsbuildBin(),
    [
      path.join(rootDir, 'tests', 'suite.ts'),
      '--bundle',
      '--platform=node',
      '--format=cjs',
      '--target=node22',
      '--loader:.css=empty',
      `--alias:@r2mote/esptool-bridge=${bridgePath}`,
      `--outfile=${outBundle}`,
    ],
    {
      cwd: rootDir,
      env: { ...process.env, NODE_PATH: nodePaths.join(path.delimiter) },
      stdio: 'inherit',
    }
  );

  execFileSync(process.execPath, [outBundle], {
    cwd: rootDir,
    env: { ...process.env, NODE_PATH: nodePaths.join(path.delimiter) },
    stdio: 'inherit',
  });
} finally {
  fs.rmSync(tmpDir, { recursive: true, force: true });
}
