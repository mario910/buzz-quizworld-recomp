"""Question Studio bridge for BuzzToolkit Chatterbox TTS, pronunciation rules,
word testing (`voice_trainer.say`), voice training (`voice_trainer.run`),
voice reports (`voice_trainer.report`), and AMD/CUDA GPU checks.
"""
import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import unicodedata
from pathlib import Path

for _stream in (sys.stdout, sys.stderr):
    if hasattr(_stream, "reconfigure"):
        _stream.reconfigure(encoding="utf-8", errors="replace")

PACK_TO_ISO = {
    "GBR": "en", "INE": "en", "ESP": "es", "PRT": "pt", "DEU": "de", "FRA": "fr",
    "ITA": "it", "NLD": "nl", "RUS": "ru", "POL": "pl", "CZE": "cs", "CRO": "hr",
    "GRC": "el",
}
ISO_TO_PACK = {
    "en": "GBR", "es": "ESP", "pt": "PRT", "de": "DEU", "fr": "FRA",
    "it": "ITA", "nl": "NLD", "ru": "RUS", "pl": "POL", "cs": "CZE", "hr": "CRO",
    "el": "GRC",
}


def iso_code(lang: str) -> str:
    raw = (lang or "en").strip()
    up = raw.upper()
    if up in PACK_TO_ISO:
        return PACK_TO_ISO[up]
    return raw.replace("_", "-").split("-", 1)[0].lower() or "en"


def pack_code(lang: str) -> str:
    raw = (lang or "en").strip()
    up = raw.upper()
    if up in PACK_TO_ISO:
        return "GBR" if up == "INE" else up
    iso = iso_code(raw)
    return ISO_TO_PACK.get(iso, up[:3] or "GBR")


def disc_code(lang: str) -> str:
    p = pack_code(lang)
    return "INE" if p == "GBR" else p


_PAUSE = re.compile(r"\s*\[\s*pause(?:\s+(\d+(?:[.,]\d+)?)\s*s?)?\s*\]\s*", re.I)


def _pause_parts(spoken: str):
    """[(text, seconds of silence after it)] for a line with [pause] markers."""
    parts = []
    pos = 0
    for m in _PAUSE.finditer(spoken):
        seconds = float((m.group(1) or "0.5").replace(",", "."))
        parts.append((spoken[pos:m.start()].strip(), max(0.05, min(5.0, seconds))))
        pos = m.end()
    parts.append((spoken[pos:].strip(), 0.0))
    merged = []
    for text, pause in parts:
        if text:
            merged.append([text, pause])
        elif merged:
            merged[-1][1] += pause
        elif pause:
            merged.append(["", pause])
    return [(t, p) for t, p in merged]


def _pause_line(parts):
    """One line for a single generation pass, and (character position, seconds)
    for each pause. A pause without punctuation before it gets a comma, so the
    voice leaves a short natural gap there that can be stretched."""
    # Silence before the first word or after the last one is trimmed by
    # mastering, so only pauses between words count.
    text, spots, waiting = "", [], 0.0
    for line, pause in parts:
        line = line.strip()
        if line:
            if waiting:
                if text[-1] not in ",.;:!?…":
                    text += ","
                spots.append((len(text), waiting))
            text = f"{text} {line}" if text else line
            waiting = 0.0
        if pause and text:
            waiting += pause
    return text, spots


