import http.client
import json
import os
import queue
import re
import subprocess
import sys
import threading
import time

live = len(sys.argv) > 2 and sys.argv[2] == "live"
path = "/v1/live" if live else "/v1/subtitle"
process = subprocess.Popen(sys.argv[1:], env={**os.environ, "OVERLAYTRANS_CAPTION_LOG":"1"}, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                           creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
try:
    ready = queue.Queue()
    threading.Thread(target=lambda: ready.put(process.stdout.readline()), daemon=True).start()
    match = re.fullmatch(rb"port=(\d+) token=([0-9a-f]{32})\r?\n", ready.get(timeout=15))
    assert match, "Server did not announce a port and pairing token"
    port = int(match[1])
    token = match[2].decode("ascii")
    def request(method="GET", authorization=None, host=None, body=None, content_type=None,
                endpoint=path, session=None, events=False, origin=None):
        connection = http.client.HTTPConnection("127.0.0.1", port, timeout=5)
        headers = {} if authorization is None else {"Authorization": authorization}
        if origin:
            headers["Origin"] = origin
        if events:
            headers["X-Overlay-Events"] = "1"
        if host is not None:
            headers["Host"] = host
        if content_type is not None:
            headers["Content-Type"] = content_type
        if session is not None:
            headers["X-Overlay-Session"] = session
        connection.request(method, endpoint, body=body, headers=headers)
        response = connection.getresponse()
        result = response.status, response.read(), response.getheaders()
        connection.close()
        return result
    assert request()[0] == 401
    assert request(authorization="Bearer wrong")[0] == 401
    assert request(authorization="Bearer " + token, host="example.com")[0] == 403
    authorization = "Bearer " + token
    assert request(authorization=authorization, origin="https://example.org")[0] == 403
    assert request(authorization=authorization, origin="chrome-extension://" + "a"*32)[0] in (200, 204)
    if live:
        media_type = "application/octet-stream"
        voiced = b"\x00\x80\xff\x7f" * 800
        quiet = bytes(3200)
        assert request(authorization=authorization)[0] == 204
        assert request("POST", endpoint="/v1/live/start")[0] == 401
        status, body, _ = request("POST", authorization, endpoint="/v1/live/start")
        assert status == 200 and re.fullmatch(rb"[a-f0-9]{32}", body)
        session = body.decode("ascii")
        assert request("POST", authorization, endpoint="/v1/live/start")[0] == 409
        assert request("POST", body=voiced, content_type=media_type)[0] == 401
        assert request("POST", authorization, body=voiced, content_type=media_type)[0] == 409
        assert request("POST", authorization, body=voiced, session=session)[0] == 415

        def frame(data, events=False):
            return request("POST", authorization, body=data, content_type=media_type, session=session, events=events)

        assert frame(b"x")[0] == 400
        assert frame(b"x" * 3201)[0] == 413
        for data in [quiet, quiet, quiet, voiced, voiced, quiet, quiet, quiet, quiet, quiet]:
            assert frame(data)[0] == 204
        for _ in range(40):
            status, body, headers = frame(quiet)
            if status == 200:
                break
            assert status == 204
            time.sleep(0.025)
        assert status == 200
        assert json.loads(body) == {"version": 1, "source": "source",
                                    "translation": "translation", "duration_ms": 900}
        assert request("DELETE", authorization, session=session)[0] == 204
        assert frame(quiet)[0] == 409
        status, body, _ = request("POST", authorization, endpoint="/v1/live/start")
        assert status == 200
        session = body.decode("ascii")
        for _ in range(25):
            assert frame(voiced)[0] == 204
        # Poll with audio frames; the utterance continues while inference runs.
        interim_seen = False
        final_seen = False
        for _ in range(30):
            status, body, _ = frame(quiet, events=True)
            if status == 200:
                cue = json.loads(body)
                source = cue["source"]
                assert cue["session_id"] == session and cue["segment_id"] == 1
                assert cue["start_ms"] == 0 and cue["end_ms"] == 2500
                assert 0 < cue["expires_in_ms"] <= 8000
                assert (cue["status"], cue["revision"]) == (
                    ("partial", 1) if source == "interim" else ("final", 2))
                interim_seen |= source == "interim"
                final_seen |= source == "final"
                if final_seen:
                    break
            else:
                assert status == 204
            time.sleep(0.025)
        assert interim_seen and final_seen
        endpoint = "/v1/live/metrics"
        assert request(endpoint=endpoint)[0] == 401
        assert request(authorization=authorization, endpoint=endpoint)[0] == 409
        status, body, _ = request(authorization=authorization, endpoint=endpoint, session=session)
        assert status == 200
        metrics = json.loads(body)
        assert metrics["stt_ms"]["count"] == 2 and metrics["from_end_ms"]["count"] == 1
        assert metrics["pending_finals"] == metrics["dropped"] == 0
        assert metrics["delivered"] == 2
    else:
        status, body, headers = request(authorization="Bearer " + token)
        assert status == 200
        assert json.loads(body) == {"version": 1, "source": 'quote: "\\\n\t\x01',
                                    "translation": "translation", "duration_ms": 3000}
    assert ("Cache-Control", "no-store") in headers
    assert not any(key.lower() == "access-control-allow-origin" for key, _ in headers)
    assert request(method="OPTIONS")[0] != 200
    print("Loopback authentication, Host validation and JSON escaping passed")
finally:
    process.terminate()
    _, diagnostics = process.communicate(timeout=10)
if live:
    assert b"STT" in diagnostics
    assert all(value not in diagnostics for value in
               (token.encode(), session.encode(), b"Bearer ", b" | ", b"Authorization:"))
