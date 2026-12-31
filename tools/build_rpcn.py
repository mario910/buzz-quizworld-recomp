"""Build the headless BuzzSetup RPCN worker with the desktop packaging venv."""
import subprocess
import sys
import tempfile
from pathlib import Path


def build(destination):
    tools = Path(__file__).resolve().parent
    with tempfile.TemporaryDirectory() as work:
        subprocess.run([
            sys.executable, "-m", "PyInstaller", "--onefile", "--noconfirm",
            "--name", "BuzzRpcnService", "--distpath", destination.resolve(),
            "--exclude-module", "rpcn_window", "--exclude-module", "tkinter",
            "--add-data", f"{tools / 'rpcn-server.crt'}:.", tools / "rpcn_service.py",
        ], cwd=work, check=True)


if __name__ == "__main__":
    build(Path(sys.argv[1]))
