import http.client
import json
import queue
import re
import subprocess
import sys
import threading

process = subprocess.Popen([sys.argv[1]], stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                           creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
try:
    ready = queue.Queue()
    threading.Thread(target=lambda: ready.put(process.stdout.readline()), daemon=True).start()
    match = re.fullmatch(rb"port=(\d+) token=([0-9a-f]{32})\r?\n", ready.get(timeout=15))
    assert match, "Server did not announce a port and pairing token"
    port = int(match[1])
    token = match[2].decode("ascii")
    def request(method="GET", authorization=None, host=None):
        connection = http.client.HTTPConnection("127.0.0.1", port, timeout=5)
        headers = {} if authorization is None else {"Authorization": authorization}
        if host is not None:
            headers["Host"] = host
        connection.request(method, "/v1/subtitle", headers=headers)
        response = connection.getresponse()
        result = response.status, response.read(), response.getheaders()
        connection.close()
        return result
    assert request()[0] == 401
    assert request(authorization="Bearer wrong")[0] == 401
    assert request(authorization="Bearer " + token, host="example.com")[0] == 403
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
    process.communicate(timeout=10)
