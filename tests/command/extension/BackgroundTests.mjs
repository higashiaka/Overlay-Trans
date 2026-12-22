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
    sendMessage: async (id, message, options) => { messages.push({ id, message, options }); return { ok: true }; },
  },
  scripting: { executeScript: async options => { injected.push(options); return [{ documentId: "document-a" }]; } },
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
  assert.deepEqual(injected[0], { target: { tabId: 7 }, files: ["overlay.js"] });
  assert.equal(messages[0].id, 7);
  assert.equal(messages[0].message.type, "overlaytrans.show");
  assert.equal(messages[0].message.cue.translation, "번역");
  assert.deepEqual(messages[0].options, { documentId: "document-a" });
  assert.deepEqual(await send({ type: "hide" }), { ok: true });
  assert.equal(messages[1].message.type, "overlaytrans.hide");
  assert.deepEqual(messages[1].options, { documentId: "document-a" });
});

test("navigation during fetch cannot deliver a cue to the replacement document", async () => {
  const originalFetch = globalThis.fetch;
  const originalSend = chrome.tabs.sendMessage;
  let finishRequest;
  const requested = new Promise(resolve => {
    globalThis.fetch = () => {
      resolve();
      return new Promise(finish => { finishRequest = finish; });
    };
  });
  const deliveries = [];
  let currentDocument = "document-a";
  chrome.tabs.sendMessage = async (id, message, options) => {
    if (options?.documentId && options.documentId !== currentDocument) throw new Error("Document unloaded");
    deliveries.push(message);
  };
  try {
    const pending = new Promise(resolve => listeners[0](
      { type: "show", port: 8765, token: "a".repeat(32) }, { url: popup }, resolve));
    await requested;
    currentDocument = "document-b";
    finishRequest(new Response(JSON.stringify({
      version: 1, source: "old page", translation: "이전 페이지", duration_ms: 3000,
    })));
    assert.deepEqual(await pending, { ok: false, error: "Document unloaded" });
    assert.deepEqual(deliveries, []);
  } finally {
    globalThis.fetch = originalFetch;
    chrome.tabs.sendMessage = originalSend;
  }
});

test("does not accept network requests from page content scripts", () => {
  let responded = false;
  assert.equal(listeners[0]({ type: "show" }, { url: "https://example.com/" }, () => { responded = true; }), undefined);
  assert.equal(responded, false);
});
