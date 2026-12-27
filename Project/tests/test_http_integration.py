import http.client
import json
import os
import shutil
import signal
import socket
import subprocess
import tempfile
import time
import unittest
from pathlib import Path


def _free_port() -> int:
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


class PosixSocketHttpTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.proj_dir = Path(__file__).resolve().parent.parent
        cls.tmp_dir = Path(tempfile.mkdtemp(prefix="posix-socket-http-"))
        shutil.copytree(cls.proj_dir / "web", cls.tmp_dir / "web")
        cls.port = _free_port()
        env = os.environ.copy()
        env.update(
            {
                "ADMIN_USER": "testadmin",
                "ADMIN_PASS": "testsecret99",
                "BIND_IP": "127.0.0.1",
                "PORT": str(cls.port),
            }
        )
        cls.proc = subprocess.Popen(
            [str(cls.proj_dir / "game")],
            cwd=str(cls.tmp_dir),
            env=env,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
        )
        deadline = time.time() + 5.0
        while time.time() < deadline:
            try:
                with socket.create_connection(("127.0.0.1", cls.port), timeout=0.2):
                    return
            except OSError:
                time.sleep(0.05)
        raise RuntimeError("Servidor HTTP não iniciou a tempo")

    @classmethod
    def tearDownClass(cls) -> None:
        if cls.proc.poll() is None:
            cls.proc.send_signal(signal.SIGTERM)
            rc = cls.proc.wait(timeout=3)
            if rc != 0:
                raise AssertionError(f"SIGTERM retornou rc={rc}")
        shutil.rmtree(cls.tmp_dir, ignore_errors=True)

    def _req(self, method: str, path: str, body: str | None = None, headers: dict | None = None):
        conn = http.client.HTTPConnection("127.0.0.1", self.port, timeout=3)
        hdrs = headers or {}
        if body is not None and "Content-Type" not in hdrs:
            hdrs["Content-Type"] = "application/json"
        conn.request(method, path, body=body, headers=hdrs)
        resp = conn.getresponse()
        data = resp.read().decode("utf-8", errors="replace")
        ct = resp.getheader("Content-Type", "")
        conn.close()
        return resp.status, ct, data

    def test_static_and_charset(self) -> None:
        status, ct, body = self._req("GET", "/")
        self.assertEqual(status, 200)
        self.assertIn("charset=utf-8", ct)
        self.assertIn("Jogo da Velha", body)

        status, _, _ = self._req("GET", "/css/")
        self.assertIn(status, (403, 404))

        status, _, _ = self._req("GET", "/../../etc/passwd")
        self.assertEqual(status, 403)

    def test_payload_too_large_and_bad_cl(self) -> None:
        with socket.create_connection(("127.0.0.1", self.port), timeout=3) as s:
            s.sendall(b"POST /api/rooms HTTP/1.1\r\nHost: localhost\r\nContent-Length: 5000000\r\n\r\n")
            resp = s.recv(1024).decode("utf-8", errors="replace")
        self.assertIn("413 Payload Too Large", resp)

        with socket.create_connection(("127.0.0.1", self.port), timeout=3) as s:
            s.sendall(b"POST /api/rooms HTTP/1.1\r\nHost: localhost\r\nContent-Length: -5\r\n\r\n")
            resp = s.recv(1024).decode("utf-8", errors="replace")
        self.assertIn("400 Bad Request", resp)

    def test_game_flow_and_strict_validation(self) -> None:
        st, ct, raw = self._req("POST", "/api/rooms", json.dumps({"player": 'Alice"1'}))
        self.assertEqual(st, 200)
        self.assertIn("charset=utf-8", ct)
        created = json.loads(raw)
        rid = created["room_id"]

        st, _, raw = self._req("POST", f"/api/rooms/{rid}/join", json.dumps({"player": "Bob"}))
        self.assertEqual(st, 200)

        st, _, _ = self._req(
            "POST",
            f"/api/rooms/{rid}/move",
            '{"player":"Alice\"1","symbol":"X","cell":"abc"}',
        )
        self.assertEqual(st, 400)

        st, _, _ = self._req(
            "POST",
            f"/api/rooms/{rid}/move",
            json.dumps({"player": 'Alice"1', "symbol": "Xfoo", "cell": 0}),
        )
        self.assertEqual(st, 400)

        st, _, raw = self._req(
            "POST",
            f"/api/rooms/{rid}/move",
            json.dumps({"player": 'Alice"1', "symbol": "X", "cell": 0}),
        )
        self.assertEqual(st, 200)
        self.assertEqual(json.loads(raw)["board"][0], "X")

    def test_admin_auth_and_crud(self) -> None:
        st, _, _ = self._req("GET", "/api/files")
        self.assertEqual(st, 401)

        st, _, raw = self._req(
            "POST",
            "/api/auth/login",
            json.dumps({"username": "testadmin", "password": "testsecret99"}),
        )
        self.assertEqual(st, 200)
        token = json.loads(raw)["token"]
        hdrs = {"Authorization": f"Bearer {token}"}

        st, _, _ = self._req("POST", "/api/data/nota.txt", "ola mundo", headers=hdrs)
        self.assertEqual(st, 200)

        st, _, data = self._req("GET", "/api/data/nota.txt", headers=hdrs)
        self.assertEqual(st, 200)
        self.assertEqual(data, "ola mundo")

        st, _, _ = self._req("DELETE", "/api/data/..", headers=hdrs)
        self.assertEqual(st, 403)

        st, _, _ = self._req("DELETE", "/api/data/nota.txt", headers=hdrs)
        self.assertEqual(st, 200)

    def _read_sse_event(self, sock: socket.socket, buf: bytearray, timeout: float = 3.0) -> dict:
        sock.settimeout(timeout)
        while True:
            sep = buf.find(b"\n\n")
            if sep != -1:
                block = bytes(buf[:sep]).decode("utf-8", errors="replace")
                del buf[: sep + 2]
                for line in block.splitlines():
                    if line.startswith("data:"):
                        return json.loads(line[5:].strip())
                continue
            chunk = sock.recv(4096)
            if not chunk:
                raise AssertionError("SSE stream closed unexpectedly")
            buf.extend(chunk)

    def test_sse_realtime_events(self) -> None:
        st, _, raw = self._req("POST", "/api/rooms", json.dumps({"player": "AliceSSE"}))
        self.assertEqual(st, 200)
        rid = json.loads(raw)["room_id"]

        with socket.create_connection(("127.0.0.1", self.port), timeout=3) as sse:
            sse.sendall(
                f"GET /api/rooms/{rid}/events HTTP/1.1\r\nHost: localhost\r\nAccept: text/event-stream\r\n\r\n".encode(
                    "ascii"
                )
            )
            buf = bytearray()
            while b"\r\n\r\n" not in buf:
                chunk = sse.recv(4096)
                self.assertTrue(chunk)
                buf.extend(chunk)
            hdr_end = buf.find(b"\r\n\r\n")
            headers = bytes(buf[:hdr_end]).decode("utf-8", errors="replace")
            del buf[: hdr_end + 4]
            self.assertIn("200 OK", headers)
            self.assertIn("text/event-stream", headers)

            initial = self._read_sse_event(sse, buf)
            self.assertEqual(initial["players"]["X"], "AliceSSE")
            self.assertIsNone(initial["players"]["O"])

            st, _, _ = self._req("POST", f"/api/rooms/{rid}/join", json.dumps({"player": "BobSSE"}))
            self.assertEqual(st, 200)
            after_join = self._read_sse_event(sse, buf)
            self.assertEqual(after_join["players"]["O"], "BobSSE")

            st, _, _ = self._req(
                "POST",
                f"/api/rooms/{rid}/move",
                json.dumps({"player": "AliceSSE", "symbol": "X", "cell": 4}),
            )
            self.assertEqual(st, 200)
            after_move = self._read_sse_event(sse, buf)
            self.assertEqual(after_move["board"][4], "X")
            self.assertEqual(after_move["turn"], "O")

            st, _, _ = self._req("POST", f"/api/rooms/{rid}/reset")
            self.assertEqual(st, 200)
            after_reset = self._read_sse_event(sse, buf)
            self.assertEqual(after_reset["board"], ["", "", "", "", "", "", "", "", ""])
            self.assertEqual(after_reset["turn"], "X")

    def test_static_large_sendfile(self) -> None:
        blob_path = self.tmp_dir / "web" / "large_test.txt"
        payload = ("0123456789abcdef\n" * 16384)
        blob_path.write_text(payload, encoding="utf-8")
        try:
            st, ct, body = self._req("GET", "/large_test.txt")
            self.assertEqual(st, 200)
            self.assertIn("text/plain", ct)
            self.assertEqual(len(body), len(payload))
            self.assertEqual(body, payload)
        finally:
            blob_path.unlink(missing_ok=True)

    def test_event_loop_concurrency(self) -> None:
        import concurrent.futures

        def fetch_index(_idx: int) -> int:
            st, _, body = self._req("GET", "/")
            return st if "Jogo da Velha" in body else 500

        with concurrent.futures.ThreadPoolExecutor(max_workers=12) as pool:
            results = list(pool.map(fetch_index, range(24)))
        self.assertEqual(results, [200] * 24)


if __name__ == "__main__":
    unittest.main()
