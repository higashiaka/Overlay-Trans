"""Replay a local WAV through the live HTTP path without storing speech or captions."""
import argparse
import http.client
import json
import re
import subprocess
import time
import wave

parser = argparse.ArgumentParser()
parser.add_argument("exe")
parser.add_argument("model")
parser.add_argument("translation", help="API selector")
parser.add_argument("wav")
parser.add_argument("--repeat", type=int, default=1)
parser.add_argument("--speed", type=float, default=1, help="Replay acceleration for queue stress only")
parser.add_argument("--drain", type=float, default=8)
parser.add_argument("--target", default="Korean")
args = parser.parse_args()
with wave.open(args.wav) as wav:
    if (wav.getnchannels(), wav.getframerate(), wav.getsampwidth()) != (1, 16000, 2):
        parser.error("Expected mono 16 kHz PCM16 WAV")
    frames = wav.getnframes()
if args.speed <= 0 or args.repeat < 1 or not frames or args.drain < 0:
    parser.error("Invalid replay parameters")

proc = subprocess.Popen([args.exe, "live", args.model, args.translation, "ja", args.target, "0"],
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

    headers["X-Overlay-Session"] = send("POST", "/start").decode()
    start = time.monotonic()
    due = start

    def push(data, speed=args.speed):
        global due
        due += 0.1 / speed
        time.sleep(max(0, due - time.monotonic()))
        body = send("POST", data=data)
        if body:
            cue = json.loads(body)
            print(round(time.monotonic() - start, 3), cue.get("segment_id"),
                  cue.get("status"), cue["duration_ms"], flush=True)

    for _ in range(args.repeat):
        with wave.open(args.wav) as wav:
            while data := wav.readframes(1600):
                push(data.ljust(3200, b"\0"))
        for _ in range(5):
            push(bytes(3200))
    for _ in range(round(10 * args.drain)):
        push(bytes(3200), 1)
    client.request("GET", "/v1/live/metrics", headers=headers)
    response = client.getresponse()
    body = response.read()
    if response.status == 200:
        print(body.decode())
    elif response.status != 404:
        raise RuntimeError(f"Metrics: HTTP {response.status}")
    send("DELETE")
    client.close()
finally:
    proc.terminate()
    proc.wait(timeout=10)
