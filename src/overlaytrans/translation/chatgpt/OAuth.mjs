import { createHash, randomBytes, createPublicKey, verify } from "node:crypto";
import { createServer } from "node:http";
import { once } from "node:events";
import { spawn, spawnSync } from "node:child_process";
import { existsSync } from "node:fs";
import { join } from "node:path";
import { errorDetail } from "./Failure.mjs";

const issuer = "https://auth.openai.com";
export const resource = "https://api.openai.com/v1";
const random = () => randomBytes(32).toString("base64url");
export function ensure(ok, message = "Invalid ChatGPT authorization response") {
  if (!ok) throw new Error(message);
}

export async function request(url, options = {}) {
  const response = await fetch(url, {signal: AbortSignal.timeout(15000), ...options, redirect: "error"});
  if (response.ok) return response;
  const {status} = response;
  let detail = {};
  try { detail = errorDetail(JSON.parse((await response.text()).slice(0, 65536))); }
  catch { /* The status alone still identifies most failures. */ }
  throw Object.assign(new Error(status === 429 ? "ChatGPT limit reached. Manage usage in ChatGPT Settings." :
    "ChatGPT request failed (HTTP " + status + "). Check permissions or sign in again."),
    {...detail, status, retryAfter:Number(response.headers.get("Retry-After")) || undefined});
}

export function callback(params, state, previous) {
  ensure(params.get("state") === state && params.getAll("state").length === 1);
  ensure(!params.has("error") && params.get("code"), "ChatGPT authorization declined");
  const client = params.get("client_id") ?? previous?.client;
  ensure(/^oaiapp_[A-Za-z0-9_-]+$/.test(client) && (!previous || previous.client === client));
  return {client, code: params.get("code")};
}

export function identity(token, keys, client, nonce, previous) {
  const parts = token.split(".");
  ensure(parts.length === 3);
  const decode = value => JSON.parse(Buffer.from(value, "base64url"));
  const header = decode(parts[0]);
  const key = keys.find(k => k.kid === header.kid && k.kty === "RSA");
  ensure(header.alg === "RS256" && header.kid && key);
  ensure(verify("RSA-SHA256", Buffer.from(parts.slice(0, 2).join(".")),
    createPublicKey({key, format: "jwk"}), Buffer.from(parts[2], "base64url")));
  const claims = decode(parts[1]);
  const aud = [claims.aud].flat();
  ensure(claims.iss === issuer && aud.includes(client) && (aud.length === 1 || claims.azp === client)
    && (!claims.azp || claims.azp === client) && claims.nonce === nonce
    && Number.isFinite(claims.exp) && claims.exp > Date.now()/1000
    && (!claims.nbf || claims.nbf <= Date.now()/1000) && typeof claims.sub === "string" && claims.sub
    && (!previous || previous.sub === claims.sub));
  return {sub: claims.sub, email: claims.email};
}

export function credentials(tokens, previous) {
  const scope = tokens.scope ?? previous?.scope;
  ensure(scope?.split(/\s+/).includes("chatgpt.tokens.use.direct"), "ChatGPT plan access was not granted");
  const refresh = tokens.refresh_token || previous?.refresh;
  ensure(tokens.token_type?.toLowerCase() === "bearer" && tokens.access_token && refresh && tokens.expires_in > 0);
  return {scope, refresh, access: tokens.access_token, expires: Date.now() + 1000 * tokens.expires_in};
}

async function exchange(fields) {
  const result = await request(issuer + "/api/accounts/oauth/token",
    {method: "POST", body: new URLSearchParams({...fields, resource})});
  return result.json();
}

export async function refreshSession(profile) {
  const tokens = await exchange({grant_type: "refresh_token", client_id: profile.client, refresh_token: profile.refresh});
  return {...profile, ...credentials(tokens, profile)};
}

