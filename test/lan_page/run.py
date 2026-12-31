"""Run the LAN tests in a private headless Firefox profile on the loopback interface."""

import http.server
from pathlib import Path
import queue
import shutil
import subprocess
import sys
import tempfile
import threading


root = Path(__file__).resolve().parents[2]
pages = {"/test/lan_page/editor.html?report": root / "test/lan_page/editor.html",
         "/components/lan_page/src/page.html": root / "components/lan_page/src/page.html"}
reports = queue.Queue()


class TestPage(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        if self.path not in pages:
            self.send_error(404)
            return
        data = pages[self.path].read_bytes()
        self.send_response(200)
        self.send_header("Content-Type", "text/html; charset=utf-8")
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def do_POST(self):
        size = int(self.headers.get("Content-Length", "0"))
        if self.path != "/result" or not 0 < size <= 64 * 1024:
            self.send_error(400)
            return
        report = self.rfile.read(size).decode()
        self.send_response(204)
        self.end_headers()
        reports.put(report)

    def log_message(self, *_):
        pass


def run(firefox):
    with http.server.ThreadingHTTPServer(("127.0.0.1", 0), TestPage) as server, tempfile.TemporaryDirectory() as profile:
        url = f"http://127.0.0.1:{server.server_port}/test/lan_page/editor.html?report"
        with subprocess.Popen([firefox, "--headless", "--no-remote", "--profile", profile, url]) as browser:
            threading.Thread(target=server.serve_forever, daemon=True).start()
            try:
                for _ in range(60):
                    try:
                        return reports.get(timeout=1)
                    except queue.Empty:
                        if browser.poll() is not None:
                            sys.exit("Firefox stopped before reporting the test results.")
                sys.exit("Timed out waiting for the LAN page tests.")
            finally:
                server.shutdown()
                browser.terminate()
                try:
                    browser.wait(timeout=10)
                except subprocess.TimeoutExpired:
                    browser.kill()


if __name__ == "__main__":
    executable = shutil.which(sys.argv[1] if len(sys.argv) > 1 else "firefox")
    if not executable:
        sys.exit("Install Firefox or pass its path as the first argument.")
    result = run(executable)
    print(result)
    sys.exit(0 if result.endswith("\nDONE") else 1)
