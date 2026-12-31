import test from "node:test";
import assert from "node:assert/strict";
import { cpSync, mkdtempSync, rmSync, writeFileSync, readFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { check } from "../../../src/overlaytrans/command/extension/store/Check.mjs";
import { checkRef, submit } from "../../../src/overlaytrans/command/extension/store/Submit.mjs";

const env = {CWS_PUBLISHER_ID:"publisher", CWS_ITEM_ID:"item", CWS_CLIENT_ID:"id", CWS_CLIENT_SECRET:"client-secret",
  CWS_REFRESH_TOKEN:"refresh-secret"};

function store(replies) {
  const calls = [];
  return {calls, request:async (url, options) => {
    calls.push({url, options});
    const [status, body] = replies.shift();
    return Response.json(body, {status});
  }};
}

test("uploads, waits and submits for staged publishing", async () => {
  const {calls, request} = store([[200,{access_token:"access"}], [200,{uploadState:"IN_PROGRESS"}],
    [200,{lastAsyncUploadState:"IN_PROGRESS"}], [200,{lastAsyncUploadState:"SUCCEEDED"}], [200,{state:"PENDING_REVIEW"}]]);
  const log = [];
  await submit(Buffer.from("zip"), env, {request, delay:0, log:line => log.push(line)});
  assert.deepEqual(calls.slice(1).map(call => call.url.replace("https://chromewebstore.googleapis.com", "")), [
    "/upload/v2/publishers/publisher/items/item:upload", "/v2/publishers/publisher/items/item:fetchStatus",
    "/v2/publishers/publisher/items/item:fetchStatus", "/v2/publishers/publisher/items/item:publish"]);
  assert.deepEqual(JSON.parse(calls.at(-1).options.body), {publishType:"STAGED_PUBLISH"});
  assert.equal(log[0], "::add-mask::access");
  assert.ok(!log.join().includes("secret"));
});

test("never submits after a failed upload or without settings", async () => {
  for (const reply of [[200,{uploadState:"FAILED"}], [400,{error:{message:"version"}}]]) {
    const {calls, request} = store([[200,{access_token:"access"}], reply]);
    await assert.rejects(submit(Buffer.from("zip"), env, {request, delay:0, log() {}}), /upload/);
    assert.equal(calls.length, 2);
  }
  const {calls, request} = store([]);
  await assert.rejects(submit(Buffer.from("zip"), {...env, CWS_ITEM_ID:" "}, {request}), /Missing CWS_ITEM_ID/);
  assert.equal(calls.length, 0);
});

test("requires main or a tag matching the manifest version", () => {
  checkRef("refs/heads/main", "2.0.0");
  checkRef("refs/tags/webstore-v2.0.0", "2.0.0");
  for (const ref of ["refs/heads/dev", "refs/tags/webstore-v2.0.1", "refs/tags/v2.0.0", undefined])
    assert.throws(() => checkRef(ref, "2.0.0"));
});

test("accepts the built extension but rejects local presets and keys", {skip:!process.env.OVERLAYTRANS_EXTENSION_DIR}, t => {
  const folder = mkdtempSync(join(tmpdir(), "ot-store-"));
  t.after(() => rmSync(folder, {recursive:true, force:true}));
  cpSync(process.env.OVERLAYTRANS_EXTENSION_DIR, folder, {recursive:true});
  // A developer build folder can contain a launcher preset.
  rmSync(join(folder, "review.json"), {force:true});
  const manifest = JSON.parse(readFileSync(join(folder, "manifest.json"), "utf8"));
  assert.equal(check(folder), manifest.version);
  writeFileSync(join(folder, "review.json"), "{}");
  assert.throws(() => check(folder), /unexpected review.json/);
  rmSync(join(folder, "review.json"));
  writeFileSync(join(folder, "manifest.json"), JSON.stringify({...manifest, key:"development"}));
  assert.throws(() => check(folder), /development key/);
  rmSync(join(folder, "icons", "128.png"));
  assert.throws(() => check(folder), /missing icons\/128.png/);
});
