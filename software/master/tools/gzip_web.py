# Runs before every build (platformio.ini): makes one compressed page for the
# firmware out of the files in web/. The browser unpacks it. One file, because
# every further request costs time when the reception is bad.
#
# The page's version is a checksum of its content. It is in the page
# ({{VERSION}}) and in the firmware (version.txt), so a page that the browser
# has stored notices a newer one.
#
# Without PlatformIO, to look at the page: python3 tools/gzip_web.py page.html
import gzip
import re
import sys
import zlib
from pathlib import Path


def small(text):
    """Without indentation and without lines that are only a comment."""
    lines = (line.strip() for line in text.splitlines())
    return "\n".join(line for line in lines if line and not line.startswith("//"))


def build(web):
    page = (web / "index.html").read_text()
    page = re.sub(r'<link rel="stylesheet" href="([\w.-]+)">',
                  lambda m: "<style>\n" + small((web / m[1]).read_text()) + "</style>", page)
    page = re.sub(r'<script src="([\w.-]+)"></script>',
                  lambda m: "<script>\n" + small((web / m[1]).read_text()) + "</script>", page)
    version = f"{zlib.crc32(page.encode()):08x}"
    return page.replace("{{VERSION}}", version), version


def write_if_new(file, data):
    if not file.exists() or file.read_bytes() != data:   # unchanged: nothing to rebuild
        file.write_bytes(data)


if __name__ == "__main__":
    html, _ = build(Path(__file__).parent.parent / "web")
    Path(sys.argv[1]).write_text(html)
else:
    Import("env")  # noqa: F821, from PlatformIO
    project = Path(env["PROJECT_DIR"])  # noqa: F821
    target = project / ".pio" / "web"
    target.mkdir(parents=True, exist_ok=True)
    html, version = build(project / "web")
    write_if_new(target / "index.html.gz", gzip.compress(html.encode(), 9, mtime=0))
    write_if_new(target / "version.txt", version.encode())
