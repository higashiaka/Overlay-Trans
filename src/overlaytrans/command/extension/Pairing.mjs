import { checkLive, registerLink } from "./client.mjs";

export function parseCode(value) {
  const match = /^(?:port=)?(\d{1,5})(?:\s+token=|[-:\s]+)([a-f0-9]{32})$/i.exec(value.trim());
  if (!match || Number(match[1]) < 1 || Number(match[1]) > 65535)
    throw new Error("서버의 port=… token=… 한 줄을 붙여넣으세요.");
  return { port: Number(match[1]), token: match[2].toLowerCase() };
}

export async function pair(link, auto) {
  const capabilities = await checkLive(link.port, link.token);
  if (auto === undefined) auto = !!(capabilities.profile && capabilities.native);
  if (auto && !capabilities.native) throw new Error("자동 연결을 지원하는 새 서버를 먼저 실행하세요.");
  const stored = await chrome.storage.local.get("auto");
  if (auto || (stored.auto && capabilities.native)) await registerLink(link.port, link.token, auto);
  if (!auto) await chrome.storage.local.remove("resume");
  await chrome.storage.local.set({ auto });
  await chrome.storage.session.set({ link });
  return { ...capabilities, port: link.port, auto };
}

export async function discover() {
  const { auto } = await chrome.storage.local.get("auto");
  if (auto !== false) {
    try {
      const link = await chrome.runtime.sendNativeMessage("com.overlaytrans.connection", {type:"connect"});
      if (link?.port && link?.token) {
        const info = await checkLive(link.port, link.token);
        await chrome.storage.session.set({ link });
        if (auto === undefined) await chrome.storage.local.set({auto:true});
        return { ...link, ...info, auto:true };
      }
    } catch { /* Manual pairing still works if native messaging is unavailable. */ }
  }
  const { link } = await chrome.storage.session.get("link");
  if (!link) return null;
  return { ...link, ...await checkLive(link.port, link.token), auto };
}
