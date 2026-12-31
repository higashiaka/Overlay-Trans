// Uploads a checked extension ZIP and submits it for review.
// Approved versions stay staged until someone publishes them in the Developer Dashboard.
import { readFile } from "node:fs/promises";
import { setTimeout as wait } from "node:timers/promises";
import { pathToFileURL } from "node:url";

const names = ["CWS_PUBLISHER_ID", "CWS_ITEM_ID", "CWS_CLIENT_ID", "CWS_CLIENT_SECRET", "CWS_REFRESH_TOKEN"];

export function checkRef(ref, version) {
  if (ref !== `refs/tags/webstore-v${version}` && ref !== "refs/heads/main")
    throw new Error(`Submit from main or from the tag webstore-v${version}.`);
}

export async function submit(zip, env, {request = fetch, log = console.log, delay = 5000} = {}) {
  for (const name of names) if (!env[name]?.trim()) throw new Error(`Missing ${name}`);

  async function call(label, url, options) {
    const response = await request(url, {...options, signal:AbortSignal.timeout(60000)});
    const data = await response.json().catch(() => ({}));
    if (response.ok) return data;
    const message = data.error?.message ?? data.error_description ?? data.error;
    throw new Error(`${label} failed (HTTP ${response.status})${message ? ": " + message : ""}`);
  }

  const token = await call("OAuth token refresh", "https://oauth2.googleapis.com/token", {
    method:"POST",
    body:new URLSearchParams({client_id:env.CWS_CLIENT_ID, client_secret:env.CWS_CLIENT_SECRET,
      refresh_token:env.CWS_REFRESH_TOKEN, grant_type:"refresh_token"})
  });
  if (!token.access_token) throw new Error("OAuth response has no access token.");
  log(`::add-mask::${token.access_token}`);

  const headers = {Authorization:`Bearer ${token.access_token}`};
  const api = "https://chromewebstore.googleapis.com";
  const item = `publishers/${encodeURIComponent(env.CWS_PUBLISHER_ID)}/items/${encodeURIComponent(env.CWS_ITEM_ID)}`;
  let state = (await call("Package upload", `${api}/upload/v2/${item}:upload`,
    {method:"POST", headers:{...headers, "Content-Type":"application/zip"}, body:zip})).uploadState;
  for (let attempt = 0; state === "IN_PROGRESS" && attempt < 30; attempt++) {
    await wait(delay);
    state = (await call("Upload status", `${api}/v2/${item}:fetchStatus`, {headers})).lastAsyncUploadState;
  }
  if (state !== "SUCCEEDED")
    throw new Error(`Package upload did not succeed: ${state ?? "unknown"}. Check the Developer Dashboard.`);

  const result = await call("Review submission", `${api}/v2/${item}:publish`, {
    method:"POST", headers:{...headers, "Content-Type":"application/json"},
    body:JSON.stringify({publishType:"STAGED_PUBLISH"})
  });
  log(`Review submitted. Store state: ${result.state ?? "unknown"}`);
  for (const warning of result.warningInfo?.warnings ?? []) log(`Warning: ${warning.description ?? warning.reason}`);
}

if (process.argv[1] && import.meta.url === pathToFileURL(process.argv[1]).href) {
  const [zip, manifest] = process.argv.slice(2);
  try {
    checkRef(process.env.GITHUB_REF, JSON.parse(await readFile(manifest, "utf8")).version);
    await submit(await readFile(zip), process.env);
  } catch (error) {
    console.error(error.message);
    process.exitCode = 1;
  }
}
