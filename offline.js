// pack.py supplies the exact host assets. Never cache the user's programs.
const legacy = `zx-runner:${self.registration.scope}`;
const prefix = `${legacy}#`;
const cacheName = prefix + build;
self.addEventListener("install", (event) => {
  event.waitUntil(caches.open(cacheName).then((cache) => cache.addAll(assets)));
});
// Let the browser activate only after previous clients have closed. Keep their
// matching JS and Wasm intact until then, even if an update failed to install.
self.addEventListener("activate", (event) => {
  event.waitUntil(
    caches
      .keys()
      .then((names) =>
        Promise.all(
          names
            .filter(
              (name) =>
                name === legacy || (name.startsWith(prefix) && name !== cacheName)
            )
            .map((name) => caches.delete(name))
        )
      )
  );
});
self.addEventListener("fetch", (event) => {
  const url = new URL(event.request.url);
  url.search = "";
  if (
    event.request.method === "GET" &&
    assets.some((asset) => new URL(asset, self.registration.scope).href === url.href)
  ) {
    event.respondWith(
      caches
        .open(cacheName)
        .then(async (cache) => (await cache.match(url.href)) ?? fetch(event.request))
    );
  }
});
