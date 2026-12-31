import { test } from "node:test";
import assert from "node:assert/strict";
import { pathToFileURL } from "node:url";
import path from "node:path";

const listeners = [];
const injected = [];
const messages = [];
const popup = "chrome-extension://test/popup.html";
globalThis.chrome = {
  runtime: { getURL: file => `chrome-extension://test/${file}`, onMessage: { addListener: fn => listeners.push(fn) } },
  tabs: {
    query: async () => [{ id: 7, url: "https://example.com/" }],
    sendMessage: async (id, message) => { messages.push({ id, message }); return { ok: true }; },
  },
  scripting: { executeScript: async options => { injected.push(options); } },
};
globalThis.fetch = async () => new Response(JSON.stringify({
  version: 1, source: "original", translation: "번역", duration_ms: 3000,
}));
await import(pathToFileURL(path.join(process.env.OVERLAYTRANS_EXTENSION_DIR, "background.mjs")));

test("popup can show and hide a cue in the captured active tab", async () => {
  const send = message => new Promise(resolve => {
    assert.equal(listeners[0](message, { url: popup }, resolve), true);
  });
  assert.deepEqual(await send({ type: "show", port: 8765, token: "a".repeat(32) }), { ok: true });
  assert.deepEqual(injected[0], { target: { tabId: 7 }, files: ["reading.js","overlay.js"] });
  assert.equal(messages[0].id, 7);
  assert.equal(messages[0].message.type, "overlaytrans.show");
  assert.equal(messages[0].message.cue.translation, "번역");
  assert.deepEqual(await send({ type: "hide" }), { ok: true });
  assert.equal(messages[1].message.type, "overlaytrans.hide");
});

test("does not accept network requests from page content scripts", () => {
  let responded = false;
  assert.equal(listeners[0]({ type: "show" }, { url: "https://example.com/" }, () => { responded = true; }), undefined);
  assert.equal(responded, false);
});
