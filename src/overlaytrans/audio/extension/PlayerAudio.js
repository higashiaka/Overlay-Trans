// Isolated world, top frame only. No connection token or API credential enters the page.
(() => {
  if (globalThis.overlayTransPlayer || window !== top) return;
  globalThis.overlayTransPlayer = true;
  let current, checking = false, retryAt = 0;
  const request = message => chrome.runtime.sendMessage(message);
  const pageKey = () => location.hostname === "www.youtube.com"
    ? (location.pathname === "/watch" ? new URLSearchParams(location.search).get("v") : /^\/live\//.test(location.pathname) && location.pathname)
    : /^\/[a-zA-Z0-9_]+\/?$/.test(location.pathname) && !/^\/(directory|settings|downloads|search)\/?$/.test(location.pathname) && location.pathname;
  function close(session) {
    if (!session || session !== current) return;
    current = undefined;
    session.processor?.disconnect();
    session.context?.close().catch(()=>{});
    session.stream?.getTracks().forEach(track=>track.stop());
    if (session.id && chrome.runtime?.id)
      void request({type:"player.end",sessionId:session.id}).catch(()=>{});
  }
  async function scan() {
    if (!chrome.runtime?.id) { clearInterval(timer); close(current); return; }
    if (checking) return;
    const key = pageKey();
    const video = key && [...document.querySelectorAll("video")].filter(v=>
      !v.paused && !v.ended && !v.muted && v.volume>0 && v.readyState>=2 &&
      !v.mediaKeys && v.clientWidth>=160 && v.clientHeight>=90)
      .sort((a,b)=>b.clientWidth*b.clientHeight-a.clientWidth*a.clientHeight)[0];
    if (current && (current.key!==key || current.video!==video || current.track?.readyState==="ended"))
      close(current);
    if (current || !video || document.hidden || Date.now()<retryAt || !video.captureStream) return;
    checking = true;
    retryAt = Date.now()+3000;
    try {
      const available = await request({type:"player.probe"});
      if (!available?.ok) return;
      const session = current = {key,video};
      session.stream = video.captureStream();
      session.stream.getVideoTracks().forEach(track=>track.stop());
      session.track = session.stream.getAudioTracks()[0];
      if (!session.track) return close(session);
      const context = session.context = new AudioContext({sampleRate:16000});
      await context.audioWorklet.addModule(chrome.runtime.getURL("pcm-capture.js"));
      if (context.state !== "running")
        await Promise.race([context.resume(),new Promise(resolve=>setTimeout(resolve,600))]);
      if (context.state !== "running") return close(session);
      const result = await request({type:"player.start"});
      if (!result?.sessionId) return close(session);
      session.id = result.sessionId;
      const processor = session.processor = new AudioWorkletNode(context,"pcm-capture");
      processor.port.onmessage = ({data}) => {
        if (session!==current) return;
        if (!chrome.runtime?.id || session.key!==pageKey()) return close(session);
        const pcm = btoa(String.fromCharCode(...new Uint8Array(data)));
        request({type:"player.frame",sessionId:session.id,pcm})
          .then(reply=>{if (!reply?.ok) close(session);},()=>close(session));
      };
      context.createMediaStreamSource(session.stream).connect(processor);
      processor.connect(context.destination);
    } catch { close(current); }
    finally { checking = false; }
  }
  const timer = setInterval(scan,1000);
  addEventListener("pagehide",()=>close(current));
  void scan();
})();
