// Exercise the packaged worker in isolation and execute the shipped guest offline.
import assert from "node:assert/strict";
import { execFileSync } from "node:child_process";
import { mkdtempSync, readFileSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import { dirname, join } from "node:path";
import { pathToFileURL } from "node:url";
import { runInNewContext } from "node:vm";

import { fileSelection } from "../web.ts";

const opened = [];
const errors = [];
const select = fileSelection(
  (file) => opened.push(file),
  (error) => errors.push(error)
);
const slow = Promise.withResolvers();
const stale = select({ getFile: () => slow.promise });
const picked = new File([""], "picked.zx");
await select(picked);
slow.resolve(new File([""], "late.zx"));
await stale;
const cancelled = Promise.withResolvers();
const pending = select({ getFile: () => cancelled.promise });
await select();
cancelled.reject(Error("stale error"));
await pending;
const denied = Error("permission denied");
await select({
  getFile: async () => {
    throw denied;
  }
});
const direct = new File([""], "direct.zx");
await select({ getFile: async () => direct });
assert.deepEqual(opened, [picked, direct]);
assert.deepEqual(errors, [denied]);
console.log("PASS direct file launches, selection order and cancelled reads");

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
  assert.equal(url(manifest.file_handlers[0].action), url(manifest.start_url));
  assert.deepEqual(manifest.file_handlers[0].accept["application/x-ziran-bundle"], [
    ".zx"
  ]);
  const listeners = new Map();
  const stored = new Map();
  const legacy = `zx-runner:${scope}`;
  const unrelated = `${legacy}other/#unrelated`;
  const names = new Set([legacy, `${legacy}#previous`, unrelated]);
  let active;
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
    caches: {
      open: async (name) => {
        names.add(name);
        active = name;
        return cache;
      },
      keys: async () => [...names],
      delete: async (name) => names.delete(name)
    },
    fetch: () => assert.fail("unexpected network access")
  });
  let ready;
  listeners.get("install")({
    waitUntil: (promise) => {
      ready = promise;
    }
  });
  await ready;
  assert.equal(names.size, 4);
  assert(active.startsWith(`${legacy}#`));
  listeners.get("activate")({
    waitUntil: (promise) => {
      ready = promise;
    }
  });
  await ready;
  assert.deepEqual(names, new Set([unrelated, active]));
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
  const library = await open(readFileSync("tests/library.zx"), () => {});
  assert(library.library);
  assert.deepEqual(library.names, ["add"]);
  assert.equal(await library.call("add", [19, 23]), 42);
  library.dispose();
  await assert.rejects(open(new Uint8Array([0, 1, 2]), () => {}));
  console.log(
    "PASS worker upgrades, offline assets, guest execution, library calls and malformed inputs"
  );
} finally {
  rmSync(dir, { recursive: true, force: true });
}
