# Runs before every build (platformio.ini): compresses the files in web/ for
# the firmware. The browser unpacks them. Less to send, and less memory per
# page load on the clock.
import gzip
from pathlib import Path

Import("env")  # noqa: F821, from PlatformIO

project = Path(env["PROJECT_DIR"])  # noqa: F821
target = project / ".pio" / "web"
target.mkdir(parents=True, exist_ok=True)
for name in ("index.html", "zones.js"):
    data = gzip.compress((project / "web" / name).read_bytes(), 9, mtime=0)
    file = target / (name + ".gz")
    if not file.exists() or file.read_bytes() != data:   # unchanged: nothing to rebuild
        file.write_bytes(data)
