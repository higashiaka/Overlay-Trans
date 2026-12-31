"""Replay a local WAV through the live HTTP path without storing speech or captions."""
import argparse
import ctypes
from ctypes import wintypes
import http.client
import json
import re
import subprocess
import time
import wave

parser = argparse.ArgumentParser()
parser.add_argument("exe")
parser.add_argument("model")
parser.add_argument("translation", help="API selector, or stt for recognition only with extension defaults")
parser.add_argument("wav")
parser.add_argument("--repeat", type=int, default=1)
parser.add_argument("--speed", type=float, default=1, help="Replay acceleration for queue stress only")
parser.add_argument("--drain", type=float, default=8)
parser.add_argument("--sample", type=float, default=0, help="Print memory and queue metrics every N seconds")
parser.add_argument("--restart", action="store_true", help="Stop and start the session between repeats")
parser.add_argument("--target", default="Korean")
args = parser.parse_args()
with wave.open(args.wav) as wav:
    if (wav.getnchannels(), wav.getframerate(), wav.getsampwidth()) != (1, 16000, 2):
        parser.error("Expected mono 16 kHz PCM16 WAV")
    frames = wav.getnframes()
if args.speed <= 0 or args.repeat < 1 or not frames or args.drain < 0:
    parser.error("Invalid replay parameters")


class Memory(ctypes.Structure):
    _fields_ = [("size", wintypes.DWORD), ("faults", wintypes.DWORD)] + [
        (name, ctypes.c_size_t) for name in ("peak_working", "working", "peak_paged", "paged",
                                             "peak_nonpaged", "nonpaged", "commit", "peak_commit")]


def memory(process):
    info = Memory(size=ctypes.sizeof(Memory))
    handle = wintypes.HANDLE(int(process._handle))
    if not ctypes.windll.psapi.GetProcessMemoryInfo(handle, ctypes.byref(info), info.size):
        raise ctypes.WinError()
    handles = wintypes.DWORD()
    ctypes.windll.kernel32.GetProcessHandleCount(handle, ctypes.byref(handles))
    return {"working_mib": info.working >> 20, "commit_mib": info.commit >> 20, "handles": handles.value}


selectors = [] if args.translation == "stt" else [args.translation, "ja", args.target]
proc = subprocess.Popen([args.exe, "live", args.model, *selectors, "0"],
                        stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
try:
    match = re.fullmatch(rb"port=(\d+) token=([0-9a-f]{32})\r?\n", proc.stdout.readline())
    if not match:
        raise RuntimeError("Live server startup failed, check model files and device")
    client = http.client.HTTPConnection("127.0.0.1", int(match[1]), timeout=5)
    headers = {"Authorization": "Bearer " + match[2].decode(),
               "Content-Type": "application/octet-stream", "X-Overlay-Events": "1"}

    def send(method, suffix="", data=b""):
        client.request(method, "/v1/live" + suffix, data, headers)
        response = client.getresponse()
        body = response.read()
        if response.status not in (200, 204):
            raise RuntimeError(f"{method} {suffix}: HTTP {response.status}")
        return body

    if args.translation == "stt":
        headers.update({"X-Overlay-Translator": "stt", "X-Overlay-Source": "ja", "X-Overlay-Target": args.target,
                        "X-OT-Limit": "80", "X-OT-Pause": "4", "X-OT-Interim": "0", "X-OT-Adaptive": "1"})

    def begin():
        headers.pop("X-Overlay-Session", None)
        headers["X-Overlay-Session"] = send("POST", "/start").decode()

    def metrics():
        client.request("GET", "/v1/live/metrics", headers=headers)
        response = client.getresponse()
        body = response.read()
        if response.status not in (200, 404):
            raise RuntimeError(f"Metrics: HTTP {response.status}")
        return json.loads(body) if response.status == 200 else None

    begin()
    start = time.monotonic()
    due = start
    sampled = start

    def push(data, speed=args.speed):
        global due, sampled
        due += 0.1 / speed
        time.sleep(max(0, due - time.monotonic()))
        body = send("POST", data=data)
        if body:
            cue = json.loads(body)
            print(round(time.monotonic() - start, 3), cue.get("segment_id"),
                  cue.get("status"), cue["duration_ms"], flush=True)
        if args.sample and time.monotonic() - sampled >= args.sample:
            sampled = time.monotonic()
            print(json.dumps({"at": round(sampled - start), **memory(proc), "metrics": metrics()}), flush=True)

    for index in range(args.repeat):
        if index and args.restart:
            print(json.dumps({"session": index, "metrics": metrics()}), flush=True)
            send("DELETE")
            begin()
            due = time.monotonic()
        with wave.open(args.wav) as wav:
            while data := wav.readframes(1600):
                push(data.ljust(3200, b"\0"))
        for _ in range(5):
            push(bytes(3200))
    for _ in range(round(10 * args.drain)):
        push(bytes(3200), 1)
    if (result := metrics()) is not None:
        print(json.dumps(result), flush=True)
    send("DELETE")
    client.close()
finally:
    proc.terminate()
    proc.wait(timeout=10)
