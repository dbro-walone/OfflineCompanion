"""Exercise the macOS transport against a loopback-only chat completions server."""
import json
import subprocess
import sys
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

probe = threading.Event()
stopped = threading.Event()
failed = threading.Event()
answer = b'{"choices":[{"message":{"content":"OK"}}]}'
sse = 'data: {"choices":[{"delta":{"content":"你好"}}]}\r\n\r\n'.encode()


class Model(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def do_POST(self):
        try:
            request = json.loads(self.rfile.read(int(self.headers['Content-Length'])))
            assert request['model'] == 'mock'
            auth = self.headers.get('Authorization')
            if self.path == '/other/chat/completions':
                assert request['stream'] is False and auth is None
                self.send_response(200)
                self.send_header('Content-Type', 'application/json')
                self.end_headers()
                self.wfile.write(answer)
                probe.set()
                return
            assert self.path == '/v1/chat/completions' and auth == 'Bearer fixture-api'
            assert request['stream'] is True
            kind = request['messages'][-1]['content']
            if kind in ('redirect', 'failure'):
                self.send_response(302 if kind == 'redirect' else 401)
                if kind == 'redirect':
                    self.send_header('Location', '/unexpected')
                self.end_headers()
                return
            self.send_response(200)
            if kind == 'json':
                self.send_header('Content-Type', 'application/json')
                self.end_headers()
                self.wfile.write(answer)
                stopped.set()
                return
            assert kind in ('stream', 'stop')
            self.send_header('Content-Type', 'text/event-stream')
            self.end_headers()
            self.wfile.write(sse[:-9])
            self.wfile.flush()
            time.sleep(0.05)
            self.wfile.write(sse[-9:])
            self.wfile.flush()
            if kind == 'stream':
                assert probe.wait(8), 'first event was not streamed'
                time.sleep(0.3)
                self.wfile.write(b'data: [DONE]\n\n')
            else:
                assert stopped.wait(8), 'no request after stop'
        except Exception:
            failed.set()
            raise


with ThreadingHTTPServer(('127.0.0.1', 0), Model) as server:
    threading.Thread(target=server.serve_forever, daemon=True).start()
    try:
        subprocess.run([sys.argv[1], '--model-test', 'http://127.0.0.1:%d' % server.server_port], check=True, timeout=32)
    finally:
        server.shutdown()
    assert probe.is_set() and stopped.is_set() and not failed.is_set()
    print('PASS: stream, cancellation, JSON fallback, key isolation, redirect and authentication errors')
