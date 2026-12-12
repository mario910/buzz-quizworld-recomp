"""Disc-specific public Sony title patches. Nothing from the input is sent to Sony."""
from dataclasses import dataclass
import hashlib
from http.client import HTTPException
import os
from pathlib import Path
import tempfile
from urllib.request import build_opener, HTTPRedirectHandler

from . import disc_keys, model


@dataclass(frozen=True)
class Package:
    path: str
    size: int
    sha256: str
    languages: tuple[str, ...]


# Sony titlepatch manifests /tpl/np/<id>/<id>-ver.xml specify HTTP and a
# PS3-specific SHA-1 over all but the PKG trailer. Pin the entire file here
# instead, including the trailer, and never trust URLs supplied at runtime.
PACKAGES = {
    "BCES00440": Package(
        "BCES00440_T3/29912baedef000c0/EP9000-BCES00440_00-BQWGBRAUSPATCH02-A0102-V0100-PE.pkg",
        22396048, "320923b6bd8324b83c8c8cefa4a58c2113655f95bb95b272f6e0096aedc4258b",
        ("AUS", "GBR", "INE")),
    "BCES00646": Package(
        "BCES00646_T1/f6c4a3a56fb0bbe6/EP9000-BCES00646_00-BQWESCANDPATCH02-A0102-V0100-PE.pkg",
        23205936, "918c54de2ee0c11d31a6f4ecb3f8d92134d444f5c94fd2ad1daa8ce7f2b25255",
        ("DNK", "FIN", "INE", "NOR", "SWE")),
    "BCES00647": Package(
        "BCES00647_T1/d9b1f343162dd046/EP9000-BCES00647_00-BQWINTERNPATCH02-A0102-V0100-PE.pkg",
        23197936, "ea6951f9bc075ef45608d3f6c3db21d81e7370c311398e79910028bee6fb4241",
        ("CRO", "CZE", "GRC", "POL", "RUS")),
    "BCES00644": Package(
        "BCES00644_T1/a2d3b2ca88c14424/EP9000-BCES00644_00-BQW12IFIGPATCH02-A0102-V0100-PE.pkg",
        23212864, "9c0bf098456675963f72011183a82d55d62d82d2581506ca199aa65a253a70b8",
        ("DEU", "FRA", "INE", "ITA", "NLD")),
    "BCES00645": Package(
        "BCES00645_T1/1ba11c75c4d4a7a5/EP9000-BCES00645_00-BQW123ESPPATCH02-A0102-V0100-PE.pkg",
        22379568, "a89b333a38eccc547caa13d02d53be84d20b42e48bca24ac6e1b3d50102a11c4",
        ("ESP", "INE", "PRT")),
    "BCUS98209": Package(
        "BCUS98209_T2/9053c78bc58bdf97/UP9000-BCUS98209_00-BQW123USAPATCH02-A0102-V0100-PE.pkg",
        21551872, "f4bec3b1959d9d2a8851c0eaec1c9957b525075f375cec1c33e932370b4ac72c",
        ("USA",)),
}


def disc_title(game, cancel, log):
    """Recognize catalog images by full hash, other dumps by their actual SFO."""
    from .setup_pipeline import fingerprint, iso_game_title, iso_plan, check_cancel

    check_cancel(cancel)
    game = Path(game).resolve(strict=True)
    if game.is_dir():
        sfo = game / "PS3_GAME/PARAM.SFO"
        if not (game / "PS3_GAME/USRDIR/EBOOT.BIN").is_file() or not sfo.is_file() or sfo.stat().st_size > 1024**2:
            raise ValueError("Select the game folder containing PS3_GAME and its executable.")
        return model.title_id(sfo.read_bytes())
    if not game.is_file():
        raise ValueError("Select a game ISO or folder.")
    size = game.stat().st_size
    if any(size == known for known, _ in disc_keys.DISCS):
        info = fingerprint(game, cancel, log, catalog=True)
        disc = disc_keys.DISCS.get((info["size"], info.get("disc_sha1")))
        if disc:
            return disc.title_id

    from .disc_image import DiscImage
    from pycdlib.pycdlibexception import PyCdlibException
    image = DiscImage()
    try:
        image.open(str(game))
        try:
            mode, plan, _ = iso_plan(image)
            if not any(path.as_posix() == "PS3_GAME/USRDIR/EBOOT.BIN" for path, _, _ in plan):
                raise ValueError("Selected ISO is missing the game executable.")
            return iso_game_title(image, mode, plan)
        finally:
            image.close()
    except PyCdlibException as exc:
        raise ValueError("Cannot identify the selected ISO. Try a decrypted disc dump.") from exc


class _NoRedirect(HTTPRedirectHandler):
    def redirect_request(self, *args, **kwargs):
        return None


def download(game, output_dir, cancel, log):
    from .setup_pipeline import fingerprint, check_cancel

    log("Checking the selected disc for update 1.02…")
    title = disc_title(game, cancel, log)
    pkg = PACKAGES.get(title)
    if pkg is None:
        raise ValueError(f"No verified Quiz World 1.02 update for {title}.")
    check_cancel(cancel)
    root = Path(output_dir).resolve()
    root.mkdir(exist_ok=True, parents=True)
    dest = root / f"{title}-1.02.pkg"
    if os.path.lexists(dest):
        if (not dest.is_symlink() and dest.is_file() and dest.stat().st_size == pkg.size
                and fingerprint(dest, cancel)["sha256"] == pkg.sha256):
            log(f"Reusing verified {title} update 1.02.")
            return dest
        raise ValueError(f"Existing file failed verification. Move it before retrying: {dest}")
    url = f"http://b0.ww.np.dl.playstation.net/tppkg/np/{title}/{pkg.path}"
    log(f"Downloading Sony update 1.02 for {title} ({pkg.size / 1024**2:.1f} MiB)…")
    tmp = None
    try:
        with tempfile.NamedTemporaryFile(dir=root, delete=False, suffix=".part") as out:
            tmp = Path(out.name)
            digest = hashlib.sha256()
            with build_opener(_NoRedirect()).open(url, timeout=20) as response:
                if response.status != 200:
                    raise ValueError("Unexpected update server response.")
                while True:
                    check_cancel(cancel)
                    data = response.read(min(256 * 1024, pkg.size + 1 - out.tell()))
                    if not data:
                        break
                    if out.tell() + len(data) > pkg.size:
                        raise ValueError("Update package exceeds the expected size.")
                    digest.update(data)
                    out.write(data)
            if out.tell() != pkg.size or digest.hexdigest() != pkg.sha256:
                raise ValueError("Update size or SHA-256 verification failed. The file was discarded.")
        check_cancel(cancel)
        # Publish only verified bytes without replacing an existing user file.
        if os.name == "nt":
            # Windows rename also refuses to replace an existing destination.
            tmp.rename(dest)
        else:
            os.link(tmp, dest)
    except (OSError, HTTPException) as exc:
        raise ValueError(f"Cannot download or save the update. Select a local PKG instead. {exc}") from exc
    finally:
        if tmp is not None:
            tmp.unlink(missing_ok=True)
    log(f"Verified {title} update 1.02 (SHA-256).")
    return dest