def _place_pauses(x, sr, text, spots):
    """Gives each pause exactly its length by stretching a real gap between
    words. Every punctuation break in the line (not only those with a pause)
    is matched in order to the quiet gaps of the take, long gaps first, so a
    pause cannot land on the short silence inside a word (the closure of p, t,
    k...). A pause with no real gap for it is left out rather than cut into a
    word."""
    import numpy as np

    x = np.asarray(x, np.float32).reshape(-1)
    win = max(1, int(sr * 0.01))
    frames = len(x) // win
    if frames < 10 or not spots:
        return x
    rms = np.sqrt(np.mean(x[:frames * win].reshape(frames, win).astype(np.float64) ** 2, axis=1) + 1e-12)
    db = 20 * np.log10(rms / (rms.max() + 1e-12))
    loud = np.nonzero(db > -35)[0]
    if not len(loud):
        return x
    first, last = int(loud[0]), int(loud[-1])
    quiet = db < -38
    runs, i = [], first
    while i <= last:
        if quiet[i]:
            j = i
            while j <= last and quiet[j]:
                j += 1
            if j - i >= 5:  # 50 ms or more
                runs.append((i, j))
            i = j
        else:
            i += 1
    if not runs:
        return x

    # Where each break should fall: by its share of the line's letters, on a
    # timeline of speech only (the gaps themselves take no letters).
    letters = [k for k, c in enumerate(text) if c.isalnum()]
    total = max(1, len(letters))
    spot_at = {}
    for pos, pause in spots:
        spot_at[pos] = spot_at.get(pos, 0.0) + pause
    breaks = sorted(set(spot_at) | {m.end() for m in re.finditer(r"[,.;:!?…]+(?=\s)", text)})
    speech = np.ones(last - first + 1, bool)
    for a, b in runs:
        if b - a >= 12:
            speech[a - first:b - first] = False
    cum = np.cumsum(speech)
    n_speech = max(1, int(cum[-1]))

    def expected(pos):
        share = sum(1 for k in letters if k < pos) / total
        return first + int(np.searchsorted(cum, share * n_speech))

    slots = [(expected(pos), pos in spot_at, pos) for pos in breaks]
    span = max(1, last - first)

    def cost(slot, run):
        a, b = run
        d = abs((a + b) / 2 - slot[0])
        if d > 0.2 * span + 25:
            return None
        length = b - a
        return 3.0 * d / span + (max(0, 20 - length) / 20) ** 2 * 2.5

    # Monotonic matching of breaks to gaps (dynamic programming). A break may
    # stay without a gap (cheap for plain punctuation, dear for a pause).
    n, m = len(slots), len(runs)
    INF = float("inf")
    dp = [[INF] * (m + 1) for _ in range(n + 1)]
    back = [[None] * (m + 1) for _ in range(n + 1)]
    for j in range(m + 1):
        dp[0][j] = 0.0
    for i in range(1, n + 1):
        skip = 1.6 if slots[i - 1][1] else 0.4
        for j in range(m + 1):
            best, how = dp[i - 1][j] + skip, ("skip",)
            if j and dp[i][j - 1] < best:
                best, how = dp[i][j - 1], ("free",)
            if j:
                c = cost(slots[i - 1], runs[j - 1])
                if c is not None and dp[i - 1][j - 1] + c < best:
                    best, how = dp[i - 1][j - 1] + c, ("take",)
            dp[i][j], back[i][j] = best, how
    chosen = {}
    i, j = n, m
    while i > 0:
        how = back[i][j]
        if how[0] == "take":
            chosen[slots[i - 1][2]] = runs[j - 1]
            i, j = i - 1, j - 1
        elif how[0] == "free":
            j -= 1
        else:
            i -= 1
    cuts = []
    for pos in sorted(spot_at):
        if pos in chosen:
            a, b = chosen[pos]
            cuts.append((a * win, b * win, spot_at[pos]))
        else:
            print(f"buzz-host-voice-warning:no gap between words for a pause at character {pos}; left out",
                  flush=True)
    fade = int(sr * 0.008)
    out, pos = [], 0
    for a, b, pause in cuts:
        seg = x[pos:a].copy()
        if pos and len(seg) > fade:
            seg[:fade] *= np.linspace(0, 1, fade, dtype=np.float32)
        if len(seg) > fade:
            seg[-fade:] *= np.linspace(1, 0, fade, dtype=np.float32)
        out += [seg, np.zeros(int(round(pause * sr)), np.float32)]
        pos = b
    seg = x[pos:].copy()
    if pos and len(seg) > fade:
        seg[:fade] *= np.linspace(0, 1, fade, dtype=np.float32)
    out.append(seg)
    return np.concatenate(out)


def _base_line(text: str) -> str:
    s = unicodedata.normalize("NFC", str(text or "")).strip()
    if s.isupper():
        s = s.lower()
        if any("\u0370" <= c <= "\u03ff" for c in s):
            s = re.sub(r"(?<=[^\W\d_])σ(?![^\W\d_])", "ς", s)
        s = s[:1].upper() + s[1:]
    return s


