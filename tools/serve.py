# Serves the web build with the cross-origin isolation headers a pthreads build needs for SharedArrayBuffer.
import functools
import http.server
import os
import sys


class Isolated(http.server.SimpleHTTPRequestHandler):
    def end_headers(self):
        self.send_header("Cross-Origin-Opener-Policy", "same-origin")
        self.send_header("Cross-Origin-Embedder-Policy", "require-corp")
        self.send_header("Cache-Control", "no-store")
        super().end_headers()

    def translate_path(self, path):
        # the host serves "x" from "x.html"; do the same, so the laid-out site is walked here as it is there
        found = super().translate_path(path)
        return found + ".html" if os.path.isfile(found + ".html") and not os.path.isfile(found) else found


if __name__ == "__main__":
    port = int(sys.argv[1]) if len(sys.argv) > 1 else 8642
    root = sys.argv[2] if len(sys.argv) > 2 else "."
    print(f"prowalk at http://localhost:{port}  (ctrl-c stops it)")
    http.server.ThreadingHTTPServer(("127.0.0.1", port), functools.partial(Isolated, directory=root)).serve_forever()
