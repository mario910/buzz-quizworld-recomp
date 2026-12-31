"""Private JSON-lines transport between BuzzSetup and its RPCN worker."""
import json
import mmap
import subprocess
import os
from pathlib import Path
import queue
import sys
import threading

import rpcn
import rpcn_social


def send(event, value=None):
    print(json.dumps([event, value], ensure_ascii=True), file=sys.__stdout__, flush=True)


def read_commands(commands):
    try:
        # Keep the daemon away from Python's buffered stdin lock at exit.
        with os.fdopen(os.dup(0), "rb", buffering=0) as source:
            for line in source:
                command = json.loads(line)
                if command[0] in ("play", "logout", "add", "remove", "cancel", "decline", "accept"):
                    commands.put(tuple(command))
                    if command[0] in ("play", "logout"):
                        return
    except (ValueError, OSError, IndexError):
        pass
    finally:
        commands.put(("logout", ""))


class Updates:
    def put(self, pair):
        send(*pair)


def compatible(game):
    # Older installs expect RPCN at boot and cannot accept a logged-out session.
    with game.open("rb") as source, mmap.mmap(source.fileno(), 0, access=mmap.ACCESS_READ) as image:
        return image.find(b"BuzzSocial-v1") >= 0


def play(game, tls=None, name="PS3Player"):
    if not compatible(game):
        if tls:
            return rpcn.serve(tls, game, name)
        return subprocess.Popen([str(game)], cwd=game.parent, stdin=subprocess.DEVNULL,
                                stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).wait()
    while True:
        panel = rpcn_social.Panel()
        code = rpcn.serve(tls, game, name, panel)
        if not panel.restart:
            return code
        tls, name = None, "PS3Player"


def run():
    # The first command is sent alone. No password in arguments, environment,
    # telemetry or replies. Only the Qt client owns credential persistence.
    req = json.loads(sys.stdin.buffer.readline(16384))
    action, name, password = req["action"], req["name"], req.pop("password")
    token = req.pop("token", "")
    with rpcn.connect() as tls:
        rpcn.hello(tls)
        if action == "create":
            rpcn.create_account(tls, name, password, req["email"])
            send("created")
            return
        if action == "resend":
            rpcn.resend_token(tls, name, password)
            send("resent")
            return
        if action != "login":
            return
        rpcn.login(tls, name, password, token)
        del password, token
        commands = queue.Queue()
        threading.Thread(target=read_commands, args=(commands,), daemon=True).start()
        if rpcn.friend_session(tls, name, commands, Updates(), structured=True) == "play":
            send("playing")
            game = Path(req["game"])
            code = play(game, tls, name)
            send("closed" if not code else "error")
        else:
            send("logout")


if __name__ == "__main__":
    # Keep diagnostic prints and game stdout out of the protocol.
    sys.stdout = sys.stderr
    try:
        if len(sys.argv) == 3 and sys.argv[1] == "--in-game":
            rpcn.require_provider()
            game = Path(sys.argv[2]).resolve(strict=True)
            if not (game.parent / "runtime/EBOOT.elf").is_file():
                raise ValueError("Missing game")
            # A frozen parent must not inject its DLLs into the game.
            if getattr(sys, "frozen", False):
                if os.name == "nt":
                    import ctypes
                    ctypes.windll.kernel32.SetDllDirectoryW(None)
                elif "LD_LIBRARY_PATH_ORIG" in os.environ:
                    os.environ["LD_LIBRARY_PATH"] = os.environ["LD_LIBRARY_PATH_ORIG"]
                else:
                    os.environ.pop("LD_LIBRARY_PATH", None)
            play(game)
        else:
            run()
    except rpcn.RequestDenied as exc:
        send("denied", getattr(exc, "code", 0))
    except (rpcn.ProtocolError, OSError, EOFError, ValueError, KeyError):
        send("error")