def _host_line(text: str, pronounce=None, say=None) -> str:
    src = say if (say is not None and str(say).strip()) else text
    s = _base_line(src)
    words = {}
    if isinstance(pronounce, dict):
        for k, v in pronounce.items():
            kk = unicodedata.normalize("NFC", str(k)).strip()
            vv = unicodedata.normalize("NFC", str(v)).strip()
            if kk and vv:
                words[kk.casefold()] = (kk, vv)
    if words:
        alts = []
        for k in sorted(words, key=len, reverse=True):
            pre = r"(?<!\w)" if (k[:1].isalnum() or k[:1] == "_") else ""
            post = r"(?!\w)" if (k[-1:].isalnum() or k[-1:] == "_") else ""
            alts.append(pre + re.escape(k) + post)
        pat = re.compile("(" + "|".join(alts) + ")", re.I)

        def repl(m):
            _, new = words.get(m.group(0).casefold(), (m.group(0), m.group(0)))
            if m.group(0)[:1].isupper() and new[:1].islower():
                new = new[:1].upper() + new[1:]
            return new

        s = pat.sub(repl, s)
    return s


def _unmatched_pronounce(text: str, pronounce=None, say=None):
    if not isinstance(pronounce, dict) or not pronounce:
        return []
    base = _base_line(say if (say is not None and str(say).strip()) else text)
    out = []
    for k, v in pronounce.items():
        kk = unicodedata.normalize("NFC", str(k)).strip()
        vv = unicodedata.normalize("NFC", str(v)).strip()
        if not kk or not vv:
            continue
        pre = r"(?<!\w)" if (kk[:1].isalnum() or kk[:1] == "_") else ""
        post = r"(?!\w)" if (kk[-1:].isalnum() or kk[-1:] == "_") else ""
        if not re.search(pre + re.escape(kk.casefold()) + post, base, re.I):
            out.append(kk)
    return out


def _preview_line(text: str, lang: str, pronounce=None, say=None):
    import buzz_numbers
    import buzz_pronounce
    import buzz_respell

    spoken = _host_line(text, pronounce=pronounce, say=say)
    pcode = pack_code(lang)
    iso = buzz_pronounce.ISO.get(pcode, iso_code(lang))
    buzz_pronounce._CACHE.pop(iso, None)
    rules = buzz_pronounce.rules(iso)
    def prepare(part):
        out = rules.apply_words(unicodedata.normalize("NFC", part))
        if rules.numbers_on(iso):
            try:
                out = buzz_numbers.spell_numbers(out, iso)
            except ImportError:
                pass
        out = rules.apply_letters(out)
        return buzz_respell.respell(out, iso)

    pieces = []
    for text_part, pause in _pause_parts(spoken):
        if text_part:
            pieces.append(prepare(text_part))
        if pause:
            pieces.append(f"[pause {pause:g}]")
    prepared = " ".join(pieces)
    tts_tag = buzz_respell.RESPELL.get(iso, iso)
    return {
        "spoken": spoken,
        "prepared": prepared,
        "unmatched": _unmatched_pronounce(text, pronounce=pronounce, say=say),
        "problems": list(rules.problems),
        "numbers": "words" if rules.numbers_on(iso) else "digits",
        "lang": pcode,
        "iso": iso,
        "ttsTag": tts_tag,
    }


def _ensure_pron_file(toolkit: Path, lang: str) -> Path:
    import buzz_pronounce

    pcode = pack_code(lang)
    target = Path(buzz_pronounce.path_for(pcode))
    if not target.exists():
        target.parent.mkdir(parents=True, exist_ok=True)
        example = toolkit / "pronunciation" / "_EXAMPLE.txt"
        body = example.read_text(encoding="utf-8") if example.is_file() else (
            "# notes start with #\nnumbers = words\n\n[words]\n\n[letters]\n"
        )
        target.write_text(
            f"# Pronunciation list for {pcode} - this file is yours; updates never replace it.\n\n{body}",
            encoding="utf-8",
        )
    return target


def _apply_device_env(device: str, no_miopen: bool):
    dev = (device or "auto").strip().lower()
    if dev in ("cuda", "cpu", "mps"):
        os.environ["BUZZ_TRAIN_DEVICE"] = dev
    else:
        os.environ.pop("BUZZ_TRAIN_DEVICE", None)
    if no_miopen:
        os.environ["BUZZ_NO_MIOPEN"] = "1"
    else:
        os.environ.pop("BUZZ_NO_MIOPEN", None)


