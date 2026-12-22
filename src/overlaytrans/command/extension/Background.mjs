import { fetchSubtitle } from "./client.mjs";

chrome.runtime.onMessage.addListener((message, sender, respond) => {
  if (sender.url !== chrome.runtime.getURL("popup.html")) return;
  if (message.type !== "show" && message.type !== "hide") return;
  (async () => {
    const [tab] = await chrome.tabs.query({ active: true, currentWindow: true });
    if (!tab?.id || !/^https?:/.test(tab.url ?? "")) {
      throw new Error("일반 웹페이지에서 확장을 열어주세요.");
    }
    // Capture the document before the network wait. A tab ID survives navigation;
    // a document ID prevents a delayed response from reaching the next page.
    const [injection] = await chrome.scripting.executeScript({
      target: { tabId: tab.id }, files: ["overlay.js"],
    });
    if (!injection?.documentId) throw new Error("페이지를 다시 열고 시도하세요.");
    const target = { documentId: injection.documentId };
    if (message.type === "hide") {
      await chrome.tabs.sendMessage(tab.id, { type: "overlaytrans.hide" }, target);
      return;
    }
    const cue = await fetchSubtitle(message.port, message.token);
    await chrome.tabs.sendMessage(tab.id, { type: "overlaytrans.show", cue }, target);
  })().then(() => respond({ ok: true }), error => respond({ ok: false, error: error.message }));
  return true;
});
