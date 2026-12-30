import { constants, copyFileSync, existsSync, mkdirSync, readdirSync } from 'node:fs';
import { dirname, join, resolve } from 'node:path';
import { defineConfig } from 'vite';

const developmentDirectories = new Set([
  'node_modules', 'tests', '__pycache__', 'test-results', 'playwright-report', 'coverage',
]);
const sourceExtension = /\.(?:nex|map|ts|tsx|mts|cts|jsx|scss|sass|less|c|cc|cpp|h|hpp|rs|py|pyc|java)$/i;
const developmentFile = /\.(?:log|bak|swp)$|\.(?:spec|test)\.[cm]?js$/i;
const projectFile = /^(?:(?:readme|agents|changelog)(?:\.[^.]+)?|(?:nex(?:-web|-map)?|package(?:-lock)?|npm-shrinkwrap|tsconfig(?:\..+)?)\.json|(?:vite|playwright)\.config\..+|thumbs\.db|desktop\.ini)$/i;

function copyPublicAssets(source, destination, atRoot = true) {
  for (const entry of readdirSync(source, { withFileTypes: true })) {
    const name = entry.name;
    if (name.startsWith('.') && !(atRoot && name === '.well-known' && entry.isDirectory())) continue;
    const input = join(source, name);
    const output = join(destination, name);
    if (entry.isDirectory() && !developmentDirectories.has(name.toLowerCase())) {
      copyPublicAssets(input, output, false);
    } else if (entry.isFile()) {
      if (atRoot && name.toLowerCase() === 'index.html') continue;
      if (sourceExtension.test(name) || developmentFile.test(name) || projectFile.test(name)) continue;
      mkdirSync(dirname(output), { recursive: true });
      copyFileSync(input, output, constants.COPYFILE_EXCL);
    }
  }
}

function productionPublicAssets() {
  let config;
  return {
    name: 'nex-production-public-assets',
    apply: 'build',
    configResolved(value) { config = value; },
    writeBundle(output) {
      if (config.publicDir && existsSync(config.publicDir)) {
        copyPublicAssets(config.publicDir, resolve(config.root, output.dir ?? config.build.outDir));
      }
    },
  };
}

export default defineConfig(({ mode }) => {
  const debug = mode === 'nex-debug';
  const diagnosticBuild = debug || mode === 'nex-profile';
  return {
    base: process.env.NEX_WEB_RELATIVE_ASSETS === '1' ? './' : '/',
    server: { host: '127.0.0.1' },
    preview: { host: '127.0.0.1' },
    plugins: diagnosticBuild ? [] : [productionPublicAssets()],
    build: {
      target: 'es2020',
      minify: debug ? false : undefined,
      sourcemap: diagnosticBuild,
      copyPublicDir: diagnosticBuild,
    },
  };
});