def _load_cloner(model_dir: str, reference: str, lang_iso: str, device: str, no_miopen: bool, exaggeration: float):
    _apply_device_env(device, no_miopen)
    from voice_trainer.data import pick_device  # configures AMD MIOpen flags early
    import buzz_tts_clone

    dev = device if device in ("cuda", "cpu", "mps") else pick_device()
    model = buzz_tts_clone.load(model_dir or None, device=dev, lang=None if lang_iso == "en" else lang_iso)
    model.prepare_conditionals(reference, exaggeration=exaggeration)
    return model, dev, buzz_tts_clone


def _write_wav_atomic(samples, sr: int, destination: str, master: bool):
    dest = Path(destination)
    dest.parent.mkdir(parents=True, exist_ok=True)
    partial = dest.with_suffix(".partial.wav")
    if master:
        import buzz_tools
        import buzz_voice
        import numpy as np
        import soundfile as sf

        if buzz_tools.find_ffmpeg():
            tmp_raw = dest.with_suffix(".raw.wav")
            try:
                sf.write(str(tmp_raw), np.clip(samples * 32767, -32768, 32767).astype("<i2"), sr, subtype="PCM_16")
                s48 = buzz_voice._load_48k(str(tmp_raw))
                prepared = buzz_voice.prepare(s48, 0.0)
                pcm = np.clip(np.rint(prepared), -32768, 32767).astype("<i2")
                sf.write(str(partial), pcm, buzz_voice.RATE, subtype="PCM_16")
                partial.replace(dest)
                return
            finally:
                if tmp_raw.exists():
                    tmp_raw.unlink()
    try:
        import numpy as np
        import soundfile as sf

        sf.write(str(partial), np.clip(samples * 32767, -32768, 32767).astype("<i2"), sr, subtype="PCM_16")
    except ImportError:
        import array
        import wave

        pcm = array.array("h", (max(-32768, min(32767, int(round(float(x) * 32767)))) for x in samples))
        with wave.open(str(partial), "wb") as wf:
            wf.setnchannels(1)
            wf.setsampwidth(2)
            wf.setframerate(int(sr))
            wf.writeframes(pcm.tobytes())
    partial.replace(dest)


def cmd_list_voices(toolkit: Path, args):
    import buzz_pronounce

    models_dir = toolkit / "voice_models"
    refs_dir = toolkit / "voice_refs"
    voices = []
    if models_dir.is_dir():
        for entry in sorted(models_dir.iterdir()):
            if not entry.is_dir():
                continue
            ref = entry / "reference.wav"
            if not ref.is_file():
                continue
            info_path = entry / "info.json"
            info = {}
            if info_path.is_file():
                try:
                    info = json.loads(info_path.read_text(encoding="utf-8"))
                except Exception:
                    info = {}
            lang_code = str(info.get("lang") or "").upper()
            if not lang_code:
                m = re.search(r"_([A-Za-z]{3})$", entry.name)
                lang_code = m.group(1).upper() if m else "GBR"
            report_path = entry / "VOICE_REPORT.txt"
            voices.append({
                "id": f"model:{entry.name}",
                "name": entry.name,
                "lang": pack_code(lang_code),
                "iso": iso_code(lang_code),
                "trained": (entry / "s3gen_flow.pt").is_file(),
                "hasLora": (entry / "t3_lora").is_dir(),
                "modelDir": str(entry),
                "reference": str(ref),
                "workDir": str(info.get("work") or ""),
                "s3genSteps": info.get("s3gen_steps"),
                "t3Steps": info.get("t3_steps"),
                "hasReport": report_path.is_file(),
                "reportPath": str(report_path),
            })
    if refs_dir.is_dir():
        for wav in sorted(refs_dir.glob("*.wav")):
            voices.append({
                "id": f"ref:{wav.stem}",
                "name": f"{wav.stem} (reference)",
                "lang": "",
                "iso": "",
                "trained": False,
                "hasLora": False,
                "modelDir": "",
                "reference": str(wav),
                "workDir": "",
                "s3genSteps": None,
                "t3Steps": None,
                "hasReport": False,
                "reportPath": "",
            })
    pcode = pack_code(args.lang)
    iso = buzz_pronounce.ISO.get(pcode, iso_code(args.lang))
    pron_path = Path(buzz_pronounce.path_for(pcode))
    print(json.dumps({
        "voices": voices,
        "lang": pcode,
        "iso": iso,
        "discLang": disc_code(args.lang),
        "pronunciationPath": str(pron_path),
        "pronunciationExists": pron_path.is_file(),
    }, ensure_ascii=False))