export async function revoke(profile) {
  const metadata = await (await request(issuer + "/.well-known/openid-configuration")).json();
  const url = new URL(metadata.revocation_endpoint);
  ensure(url.origin === issuer);
  await request(url, {method: "POST", body: new URLSearchParams({
    token: profile.refresh, token_type_hint: "refresh_token", client_id: profile.client
  })});
}

// Use the system default browser. Where supported, request a separate login window.
// Neither the authorization URL nor the callback is sent to the extension.
function openAuthorization(url, reject) {
  const system = join(process.env.SystemRoot,"System32");
  const choice = spawnSync(join(system,"reg.exe"),["query",
    "HKCU\\Software\\Microsoft\\Windows\\Shell\\Associations\\UrlAssociations\\https\\UserChoice","/v","ProgId"],
    {windowsHide:true,encoding:"utf8",timeout:2000}).stdout ?? "";
  const known = [
    [/\bMSEdgeHTM\b/i,"Microsoft/Edge/Application/msedge.exe"],
    [/\bChromeHTML/i,"Google/Chrome/Application/chrome.exe"],
    [/\bWhaleHTM/i,"Naver/Naver Whale/Application/whale.exe"]
  ].find(([pattern])=>pattern.test(choice));
  if (known) {
    for (const root of [process.env.ProgramFiles,process.env["ProgramFiles(x86)"]]) {
      if (!root || !existsSync(join(root,known[1]))) continue;
      const browser = spawn(join(root,known[1]),["--new-window",url],{stdio:"ignore",detached:true});
      browser.once("error",()=>reject(new Error("Cannot open the default browser")));
      browser.unref();
      return;
    }
  }
  const result = spawnSync(join(system,"rundll32.exe"),["url.dll,FileProtocolHandler",url],
    {windowsHide:true,timeout:10000});
  ensure(result.status===0,"Cannot open the default browser");
}

export async function signIn(host, previous) {
  const state = random(), nonce = random(), verifier = random();
  const server = createServer();
  server.listen(0, "127.0.0.1");
  await once(server, "listening");
  const origin = "http://127.0.0.1:" + server.address().port;
  const redirect_uri = origin + "/auth/callback";
  const query = new URLSearchParams({
    client_id: previous?.client ?? "dynamic_agent_client", ext_agent_host_id: host,
    response_type: "code", redirect_uri, resource, state, nonce,
    scope: "openid profile email offline_access resource.invoke chatgpt.tokens.use.direct",
    code_challenge_method: "S256", code_challenge: createHash("sha256").update(verifier).digest("base64url")
  });
  if (!previous) query.set("agent_name_hint", "Overlay-Trans");
  const url = issuer + "/api/accounts/authorize?" + query;
  let timeout;
  try {
    const {client, code} = await new Promise((resolve, reject) => {
      timeout = setTimeout(() => reject(new Error("Sign-in timed out")), 180000);
      server.on("request", (req, res) => {
        res.setHeader("Cache-Control", "no-store");
        res.setHeader("Referrer-Policy", "no-referrer");
        if (req.method !== "GET" || req.headers.host !== origin.slice(7) || !req.url.startsWith("/auth/callback?"))
          return res.writeHead(404).end();
        const params = new URL(req.url, origin).searchParams;
        if (params.get("state") !== state) return res.writeHead(400).end();
        try {
          resolve(callback(params, state, previous));
          res.end("Return to Overlay-Trans to finish connecting.");
        } catch (error) {
          res.writeHead(400).end("Sign-in cancelled or invalid.");
          reject(error);
        }
      });
      openAuthorization(url,reject);
    });
    const tokens = await exchange({grant_type:"authorization_code", client_id:client, code,
      code_verifier:verifier, redirect_uri});
    const {keys} = await (await request(issuer + "/.well-known/jwks.json")).json();
    return {client, ...identity(tokens.id_token, keys, client, nonce, previous), ...credentials(tokens)};
  } finally {
    clearTimeout(timeout);
    server.close();
    server.closeAllConnections();
  }
}
