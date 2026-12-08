import { fetchSubtitle } from "./client.mjs";

chrome.runtime.onMessage.addListener((message, sender, respond) => {
  if (sender.url !== chrome.runtime.getURL("popup.html")) return;
  if (message.type !== "show" && message.type !== "hide") return;
  (async () => {
    const [tab] = await chrome.tabs.query({ active: true, currentWindow: true });
    if (!tab?.id || !/^https?:/.test(tab.url ?? "")) {
      throw new Error("일반 웹페이지에서 확장을 열어주세요.");
    }
    if (message.type === "hide") {
      // A fresh page may not have the content script yet.
      await chrome.scripting.executeScript({ target: { tabId: tab.id }, files: ["overlay.js"] });
      await chrome.tabs.sendMessage(tab.id, { type: "overlaytrans.hide" });
      return;
    }
    const cue = await fetchSubtitle(message.port, message.token);
    await chrome.scripting.executeScript({ target: { tabId: tab.id }, files: ["overlay.js"] });
    await chrome.tabs.sendMessage(tab.id, { type: "overlaytrans.show", cue });
  })().then(() => respond({ ok: true }), error => respond({ ok: false, error: error.message }));
  return true;
});