def cmd_preview(_toolkit: Path, args):
    req = json.loads(Path(args.input).read_text(encoding="utf-8-sig"))
    res = _preview_line(
        req.get("text", ""),
        req.get("lang", "en"),
        pronounce=req.get("pronounce") or None,
        say=req.get("say") or None,
    )
    print(json.dumps(res, ensure_ascii=False))


def cmd_pron_file(toolkit: Path, args):
    import buzz_pronounce

    pcode = pack_code(args.lang)
    iso = buzz_pronounce.ISO.get(pcode, iso_code(args.lang))
    path = _ensure_pron_file(toolkit, args.lang)
    if args.op == "save":
        req = json.loads(Path(args.input).read_text(encoding="utf-8-sig"))
        path.write_text(str(req.get("text", "")), encoding="utf-8", newline="\n")
    buzz_pronounce._CACHE.pop(iso, None)
    rules = buzz_pronounce.rules(iso)
    print(json.dumps({
        "path": str(path),
        "lang": pcode,
        "iso": iso,
        "text": path.read_text(encoding="utf-8-sig"),
        "problems": list(rules.problems),
        "numbers": "words" if rules.numbers_on(iso) else "digits",
        "count": rules.count(),
    }, ensure_ascii=False))


def cmd_generate(_toolkit: Path, args):
    req = json.loads(Path(args.input).read_text(encoding="utf-8-sig"))
    iso = iso_code(req.get("language", "en"))
    model_dir = req.get("modelDir") or ""
    reference = req.get("reference") or ""
    verify = bool(req.get("verify", False))
    # Generate for one question: all 4 takes are kept (not only the best) so the
    # user can listen to each one and choose.
    keep_takes = bool(req.get("keepTakes", False))
    master = bool(req.get("master", True))
    device = req.get("device", "auto")
    no_miopen = bool(req.get("noMiopen", False))
    opts = {
        "exaggeration": float(req.get("exaggeration", 0.5)),
        "cfg": float(req.get("cfg", 0.5)),
        "temperature": float(req.get("temperature", 0.8)),
        "seed": int(req.get("seed", 1234)),
    }
    jobs = req.get("jobs") or []
    if not jobs:
        return
    if not reference or not Path(reference).is_file():
        raise RuntimeError(f"Missing reference audio: {reference}")

    model, dev, buzz_tts_clone = _load_cloner(
        model_dir, reference, iso, device, no_miopen, opts["exaggeration"]
    )
    print(f"buzz-host-voice-device:{dev}", flush=True)

    whisper_model = None
    buzz_tts_verify = None
    if verify:
        import librosa  # noqa: F401
        import whisper
        import buzz_tts_verify as _verify_mod

        buzz_tts_verify = _verify_mod
        w_name = "small.en" if iso == "en" else "small"
        whisper_model = whisper.load_model(w_name)

    with tempfile.TemporaryDirectory() as td:
        for index, job in enumerate(jobs):
            spoken = _host_line(job.get("text", ""), job.get("pronounce"), job.get("say"))
            if not spoken.strip():
                print(f"buzz-host-voice:{index}", flush=True)
                continue

            takes = []

            def best_of(line, part):
                best = (None, None, "", 0)
                max_takes = 4 if keep_takes or (verify and whisper_model is not None) else 1
                for take in range(max_takes):
                    samples = buzz_tts_clone.generate(model, line, opts, take=take)
                    if keep_takes:
                        takes.append({"samples": samples, "take": take})
                    if whisper_model is None:
                        if keep_takes:
                            if best[0] is None:
                                best = (samples, None, "", take)
                            continue
                        return samples, None, "", take
                    import numpy as np
                    import soundfile as sf

                    tmp_wav = os.path.join(td, f"{index}_{part}_{take}.wav")
                    sf.write(tmp_wav, np.clip(samples * 32767, -32768, 32767).astype("<i2"), model.sr, subtype="PCM_16")
                    audio = librosa.load(tmp_wav, sr=16000, mono=True)[0]
                    hyp = whisper_model.transcribe(audio, language=iso, fp16=False, temperature=0.0)["text"].strip()
                    score = buzz_tts_verify.wer(line, hyp)
                    if keep_takes:
                        takes[-1].update(wer=round(score, 3), heard=hyp)
                        if best[1] is not None and best[1] <= 0.15:
                            continue  # the take in use stays the one chosen without keepTakes
                    if best[1] is None or score < best[1]:
                        best = (samples, score, hyp, take)
                    if score <= 0.15 and not keep_takes:
                        break
                return best

            # "[pause]" / "[pause 0.1]" markers: the whole line is generated in one
            # pass, so it keeps one flowing intonation, and each pause then gets
            # exactly its length.
            parts = _pause_parts(spoken)
            if any(pause for _, pause in parts):
                line, spots = _pause_line(parts)
            else:
                line, spots = spoken, []
            best_samples, best_wer, best_heard, best_take = best_of(line, 0)
            if best_samples is not None and spots:
                best_samples = _place_pauses(best_samples, model.sr, line, spots)
            if best_samples is not None:
                _write_wav_atomic(best_samples, model.sr, job["destination"], master=master)
                meta = {"index": index, "spoken": spoken, "take": best_take}
                if best_wer is not None:
                    meta["wer"] = round(best_wer, 3)
                    meta["heard"] = best_heard
                print("buzz-host-voice-meta:" + json.dumps(meta, ensure_ascii=False), flush=True)
                if keep_takes and len(takes) > 1:
                    stem = os.path.splitext(job["destination"])[0]
                    listed = []
                    for t in takes:
                        x = t["samples"]
                        if spots:
                            x = _place_pauses(x, model.sr, line, spots)
                        path = f"{stem}.take{t['take'] + 1}.wav"
                        _write_wav_atomic(x, model.sr, path, master=master)
                        listed.append({"path": path, "take": t["take"], "wer": t.get("wer"),
                                       "heard": t.get("heard", ""), "best": t["take"] == best_take})
                    print("buzz-host-voice-takes:" + json.dumps({"index": index, "takes": listed},
                                                                ensure_ascii=False), flush=True)
            print(f"buzz-host-voice:{index}", flush=True)


