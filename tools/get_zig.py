import urllib.request, ssl, sys
url = "https://ziglang.org/download/0.13.0/zig-windows-x86_64-0.13.0.zip"
req = urllib.request.Request(url, method="HEAD")
try:
    with urllib.request.urlopen(req, timeout=30) as r:
        print("HEAD", r.status, r.headers.get("Content-Length"))
    urllib.request.urlretrieve(url, "tools/zig.zip")
    import os
    print("saved", os.path.getsize("tools/zig.zip"))
except Exception as e:
    print("FAIL", type(e).__name__, e)
    sys.exit(1)
