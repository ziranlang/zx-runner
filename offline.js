// pack.py supplies the exact host assets. Never cache the user's programs.
const cacheName = `zx-runner:${self.registration.scope}`;
self.addEventListener("install", (event) => {
  event.waitUntil(caches.open(cacheName).then((cache) => cache.addAll(assets)));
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