def cmd_say(_toolkit: Path, args):
    import buzz_pronounce
    import buzz_respell

    req = json.loads(Path(args.input).read_text(encoding="utf-8-sig"))
    text = str(req.get("text") or "").strip()
    if not text:
        raise RuntimeError("Enter a word or line to test.")
    pcode = pack_code(req.get("lang", "en"))
    iso = buzz_pronounce.ISO.get(pcode, iso_code(req.get("lang", "en")))
    buzz_pronounce._CACHE.pop(iso, None)
    rules = buzz_pronounce.rules(iso)
    try:
        prepared, tts_tag = buzz_respell.prepare(text, iso)
    except ImportError:
        prev = _preview_line(text, req.get("lang", "en"))
        prepared, tts_tag = prev["prepared"], prev["ttsTag"]
    result = {
        "text": text,
        "prepared": prepared,
        "ttsTag": tts_tag,
        "problems": list(rules.problems),
        "takes": [],
        "realClips": [],
    }
    if req.get("showOnly"):
        print(json.dumps(result, ensure_ascii=False))
        return

    out_dir = Path(req["outDir"])
    out_dir.mkdir(parents=True, exist_ok=True)
    model_dir = str(req.get("modelDir") or "")
    reference = str(req.get("reference") or "")
    if not reference and model_dir:
        reference = str(Path(model_dir) / "reference.wav")
    if not reference or not Path(reference).is_file():
        raise RuntimeError(f"Missing reference audio: {reference}")

    takes = max(1, min(6, int(req.get("takes", 3))))
    opts = {
        "exaggeration": float(req.get("exaggeration", 0.5)),
        "cfg": float(req.get("cfg", 0.5)),
        "temperature": float(req.get("temperature", 0.8)),
        "seed": 1234,
    }
    model, _dev, buzz_tts_clone = _load_cloner(
        model_dir, reference, iso, req.get("device", "auto"), bool(req.get("noMiopen", False)), opts["exaggeration"]
    )
    for k in range(takes):
        wav = out_dir / f"take{k + 1}.wav"
        samples = buzz_tts_clone.generate(model, text, opts, take=k)
        _write_wav_atomic(samples, model.sr, str(wav), master=bool(req.get("master", False)))
        result["takes"].append(str(wav))

    work_dir = str(req.get("workDir") or "")
    if not work_dir and model_dir and (Path(model_dir) / "info.json").is_file():
        info = json.loads((Path(model_dir) / "info.json").read_text(encoding="utf-8-sig"))
        work_dir = str(info.get("work") or "")
    if work_dir and not Path(work_dir).is_absolute():
        work_dir = str(_toolkit / work_dir)
    if req.get("includeReal") and work_dir and (Path(work_dir) / "manifest.jsonl").is_file():
        import soundfile as sf
        import numpy as np
        from voice_trainer.say import real_clips

        hits = real_clips(work_dir, text, n=3)
        for idx, hit in enumerate(hits, 1):
            flac = Path(work_dir) / "audio" / f"{hit['id']}.flac"
            if not flac.is_file():
                continue
            wav_out = out_dir / f"real_{idx}.wav"
            data, sr = sf.read(str(flac), dtype="float32")
            sf.write(str(wav_out), np.clip(data * 32767, -32768, 32767).astype("<i2"), sr, subtype="PCM_16")
            result["realClips"].append({"path": str(wav_out), "text": hit.get("text", "")})
    print(json.dumps(result, ensure_ascii=False))


