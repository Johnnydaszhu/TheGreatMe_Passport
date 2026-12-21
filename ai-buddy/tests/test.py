"""Use the local host compiler, keeping the package itself on the SDK's locked Zig."""
from pathlib import Path
import subprocess, sys, tempfile
app = Path.cwd()
sdk = next(d / 'sdk/xapp' for d in app.parents if (d / 'sdk/xapp/x622_xapp.h').is_file())
with tempfile.TemporaryDirectory() as folder:
    binary = Path(folder) / 'test'
    subprocess.run(['cc', '-std=c11', '-UNDEBUG', '-I', str(sdk), '-I', '.', 'tests/app_test.c', '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
subprocess.run(['node', 'tests/wasm.cjs', sys.argv[1], sys.argv[2]], check=True)
