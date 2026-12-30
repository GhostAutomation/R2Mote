#!/usr/bin/env node
// Standalone Production PWA Builder (esbuild ESM code-splitting + Tailwind CSS v4 programmatic compiler)
// Works identically with local `node_modules` OR preinstalled `/app/node_modules` in offline sandboxes.

import { execFileSync } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const rootDir = path.resolve(__dirname, '..');
const distDir = path.join(rootDir, 'dist');
const assetsDir = path.join(distDir, 'assets');

function findModuleRoot(pkgName) {
  const candidates = [
    path.join(rootDir, 'node_modules', pkgName),
    path.join('/app/node_modules', pkgName),
  ];
  for (const c of candidates) {
    if (fs.existsSync(c)) return c;
  }
  throw new Error(`Cannot locate package "${pkgName}" in node_modules or /app/node_modules`);
}

function findEsbuildBin() {
  const candidates = [
    path.join(rootDir, 'node_modules', '.bin', 'esbuild'),
    '/app/node_modules/.bin/esbuild',
  ];
  for (const c of candidates) {
    if (fs.existsSync(c)) return c;
  }
  throw new Error('Cannot locate esbuild binary');
}

function copyDirRecursive(src, dest) {
  if (!fs.existsSync(src)) return;
  fs.mkdirSync(dest, { recursive: true });
  for (const entry of fs.readdirSync(src, { withFileTypes: true })) {
    const s = path.join(src, entry.name);
    const d = path.join(dest, entry.name);
    if (entry.isDirectory()) {
      copyDirRecursive(s, d);
    } else {
      fs.copyFileSync(s, d);
    }
  }
}

function collectClassCandidates(dir, outSet) {
  for (const entry of fs.readdirSync(dir, { withFileTypes: true })) {
    const full = path.join(dir, entry.name);
    if (entry.isDirectory()) {
      collectClassCandidates(full, outSet);
    } else if (/\.(tsx?|jsx?|html)$/.test(entry.name)) {
      const content = fs.readFileSync(full, 'utf8');
      const tokens = content.match(/[A-Za-z0-9_:./[\]#%()-]+/g) || [];
      for (const tok of tokens) {
        outSet.add(tok);
      }
    }
  }
}

async function buildTailwindCss() {
  const twDir = findModuleRoot('tailwindcss');
  const twLibUrl = pathToFileURL(path.join(twDir, 'dist', 'lib.mjs')).href;
  const tw = await import(twLibUrl);

  const rawStyles = fs.readFileSync(path.join(rootDir, 'src', 'styles.css'), 'utf8');
  const twIndexCss = fs.readFileSync(path.join(twDir, 'index.css'), 'utf8');

  const compiler = await tw.compile(rawStyles, {
    loadStylesheet: async (id, base) => {
      if (id === 'tailwindcss') {
        return {
          path: path.join(twDir, 'index.css'),
          base: twDir,
          content: twIndexCss,
        };
      }
      const resolved = path.resolve(base || twDir, id);
      return {
        path: resolved,
        base: path.dirname(resolved),
        content: fs.readFileSync(resolved, 'utf8'),
      };
    },
  });

  const candidates = new Set();
  collectClassCandidates(path.join(rootDir, 'src'), candidates);
  for (const tok of fs.readFileSync(path.join(rootDir, 'index.html'), 'utf8').match(/[A-Za-z0-9_:./[\]#%()-]+/g) || []) {
    candidates.add(tok);
  }

  return compiler.build([...candidates]);
}

async function main() {
  if (fs.existsSync(distDir)) {
    fs.rmSync(distDir, { recursive: true, force: true });
  }
  fs.mkdirSync(assetsDir, { recursive: true });

  // 1. Copy public/* PWA assets into dist/
  copyDirRecursive(path.join(rootDir, 'public'), distDir);

  // 2. Compile Tailwind CSS v4 + custom industrial theme
  const compiledCss = await buildTailwindCss();
  const cssPath = path.join(assetsDir, 'app.css');
  fs.writeFileSync(cssPath, compiledCss, 'utf8');

  // 3. Bundle TypeScript + React TSX via esbuild with ESM code-splitting so Showcase3DScene + three lazy-load
  const esbuildBin = findEsbuildBin();
  const hasNpmEsptool = fs.existsSync(path.join(rootDir, 'node_modules', 'esptool-js', 'package.json'));
  const bridgePath = path.join(
    rootDir,
    'src',
    'lib',
    hasNpmEsptool ? 'esptoolBridge.npm.ts' : 'esptoolBridge.builtin.ts'
  );

  const nodePaths = [
    path.join(rootDir, 'node_modules'),
    '/app/node_modules',
  ].filter((p) => fs.existsSync(p));

  execFileSync(
    esbuildBin,
    [
      path.join(rootDir, 'src', 'main.tsx'),
      '--bundle',
      '--splitting',
      '--format=esm',
      '--platform=browser',
      '--target=es2022',
      '--minify',
      '--sourcemap',
      '--define:process.env.NODE_ENV="production"',
      `--alias:@r2mote/esptool-bridge=${bridgePath}`,
      '--loader:.css=empty',
      '--entry-names=app',
      '--chunk-names=chunk-[name]-[hash]',
      `--outdir=${assetsDir}`,
    ],
    {
      cwd: rootDir,
      env: {
        ...process.env,
        NODE_PATH: nodePaths.join(path.delimiter),
      },
      stdio: 'inherit',
    }
  );

  // 4. Emit production dist/index.html linking ./assets/app.css & ./assets/app.js
  const rawHtml = fs.readFileSync(path.join(rootDir, 'index.html'), 'utf8');
  const prodHtml = rawHtml
    .replace(
      '</head>',
      '    <link rel="stylesheet" href="./assets/app.css" />\n  </head>'
    )
    .replace(
      '<script type="module" src="/src/main.tsx"></script>',
      '<script type="module" src="./assets/app.js"></script>'
    );
  fs.writeFileSync(path.join(distDir, 'index.html'), prodHtml, 'utf8');

  const jsFiles = fs
    .readdirSync(assetsDir)
    .filter((n) => n.endsWith('.js'))
    .map((n) => ({ name: n, size: fs.statSync(path.join(assetsDir, n)).size }));
  const cssStat = fs.statSync(cssPath);
  console.log(`[OK] Production code-split bundle written to ${distDir}:`);
  for (const f of jsFiles) {
    console.log(`  - assets/${f.name} : ${(f.size / 1024).toFixed(1)} KB (${f.size.toLocaleString()} B)`);
  }
  console.log(`  - assets/app.css : ${(cssStat.size / 1024).toFixed(1)} KB (${cssStat.size.toLocaleString()} B)`);
}

main().catch((err) => {
  console.error(err);
  process.exit(1);
});
