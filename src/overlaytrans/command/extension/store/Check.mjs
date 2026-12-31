// Rejects a built extension folder that is not ready for the Chrome Web Store.
import { existsSync, readdirSync, readFileSync, realpathSync } from "node:fs";
import { join } from "node:path";
import { pathToFileURL } from "node:url";

export function check(folder) {
  const manifest = JSON.parse(readFileSync(join(folder, "manifest.json"), "utf8"));
  const problems = [];
  if (!/^\d+(\.\d+){0,3}$/.test(manifest.version)) problems.push("invalid version");
  if (manifest.key) problems.push("development key in manifest");
  if (!manifest.description || manifest.description.length > 132) problems.push("description must be 1 to 132 characters");
  if (!manifest.icons?.["128"]) problems.push("missing 128px icon");
  const files = [...Object.values(manifest.icons ?? {}), manifest.background?.service_worker,
    manifest.action?.default_popup, manifest.options_ui?.page,
    ...(manifest.content_scripts ?? []).flatMap(script => script.js ?? []),
    ...(manifest.web_accessible_resources ?? []).flatMap(entry => entry.resources)].filter(Boolean);
  for (const file of new Set(files)) if (!existsSync(join(folder, file))) problems.push("missing " + file);
  // Local launch presets such as review.json must never be published.
  for (const file of readdirSync(folder, {recursive:true}).map(name => name.replaceAll("\\", "/")))
    if (file !== "manifest.json" && !/\.(m?js|html|css|png)$/.test(file) && file !== "icons")
      problems.push("unexpected " + file);
  if (problems.length) throw new Error("Not ready for the store: " + problems.join(", "));
  return manifest.version;
}

if (process.argv[1] && import.meta.url === pathToFileURL(realpathSync(process.argv[1])).href) {
  try { console.log("Extension", check(process.argv[2]), "is ready to package."); }
  catch (error) { console.error(error.message); process.exitCode = 1; }
}
