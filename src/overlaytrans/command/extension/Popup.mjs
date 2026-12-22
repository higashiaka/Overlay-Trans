const form = document.getElementById("connect");
const status = document.getElementById("status");
async function send(type) {
  const buttons = [...document.querySelectorAll("button")];
  buttons.forEach(button => { button.disabled = true; });
  status.textContent = "처리 중…";
  try {
    const response = await chrome.runtime.sendMessage({
      type,
      port: Number(document.getElementById("port").value),
      token: document.getElementById("token").value.trim(),
    });
    if (!response?.ok) throw new Error(response?.error ?? "확장을 다시 열어주세요.");
    status.textContent = type === "show" ? "자막을 표시했습니다." : "자막을 숨겼습니다.";
  } catch (error) {
    status.textContent = error.message;
  } finally {
    buttons.forEach(button => { button.disabled = false; });
  }
}
form.addEventListener("submit", event => { event.preventDefault(); send("show"); });
document.getElementById("hide").addEventListener("click", () => send("hide"));
