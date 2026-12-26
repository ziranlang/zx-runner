// Exercise the packaged worker in isolation and execute the shipped guest offline.
import assert from "node:assert/strict";
import { execFileSync } from "node:child_process";
import { mkdtempSync, readFileSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import { dirname, join } from "node:path";
import { pathToFileURL } from "node:url";
import { runInNewContext } from "node:vm";

const dir = mkdtempSync(join(tmpdir(), "zx-web-"));
try {
  const page = execFileSync("python3", ["install.py", "--web", dir], {
    encoding: "utf8"
  }).trim();
  const root = dirname(page);
  const read = (file) => readFileSync(join(root, file));
  const scope = "https://localhost/runner/";
  const url = (path) => new URL(path, scope).href;
  const manifest = JSON.parse(read("runner.webmanifest"));
  const listeners = new Map();
  const stored = new Map();
  const cache = {
    async addAll(files) {
      for (const file of files) {
        stored.set(url(file), read(file));
      }
    },
    async match(key) {
      return stored.get(key);
    }
  };
  runInNewContext(read("offline.js").toString(), {
    URL,
    self: {
      registration: { scope },
      addEventListener: (event, handler) => listeners.set(event, handler)
    },
    caches: { open: async () => cache },
    fetch: () => assert.fail("unexpected network access")
  });
  let ready;
  listeners.get("install")({
    waitUntil: (promise) => {
      ready = promise;
    }
  });
  await ready;
  const request = (path, method = "GET") => {
    let response;
    listeners.get("fetch")({
      request: { url: url(path), method },
      respondWith: (p) => {
        response = p;
      }
    });
    return response;
  };
  assert.deepEqual(
    await request(manifest.start_url + "?image=guest.zx"),
    readFileSync(page)
  );
  for (const icon of manifest.icons) {
    assert.deepEqual(await request(icon.src), read(icon.src));
  }
  assert.equal(request("guest.zx"), undefined);
  assert.equal(request("../zx-runner.js"), undefined);
  assert.equal(request("zx-runner.js", "POST"), undefined);
  assert(!Array.from(stored.keys()).some((key) => key.endsWith(".zx")));
  for (const name of [
    "zx-runner.js",
    "zx-runner-guest.js",
    "zx-runner-native-module.mjs",
    "runner.webmanifest"
  ]) {
    assert.deepEqual(await request(name), read(name));
  }
  await WebAssembly.compile(await request("zx-runner.wasm"));
  const { open } = await import(pathToFileURL(join(root, "zx-runner-guest.js")));
  let output = "";
  const session = await open(readFileSync("tests/hello.zx"), (chunk) => {
    output += chunk;
  });
  session.dispose();
  assert.equal(output.trim(), "Hello World");
  console.log("PASS worker routing, cached assets, guest execution and disposal");
} finally {
  rmSync(dir, { recursive: true, force: true });
}
