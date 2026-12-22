// Runs the backend tests page in headless Chromium on SwiftShader, on WebGPU and on WebGL 2.
// Usage: node run.mjs [build dir]   (default ../../build/web-tests/tests/web)
// Exit code 0 when every test passed, 1 on a failure, 2 when no WebGPU adapter is available.
import { createServer } from 'node:http';
import { readFile } from 'node:fs/promises';
import { existsSync } from 'node:fs';
import { extname, join, normalize, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { chromium } from 'playwright';

const here = fileURLToPath(new URL('.', import.meta.url));
const dir = resolve(process.argv[2] ?? join(here, '..', '..', 'build', 'web-tests', 'tests', 'web'));
const page = 'plr_webgpu_tests.html';
if (!existsSync(join(dir, page))) {
  console.error(`No ${page} in ${dir}. Build it: cmake --preset web-tests && cmake --build --preset web-tests`);
  process.exit(1);
}

const types = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm', '.data': 'application/octet-stream' };
const server = createServer(async (req, res) => {
  const path = normalize(decodeURIComponent(new URL(req.url, 'http://x').pathname)).replace(/^([/\\])+/, '');
  try {
    const body = await readFile(join(dir, path));
    res.writeHead(200, { 'Content-Type': types[extname(path)] ?? 'application/octet-stream' });
    res.end(body);
  } catch {
    res.writeHead(404).end();
  }
});
await new Promise((ok) => server.listen(0, '127.0.0.1', ok));
const url = `http://127.0.0.1:${server.address().port}/${page}`;

// SwiftShader gives headless Chromium a software WebGPU adapter; no GPU or display is needed.
// Without the Vulkan flags some Chromium versions lose the device on the first canvas frame.
const browser = await chromium.launch({
  args: [
    '--enable-unsafe-webgpu',
    '--use-webgpu-adapter=swiftshader',
    '--enable-features=Vulkan',
    '--use-vulkan=swiftshader',
    '--use-angle=swiftshader',
  ],
});

/** Exit code for one backend; `query` is added to the page's address. */
async function run(name, query) {
  const tab = await browser.newPage();
  tab.on('console', (m) => console.log(`[page] ${m.text()}`));
  tab.on('pageerror', (e) => console.log(`[page error] ${e.message}`));
  await tab.goto(url + query);
  const adapter = name !== 'WebGPU' || await tab.evaluate(async () => !!(navigator.gpu && (await navigator.gpu.requestAdapter())));
  if (!adapter) {
    console.error('No WebGPU adapter in this browser; tests not run.');
    return 2;
  }
  await tab.waitForFunction(() => globalThis.plrTestResult, null, { timeout: 60_000 });
  const { failures } = await tab.evaluate(() => globalThis.plrTestResult);
  for (const f of failures) console.error(`FAIL ${f}`);
  console.log(failures.length ? `${failures.length} ${name} test failure(s)` : `${name} tests passed`);
  await tab.close();
  return failures.length ? 1 : 0;
}

let code = 1;
try {
  const webgpu = await run('WebGPU', '');
  code = (await run('WebGL 2', '?backend=webgl2')) || webgpu;
} catch (e) {
  console.error(`The tests did not finish: ${e.message}`);
} finally {
  await browser.close();
  server.close();
}
process.exit(code);
