"""Prepares data/ for the controller: compresses each file, and marks links with a code that
changes when the files do, so a browser keeps them until there's an update."""
import gzip
import hashlib
import pathlib
import re
import shutil

Import("env")  # noqa: F821  (PlatformIO provides this)

source = pathlib.Path(env.subst("$PROJECT_DIR")) / "data"  # noqa: F821
target = pathlib.Path(env.subst("$PROJECT_BUILD_DIR")) / "web"  # noqa: F821
files = sorted(f for f in source.iterdir() if f.is_file())
code = hashlib.sha256(b"".join(f.name.encode() + f.read_bytes() for f in files)).hexdigest()[:8]

shutil.rmtree(target, ignore_errors=True)
target.mkdir(parents=True)
for f in files:
    data = f.read_bytes()
    if f.suffix == ".html":
        data = re.sub(rb'(src|href)="([\w-]+\.(?:js|css|svg))"', rb'\1="\2?v=' + code.encode() + b'"', data)
    (target / (f.name + ".gz")).write_bytes(gzip.compress(data, 9, mtime=0))
env.Replace(PROJECT_DATA_DIR=str(target))  # noqa: F821
