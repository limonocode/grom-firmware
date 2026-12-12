"""Exercise the actual C wire code against the in-process ASGI mock gateway."""
import json
import math
import os
import struct
import subprocess
import sys

from starlette.testclient import TestClient

from grokboard.app import create_app
from grokboard.config import Config
from grokboard.gateway.opus import Encoder, Decoder

ORIGIN = "https://board.example.org"
OTA = "/xiaozhi/ota/"
DEVICE = {"Device-Id": "c-test", "Client-Id": "c-client", "Protocol-Version": "1"}


def exercise(client, proc):
    profile = "zhengchen-1.54tft-wifi" if "square" in sys.argv else "sp-esp32-s3-1.28-box"
    metadata = {"board": {"type": profile}}
    proc_hello = proc.stdout.readline()
    def board(message):
        proc.stdin.write(json.dumps(message) + "\n")
        proc.stdin.flush()
        return json.loads(proc.stdout.readline())

    client.headers.update({"Origin": ORIGIN})
    first = client.post(OTA, headers=DEVICE, json=metadata).json()
    assert board(first)["state"] == "bind"
    assert client.post(OTA+"activate", headers=DEVICE, json=metadata).status_code == 202
    invite = client.app.state.store.invite("user")
    signup = client.post("/api/v1/auth/register", json={
        "name": "boardtester", "password": os.urandom(16).hex(), "invite": invite
    })
    client.headers["X-CSRF-Token"] = signup.json()["csrf"]
    bind = client.post("/api/v1/devices/bind", json={"code": first["activation"]["code"]})
    assert bind.status_code == 200
    ident = bind.json()["id"]
    assert client.post(OTA+"activate", headers=DEVICE, json=metadata).status_code == 200
    auth = client.post(OTA, headers=DEVICE, json=metadata).json()
    assert board(auth)["state"] == "ready"
    assert board(client.post(OTA, headers=DEVICE, json=metadata).json())["state"] == "reuse"
    headers = {**DEVICE, "X-Grom-Board": profile, "Authorization": "Bearer " + auth["websocket"]["token"]}
    with client.websocket_connect("/xiaozhi/v1/", headers=headers) as ws:
        ws.send_json(json.loads(proc_hello))
        ws.send_json(board(ws.receive_json()))   # hello -> listen
        settings = ws.receive_json()
        assert settings["skin"] == "sky"
        ack = board(settings)
        assert ack == {"type": "settings_ack", "ok": True}
        ws.send_json(ack)
        ws.send_json({"type":"skin_changed","skin":"web3010"})
        for method in ["initialize", "tools/list"]:
            request = ws.receive_json()
            assert request["payload"]["method"] == method
            reply = board(request)
            assert reply["payload"]["id"] == request["payload"]["id"]
            ws.send_json(reply)
        with Encoder(16000) as enc:
            tone = struct.pack("<960h", *(int(4000 * math.sin(i/6)) for i in range(960)))
            ws.send_bytes(enc.encode(tone))
            ws.send_bytes(enc.encode(bytes(1920)))
        frames = 0
        speaking = False
        heard = []
        answers = []
        with Decoder(16000) as dec:
            while True:
                message = ws.receive()
                if message.get("bytes"):
                    assert speaking and len(dec.decode(message["bytes"])) == 1920
                    frames += 1
                else:
                    control = json.loads(message["text"])
                    observed = board(control)
                    state = observed.get("state")
                    if control["type"] == "caption":
                        assert observed["turn_id"] == control["turn_id"]
                        assert observed[control["role"]] == control["text"]
                        if control["role"] == "user":
                            heard.append(control["text"])
                        else:
                            assert speaking and frames > 0
                            answers.append(control["text"])
                    if state == "playing":
                        speaking = True
                    if state == "done":
                        break
        assert frames == 20
        assert heard[0] == "" and heard[-1]
        assert len(set(answers)) > 1 and answers[-1].startswith(answers[0])
        assert client.get(f"/api/v1/devices/{ident}/settings").json()["skin"] == "web3010"
        print("Pair, reuse, hello, settings, MCP, mock Opus exchange and TTS passed.")


if __name__ == "__main__":
    config = Config(backend="mock", public_url=ORIGIN, master_key=os.urandom(32), idle_timeout_s=6)
    with TestClient(create_app(config), base_url=ORIGIN) as web:
        with subprocess.Popen(sys.argv[1:], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True) as adapter:
            try:
                exercise(web, adapter)
            finally:
                adapter.stdin.close()