def _extract_report_lines(raw_lines):
    out = []
    for entry in raw_lines or []:
        if isinstance(entry, dict):
            s = _host_line(entry.get("text", ""), entry.get("pronounce"), entry.get("say"))
            s = " ".join(t for t, _ in _pause_parts(s) if t)
        else:
            s = str(entry or "").strip()
        if s.strip():
            out.append(s)
    return out


def cmd_report(toolkit: Path, args):
    from voice_trainer import report as report_mod

    req = json.loads(Path(args.input).read_text(encoding="utf-8-sig"))
    model_dir = Path(req["modelDir"])
    if not (model_dir / "info.json").is_file():
        raise RuntimeError(f"Missing info.json in {model_dir}")
    info = json.loads((model_dir / "info.json").read_text(encoding="utf-8-sig"))
    lang = str(info.get("lang") or pack_code(req.get("lang", "en"))).upper()

    work_override = str(req.get("workDir") or "").strip()
    studio_lines = _extract_report_lines(req.get("studioLines"))

    orig_pack_lines = report_mod.pack_lines

    def combined_pack_lines(target_lang):
        lines, nproj = orig_pack_lines(target_lang)
        if studio_lines and target_lang.upper() in (lang, pack_code(req.get("lang", ""))):
            lines = list(lines) + studio_lines
            nproj += 1
        return lines, nproj

    report_mod.pack_lines = combined_pack_lines
    orig_work = info.get("work")
    patched_info = False
    if work_override:
        work_p = Path(work_override)
        if not work_p.is_absolute():
            work_p = toolkit / work_p
        if (work_p / "manifest.jsonl").is_file():
            orig_p = Path(str(orig_work)) if orig_work else None
            if orig_p and not orig_p.is_absolute():
                orig_p = toolkit / orig_p
            if not orig_p or not (orig_p / "manifest.jsonl").is_file() or work_p.resolve() != orig_p.resolve():
                info["work"] = str(work_p)
                (model_dir / "info.json").write_text(json.dumps(info, indent=1), encoding="utf-8")
                patched_info = True
    try:
        text = report_mod.build(str(model_dir))
        out = model_dir / "VOICE_REPORT.txt"
        out.write_text(text, encoding="utf-8")
    finally:
        report_mod.pack_lines = orig_pack_lines
        if patched_info:
            info["work"] = orig_work
            (model_dir / "info.json").write_text(json.dumps(info, indent=1), encoding="utf-8")

    print(json.dumps({"path": str(out), "text": text}, ensure_ascii=False))


def cmd_gpu_check(_toolkit: Path, args):
    _apply_device_env(args.device, args.no_miopen)
    from voice_trainer import gpu_check

    if args.cpu:
        rc = gpu_check.cpu()
    else:
        rc = gpu_check.gpu()
    sys.exit(rc)


