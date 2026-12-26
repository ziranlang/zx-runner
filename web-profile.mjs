// Capture the compiler's selection immediately before the shared web publisher runs.
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";

const runner = path.dirname(fileURLToPath(import.meta.url));
const sdk = path.dirname(runner);
const [, entry, stage, , directories, natives] = process.argv;
if (
  entry === path.join(sdk, "tools/web/publish.mjs") &&
  process.env.ZIRAN_WEB_RUNNER === "1"
) {
  const output = path.join(runner, "build");
  fs.mkdirSync(output, { recursive: true });
  const { webServices } = await import("../tools/web/services.ts");
  const { decode } = await import("../src/zx/format.ts");
  const { webBindings } = await import("../src/platform/web/execution.ts");
  const image = fs.readFileSync(path.join(stage, "app.zx"));
  const services = JSON.parse(directories);
  const linked = JSON.parse(natives);
  const files = [];
  for (const service of webServices(decode(image, webBindings()), services, true)) {
    if (service.file) {
      files.push(service.file);
    }
    if (service.native) {
      files.push(...service.native.sources, service.native.adapter);
    }
    if (service.c) {
      files.push(...service.c.sources);
    }
  }
  fs.writeFileSync(
    path.join(output, "web-profile.json"),
    JSON.stringify({ services, linked, files: files.filter(Boolean) }).replaceAll(
      sdk + "/",
      ""
    )
  );
  fs.writeFileSync(path.join(output, "web-profile.zx"), image);
}
