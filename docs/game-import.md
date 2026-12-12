# Built-in game and firmware preparation

Open BuzzSetup on Windows or BuzzPrepare on Linux to prepare your own game and firmware. The importer
reads the files directly; it does not start RPCS3, scetool, or another
decryption executable. Building still requires the development tools listed
in README. Open the game directly from `dist/BuzzQuizWorldRecomp.exe` on Windows or
`dist/BuzzQuizWorldRecomp` on Linux.

Use **Download PS3 firmware** in BuzzSetup to open PlayStation's download page.
Select the downloaded `PS3UPDAT.PUP` with **PUP…**. Click **Download key file**
to obtain and select the shared PS3 system keys. The wizard checks the SHA-256
of both pinned source files, keeps the entries used by the importer, and
adds the firmware HMAC. It saves the result under
`runtime/keys/downloaded/ps3.keys` in the build sources folder.

Choose your game ISO/dump, firmware PUP or installed `dev_flash`, an optional
update PKG/EBOOT, and a private local key file for encrypted EBOOT or firmware. A key
file at `runtime/keys/ps3.keys` is selected automatically when the wizard
opens, followed by the downloaded file if the manual file is absent. Key values are
not put in logs, preparation ledgers or source snapshots. The ledger stores
the key file's path and SHA-256 to detect changes on resume.

You can also prepare files without opening a window:

```powershell
.\toolenv\Scripts\python.exe tools/prepare-game.py `
  --game 'D:\MyGame' --firmware 'D:\MyFirmware\PS3UPDAT.PUP' `
  --keys 'D:\Private\ps3.keys' --update 'D:\MyUpdate.pkg' --import-only
```

Use `--dist` instead of `--import-only` to build and publish the standalone distribution. Omit `--update` to use
the disc executable. Use `--resume <session-directory>` with the same inputs
to resume. Old sessions prepared with the RPCS3 helper are retained, but must
be imported into a new session with the built-in importer. Existing prepared
builds can still be played.

## Optional game update 1.02

On Windows, Linux and macOS, select an ISO or game folder, then tick
**Install game update 1.02** below the disc. Browse for your PKG or click
**Check disc and download 1.02**. Select the firmware and prepare the game
as usual. Leaving the box unchecked uses the original disc even if a PKG
was previously selected. This option applies when preparing a copy.

The download helper reads the title ID locally. Encrypted images need an
exact disc catalog match. Folder dumps and other readable images use
`PS3_GAME/PARAM.SFO`. Supported IDs are BCES00644, BCES00645, BCES00647
and BCUS98209. Their 1.02 executables share a SHA-256, but their languages
and scripts differ. Keep the matching PKG for each disc.

The helper requests only the corresponding public patch from Sony's
PlayStation CDN. The legacy package URLs use HTTP. BuzzSetup pins the
exact file length and SHA-256 in the release and rejects redirects.
Verified files are cached under `runtime/updates` in the build workspace
and checked again before reuse. If downloading fails, select a local PKG.
The importer checks the PKG title and decrypted executable before building.

## Encrypted disc images

BuzzSetup and `tools/prepare-game.py` automatically match encrypted ISO dumps
against four Redump records for Buzz! Quiz World (BCES00644, BCES00645, BCES00647
and BCUS98209). They check the ISO size and SHA-1 locally, then download a
pinned public disc key catalog. The request uses the same URL for all editions
and sends no file name, hash or game data. The importer verifies the key's
SHA-256, the recovered game files' headers and title ID, and decrypts sectors
on read. The source ISO is kept intact and no second ISO is written.

Already decrypted images and folder dumps import offline. If an encrypted
image has no exact match, use a decrypted copy of your own disc. If the catalog
is unavailable, you can resume after restoring connectivity. The disc key
handles the outer encryption on the ISO. Use `ps3.keys` separately for the
EBOOT and firmware layers when needed.

## Where to find the keys

The supported disc EBOOTs and firmware packages use shared PS3 system keysets.
You do not need a console-specific key for these inputs. Public sources are:

| Source | What to use |
|---|---|
| [ArtemisPS3 key database](https://github.com/bucanero/ArtemisPS3/blob/master/ArtemisPS3-PRX/data/keys) | A scetool-format text file containing application SELF, NPDRM and firmware-package keysets. Open **Raw** to save the file contents, rather than the GitHub HTML page. |
| [PS3 Developer Wiki: Keys](https://www.psdevwiki.com/ps3/Keys) | Key documentation, including the **PS3 PUP HMAC** section needed to verify firmware PUPs. |
| [Sonyk/ps3keys: pup-hmac](https://github.com/Sonyk/ps3keys/blob/master/pup-hmac) | An alternative source of the PUP HMAC value as a 64-byte binary file. This binary file must be converted to 128 hexadecimal characters before adding it to the text key file. |

To set up the importer manually:

1. Create `runtime/keys/` in your checkout. Save the raw ArtemisPS3 text file
   there as `ps3.keys`.
2. For firmware PUP import, check whether the file already has a `[pup_hmac]`
   section. If it does not, append the following block and replace the
   placeholder with the 128 hexadecimal characters from the wiki's **PS3 PUP
   HMAC** section (without spaces or line breaks):

   ```ini
   [pup_hmac]
   type=OTHER
   key=<64-byte PUP HMAC value as 128 hexadecimal characters>
   ```

3. Open BuzzSetup. The wizard selects `runtime/keys/ps3.keys` from its build
   sources folder automatically. If you store the file elsewhere, choose it
   under **Decryption keys**, or pass its full path with `--keys` on the command line.

Keep your key file in the ignored directory or outside the repository. The
download button uses the raw ArtemisPS3 and Sonyk files listed above.
Disc-sector keys (`.dkey`) and account-license files (`.rap` or `.rif`) serve
different purposes and cannot replace this key file.

## Private key-file formats

The repository intentionally contains no real decryption key database. Store
your keys outside the repository or in its ignored `runtime/keys/` directory.
The key file is data, not another executable or a running service.

Two text formats are accepted:

- A scetool-style key file with `[section]` blocks, `type=SELF`/`type=PKG`,
  `revision` (hex), `self_type`, `erk` and `riv`. Repeated section names for
  different revisions are supported. SELF types include `APP` and `NPDRM`.
  Named `[NP_klic_key]` and `[NP_klic_free]` blocks use `key=<hex>`.
- A JSON object with `format: 1`, a `roots` array and a `named` object, as
  illustrated below. Numbers are decimal; byte values are hexadecimal strings.

```json
{
  "format": 1,
  "roots": [
    {"category": 1, "self_type": 4, "revision": 0, "erk": "<32 bytes in hex>", "riv": "<16 bytes in hex>"},
    {"category": 1, "self_type": 8, "revision": 0, "erk": "<32 bytes in hex>", "riv": "<16 bytes in hex>"},
    {"category": 3, "self_type": 0, "revision": 0, "erk": "<32 bytes in hex>", "riv": "<16 bytes in hex>"}
  ],
  "named": {
    "pup_hmac": "<64 bytes in hex>",
    "np_klic_key": "<16 bytes in hex>",
    "np_klic_free": "<16 bytes in hex>"
  }
}
```

These placeholders are not usable keys. Only include the entries your inputs
require: disc EBOOTs need their application SELF root, free-license update
EBOOTs also need the NPDRM root and named NPDRM keys, and firmware PUPs need
the firmware package root (`category: 3`) and `pup_hmac`. A scetool key file
may lack the PUP HMAC entry; add a `[pup_hmac]` block with `type=OTHER` and
`key=<64 bytes in hex>`. No public/private signing keys or curve files are
needed for extraction. Already decrypted ELF and installed `dev_flash`
inputs do not require keys (pass the ELF through `--update` if necessary).

## Supported inputs and checks

- PS3 big-endian ELF64 and SELF EBOOTs, including free-license NPDRM disc
  updates. AES-256-CBC root metadata, AES-128-CTR sections, and bounded zlib
  decompression run in-process. Extracted program sections are checked against
  their SHA-1/HMAC-SHA-1/HMAC-SHA-256 digests. The reconstructed ELF must match
  an existing supported game/profile SHA-256 before its stage is completed.
- Full PS3 firmware PUPs: the header and update archive HMACs are checked;
  `dev_flash_*` firmware packages are decrypted and their TAR payloads unpacked.
  The required `flashATRAC.pic` code hash and actual font files are checked
  before the completed `dev_flash` directory is published.
- PS3 retail/debug update PKGs: the existing SDK keystream is reused in-process,
  with bounded chunked reads, strict paths and title-ID validation before
  extraction. Package signatures are not verified; executable hashes and
  runtime content checks remain the compatibility guards.

Source files are read-only. Outputs stay in `runtime/setup/sessions/`.
Imports reject archive traversal, links/reparse points in output paths,
Windows filename aliases, colliding file names and invalid/oversized ranges.
Cancellation is checked during hashing, archive iteration, section decoding
and PKG chunks. Incomplete firmware stays in an unpublished staging directory;
it can be retained after cancellation, and resume starts a fresh extraction.

Account-licensed PSN executables, ELF32/SPU SELF extraction, custom firmware
layouts and unrecognized game versions are outside this importer's supported
scope. SELF signing certificates are not verified.
This does not expand the runtime's supported game/firmware identities.

## Format references

The parsers were written from the public descriptions of
[Certified Files](https://www.psdevwiki.com/ps3/Certified_File),
[SELF/SPRX](https://www.psdevwiki.com/ps3/SELF_-_SPRX),
[PUP](https://www.psdevwiki.com/ps3/Playstation_Update_Package_(PUP)) and
[PKG](https://www.psdevwiki.com/ps3/PKG_files). No code from RPCS3 or scetool
was copied or translated into the importer. The PS3 ISO region parsing and
sector IV layout follow the format documented in [PS3Dec](https://github.com/al3xtjames/PS3Dec/blob/master/src/PS3Dec.c).