def cmd_train(toolkit: Path, args):
    req = json.loads(Path(args.input).read_text(encoding="utf-8-sig"))
    cmd = [
        sys.executable, "-u", "-m", "voice_trainer.run",
        "--disc", req["discDir"],
        "--work", req["workDir"],
        "--name", req["modelName"],
        "--lang", disc_code(req.get("lang", "en")),
        "--preset", req.get("preset", "standard"),
    ]
    for pak in req.get("packs") or []:
        cmd += ["--pack", pak]
    if req.get("preview"):
        cmd.append("--preview")
    if req.get("retext"):
        cmd.append("--retext")
    if req.get("retrainS3gen"):
        cmd.append("--retrain-s3gen")
    if req.get("retrainT3"):
        cmd.append("--retrain-t3")
    if req.get("noMiopen"):
        cmd.append("--no-miopen")
    dev = (req.get("device") or "auto").strip().lower()
    if dev in ("auto", "cuda", "cpu", "mps"):
        cmd += ["--device", dev]

    env = os.environ.copy()
    env["PYTHONIOENCODING"] = "utf-8"
    env["PYTHONUNBUFFERED"] = "1"
    proc = subprocess.Popen(
        cmd,
        cwd=str(toolkit),
        env=env,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
        encoding="utf-8",
        errors="replace",
    )
    assert proc.stdout is not None
    for line in proc.stdout:
        print(line, end="", flush=True)
    rc = proc.wait()
    if rc == 0 and not req.get("preview"):
        model_dir = toolkit / "voice_models" / req["modelName"]
        studio_lines = _extract_report_lines(req.get("studioLines"))
        if model_dir.is_dir() and studio_lines:
            # Refresh VOICE_REPORT.txt including current Studio project lines.
            report_in = Path(args.input).with_name("report_post.json")
            report_in.write_text(json.dumps({
                "modelDir": str(model_dir),
                "workDir": req["workDir"],
                "lang": req.get("lang", "en"),
                "studioLines": studio_lines,
            }, ensure_ascii=False), encoding="utf-8")
            try:
                cmd_report(toolkit, argparse.Namespace(input=str(report_in)))
            except Exception as exc:
                print(f"Post-training Studio report refresh skipped: {exc}", flush=True)
    sys.exit(rc)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--toolkit", required=True)
    ap.add_argument("--ffmpeg", default="")
    sub = ap.add_subparsers(dest="cmd", required=True)

    p_list = sub.add_parser("list-voices")
    p_list.add_argument("--lang", default="en")

    p_prev = sub.add_parser("preview")
    p_prev.add_argument("--input", required=True)

    p_pron = sub.add_parser("pron-file")
    p_pron.add_argument("--lang", required=True)
    p_pron.add_argument("--op", choices=["get", "save", "ensure"], default="get")
    p_pron.add_argument("--input", default="")

    p_gen = sub.add_parser("generate")
    p_gen.add_argument("--input", required=True)

    p_say = sub.add_parser("say")
    p_say.add_argument("--input", required=True)

    p_rep = sub.add_parser("report")
    p_rep.add_argument("--input", required=True)

    p_gpu = sub.add_parser("gpu-check")
    p_gpu.add_argument("--device", default="auto")
    p_gpu.add_argument("--no-miopen", action="store_true")
    p_gpu.add_argument("--cpu", action="store_true")

    p_train = sub.add_parser("train")
    p_train.add_argument("--input", required=True)

    args = ap.parse_args()
    toolkit = Path(args.toolkit).resolve()
    if not (toolkit / "buzz_voice.py").is_file():
        raise RuntimeError(f"Not a valid BuzzToolkit folder: {toolkit}")
    sys.path.insert(0, str(toolkit))

    if args.ffmpeg:
        os.environ["FFMPEG"] = args.ffmpeg
        ff_dir = str(Path(args.ffmpeg).resolve().parent)
        os.environ["PATH"] = ff_dir + os.pathsep + os.environ.get("PATH", "")
    else:
        bundled_ff = toolkit / "tools" / "ffmpeg" / "bin"
        if bundled_ff.is_dir():
            os.environ["PATH"] = str(bundled_ff) + os.pathsep + os.environ.get("PATH", "")

    dispatch = {
        "list-voices": cmd_list_voices,
        "preview": cmd_preview,
        "pron-file": cmd_pron_file,
        "generate": cmd_generate,
        "say": cmd_say,
        "report": cmd_report,
        "gpu-check": cmd_gpu_check,
        "train": cmd_train,
    }
    dispatch[args.cmd](toolkit, args)


if __name__ == "__main__":
    main()
