import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { defineConfig } from 'vite';
import react from '@vitejs/plugin-react';
import tailwindcss from '@tailwindcss/vite';

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const hasInstalledEsptoolJs = fs.existsSync(
  path.resolve(__dirname, 'node_modules/esptool-js/package.json')
);

export default defineConfig({
  base: process.env.GITHUB_PAGES_BASE || './',
  plugins: [react(), tailwindcss()],
  resolve: {
    alias: {
      '@r2mote/esptool-bridge': path.resolve(
        __dirname,
        hasInstalledEsptoolJs
          ? 'src/lib/esptoolBridge.npm.ts'
          : 'src/lib/esptoolBridge.builtin.ts'
      ),
    },
  },
  build: {
    outDir: 'dist',
    sourcemap: true,
    target: 'es2022',
    rollupOptions: {
      output: {
        manualChunks: {
          'three-vendor': ['three'],
        },
      },
    },
  },
});
