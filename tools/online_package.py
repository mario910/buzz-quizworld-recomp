"""Desktop package policy. Developer packages require explicit opt-in."""

from pathlib import PurePath


def include_source(name, rpcn):
    if rpcn or name == "docs/rpcn.md":
        return True
    path = PurePath(name)
    return not (
        path.name.lower().startswith(("rpcn", "build_rpcn"))
        or path.as_posix() in ("docs/online-pack-plan.md", "port/online_config.h")
    )


def check_native_tools(directory):
    # The worker belongs beside BuzzSetup, never inside the build toolchain.
    for path in directory.rglob("*"):
        if path.stem.lower() in ("buzzrpcnservice", "buzzpackmap"):
            raise ValueError(f"Unexpected online binary in build tools: {path.name}")


def check_wizard(exe, rpcn):
    # Reject a stale developer build even if the worker has been removed.
    data = exe.read_bytes()
    marker = "BuzzRpcnService"
    if any(marker.encode(enc) in data for enc in ("ascii", "utf-16le")) != rpcn:
        raise ValueError("RPCN package mode differs from the compiled launcher")
