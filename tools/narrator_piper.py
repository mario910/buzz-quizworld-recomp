"""Quiz World language banks and optional local Piper voices."""

import json
import os
import re
import shutil
import sys
import tempfile
from pathlib import Path
from urllib.parse import quote
from urllib.request import urlopen

# The six Quiz World discs have 19 bank codes for 16 languages.
BANKS = {
    "AUS": "en_AU",
    "GBR": "en_GB",
    "INE": "en_GB",
    "USA": "en_US",
    "DEU": "de_DE",
    "FRA": "fr_FR",
    "ITA": "it_IT",
    "NLD": "nl_NL",
    "ESP": "es_ES",
    "PRT": "pt_PT",
    "DNK": "da_DK",
    "FIN": "fi_FI",
    "NOR": "no_NO",
    "SWE": "sv_SE",
    "CRO": "hr_HR",
    "CZE": "cs_CZ",
    "GRC": "el_GR",
    "POL": "pl_PL",
    "RUS": "ru_RU",
}
NAMES = {
    "en": "English",
    "de": "Deutsch",
    "fr": "Français",
    "it": "Italiano",
    "nl": "Nederlands",
    "es": "Español",
    "pt": "Português",
    "da": "Dansk",
    "fi": "Suomi",
    "no": "Norsk",
    "sv": "Svenska",
    "hr": "Hrvatski",
    "cs": "Čeština",
    "el": "Ελληνικά",
    "pl": "Polski",
    "ru": "Русский",
}
DEFAULTS = {
    "en": "en_GB-alan-medium",
    "de": "de_DE-thorsten-medium",
    "fr": "fr_FR-siwis-medium",
    "it": "it_IT-paola-medium",
    "nl": "nl_NL-pim-medium",
    "es": "es_ES-davefx-medium",
    "pt": "pt_PT-tugão-medium",
    "da": "da_DK-talesyntese-medium",
    "fi": "fi_FI-harri-medium",
    "no": "no_NO-talesyntese-medium",
    "sv": "sv_SE-alma-medium",
    "hr": "hr_HR-f1-medium",
    "cs": "cs_CZ-jirka-medium",
    "el": "el_GR-rapunzelina-medium",
    "pl": "pl_PL-gosia-medium",
    "ru": "ru_RU-irina-medium",
}
BASE = "https://huggingface.co/rhasspy/piper-voices/resolve/main/"
HR = "https://huggingface.co/joehope/hr_HR-f1-medium/resolve/8b748f06208c5afe4bc2e7de3b1191a81926dc68/fp32/"
if sys.platform == "darwin":
    DATA = Path.home() / "Library/Application Support"
elif os.name == "nt":
    DATA = Path(os.environ.get("LOCALAPPDATA", Path.home() / "AppData/Local"))
else:
    DATA = Path(os.environ.get("XDG_DATA_HOME") or Path.home() / ".local/share")
HOME = DATA / "BuzzRecomp/Narrator"


def locale(value):
    code = value.strip().replace("-", "_")
    code = BANKS.get(code.upper(), code)
    base, _, region = code.partition("_")
    base = {"nb": "no", "nn": "no"}.get(base.lower(), base.lower())
    if base not in NAMES:
        raise ValueError(f"Unknown Quiz World language: {value}")
    return base + ("_" + region.upper() if region else "")


def detected(game):
    if game:
        root = game.resolve().parent / "runtime"
        saves = root / "dev_hdd0/game"
        choices = list(saves.glob("*/USRDIR/PreviousLanguage.txt"))
        sfo = root / "disc/PS3_GAME/PARAM.SFO"
        if len(choices) > 1 and sfo.is_file():
            data = sfo.read_bytes()
            choices = [p for p in choices if p.parents[1].name.encode() in data]
        if len(choices) == 1:
            code = choices[0].read_bytes()[:3].decode("ascii", "ignore").upper()
            if code in BANKS:
                return BANKS[code]
    if os.getenv("PS3_LANG"):
        return locale(os.environ["PS3_LANG"])
    return None


def catalog(directory, refresh=False):
    index = directory / "voices.json"
    if refresh:
        directory.mkdir(parents=True, exist_ok=True)
        with urlopen(BASE + "voices.json", timeout=30) as resp:
            data = json.load(resp)
        if not isinstance(data, dict) or not data:
            raise ValueError("Invalid voice catalog")
        with tempfile.NamedTemporaryFile(
            dir=directory, delete=False, mode="w", encoding="utf-8"
        ) as f:
            json.dump(data, f)
        Path(f.name).replace(index)
    data = json.loads(index.read_text(encoding="utf-8")) if index.exists() else {}
    return {k: v for k, v in data.items() if k[:2] in NAMES} | {DEFAULTS["hr"]: {}}


def installed(directory):
    return [
        p.stem for p in directory.glob("*.onnx") if Path(str(p) + ".json").is_file()
    ]


def choices(directory, lang, online=False):
    available = set(installed(directory))
    if online:
        available.update(catalog(directory))
        available.update(DEFAULTS.values())
    family = lang.split("_")[0]
    preferred = "en_US-lessac-medium" if lang == "en_US" else DEFAULTS[family]
    return sorted(
        (v for v in available if v.startswith(family + "_")),
        key=lambda v: (
            not v.startswith(lang + "-") if "_" in lang else False,
            v != preferred,
            v,
        ),
    )


def publish_voice(staged, directory, voice):
    """Replace the model and its configuration together, or undo the first move."""
    model = directory / (voice + ".onnx")
    config = directory / (voice + ".onnx.json")
    backup = staged / "previous.onnx"
    previous = model.exists()
    if previous:
        shutil.copy2(model, backup)
    (staged / model.name).replace(model)
    try:
        (staged / config.name).replace(config)
    except OSError:
        if previous:
            backup.replace(model)
        else:
            model.unlink(missing_ok=True)
        raise


def download(directory, voice):
    if not re.fullmatch(r"[a-z]{2}_[A-Z]{2}-[\w]+-[\w-]+", voice):
        raise ValueError("Invalid voice ID")
    directory.mkdir(parents=True, exist_ok=True)
    data = catalog(directory)
    if voice not in data:
        data = catalog(directory, True)
    entry = data[voice]
    with tempfile.TemporaryDirectory(dir=directory) as tmp:
        for ext in (".onnx", ".onnx.json"):
            name = voice + ext
            if voice == DEFAULTS["hr"]:
                url = HR + name
                size = None
            else:
                key = next(k for k in entry["files"] if k.endswith("/" + name))
                size = entry["files"][key]["size_bytes"]
                url = BASE + quote(key) + "?download=true"
            path = Path(tmp) / name
            with urlopen(url, timeout=90) as resp, path.open("wb") as file:
                shutil.copyfileobj(resp, file)
            if not path.stat().st_size or (size and path.stat().st_size != size):
                raise ValueError(f"Incomplete download of {name}")
        config = json.loads(
            (Path(tmp) / (voice + ".onnx.json")).read_text(encoding="utf-8")
        )
        if "audio" not in config or "phoneme_id_map" not in config:
            raise ValueError("Invalid Piper configuration")
        publish_voice(Path(tmp), directory, voice)


def load_piper(path, speaker, speed):
    import numpy as np
    from piper_tts import PiperVoice, SynthesisConfig

    voice = PiperVoice.load(path, use_cuda=False)
    if not 0 <= speaker < voice.config.num_speakers:
        raise ValueError("Speaker index out of range")
    config = SynthesisConfig(
        speaker_id=speaker, length_scale=1 / speed, sentence_silence=0.15
    )

    def speak(text):
        chunks = [c.audio_float_array for c in voice.synthesize(text, config)]
        if not chunks:
            raise ValueError("No speech generated")
        return np.concatenate(chunks), voice.config.sample_rate

    return speak


# Localized prompts keep the benchmark in the selected voice's language.
PROMPTS = {
    "pl": (
        "Jak nazywa się stolica Polski?",
        "Która planeta znajduje się najbliżej Słońca?",
        "W którym roku po raz pierwszy człowiek stanął na powierzchni Księżyca?",
    ),
    "en": (
        "What is the capital of Poland?",
        "Which planet is closest to the Sun?",
        "In what year did humans first walk on the surface of the Moon?",
    ),
    "de": (
        "Wie heißt die Hauptstadt Polens?",
        "Welcher Planet ist der Sonne am nächsten?",
        "In welchem Jahr betrat zum ersten Mal ein Mensch den Mond?",
    ),
    "fr": (
        "Quelle est la capitale de la Pologne ?",
        "Quelle planète est la plus proche du Soleil ?",
        "En quelle année un être humain a-t-il marché sur la Lune pour la première fois ?",
    ),
    "it": (
        "Qual è la capitale della Polonia?",
        "Qual è il pianeta più vicino al Sole?",
        "In quale anno l'uomo ha camminato per la prima volta sulla Luna?",
    ),
    "nl": (
        "Wat is de hoofdstad van Polen?",
        "Welke planeet staat het dichtst bij de zon?",
        "In welk jaar zette voor het eerst een mens voet op de maan?",
    ),
    "es": (
        "¿Cuál es la capital de Polonia?",
        "¿Qué planeta está más cerca del Sol?",
        "¿En qué año pisó el ser humano la Luna por primera vez?",
    ),
    "pt": (
        "Qual é a capital da Polónia?",
        "Qual é o planeta mais próximo do Sol?",
        "Em que ano pisou o ser humano a Lua pela primeira vez?",
    ),
    "da": (
        "Hvad hedder Polens hovedstad?",
        "Hvilken planet er tættest på Solen?",
        "I hvilket år satte et menneske for første gang fod på Månen?",
    ),
    "fi": (
        "Mikä on Puolan pääkaupunki?",
        "Mikä planeetta on lähimpänä Aurinkoa?",
        "Minä vuonna ihminen käveli ensimmäistä kertaa Kuun pinnalla?",
    ),
    "no": (
        "Hva heter hovedstaden i Polen?",
        "Hvilken planet er nærmest sola?",
        "Hvilket år satte et menneske foten på månen for første gang?",
    ),
    "sv": (
        "Vad heter Polens huvudstad?",
        "Vilken planet ligger närmast solen?",
        "Vilket år satte en människa för första gången sin fot på månen?",
    ),
    "hr": (
        "Kako se zove glavni grad Poljske?",
        "Koji je planet najbliži Suncu?",
        "Koje je godine čovjek prvi put zakoračio na Mjesec?",
    ),
    "cs": (
        "Jak se jmenuje hlavní město Polska?",
        "Která planeta je nejblíže Slunci?",
        "Ve kterém roce člověk poprvé vstoupil na povrch Měsíce?",
    ),
    "el": (
        "Ποια είναι η πρωτεύουσα της Πολωνίας;",
        "Ποιος πλανήτης είναι πιο κοντά στον Ήλιο;",
        "Ποια χρονιά πάτησε για πρώτη φορά ο άνθρωπος στη Σελήνη;",
    ),
    "ru": (
        "Как называется столица Польши?",
        "Какая планета находится ближе всего к Солнцу?",
        "В каком году человек впервые ступил на поверхность Луны?",
    ),
}


def configure(args, parser):
    selected = args.language
    if selected == "auto":
        lang = detected(args.game)
        if not lang and args.voice:
            lang = args.voice.split("-")[0]
        if not lang and args.model and args.engine == "piper":
            lang = args.model.stem.split("-")[0]
        if not lang:
            parser.error(
                "Choose --language (for example en, pl, or GRC) or select a game with a saved language."
            )
    else:
        lang = selected
    loc = locale(lang)
    args.language = loc.split("_")[0]
    if args.engine != "piper":
        return
    if not 0.5 <= args.speed <= 2 or args.device == "cuda":
        parser.error("Piper uses CPU and supports --speed 0.5 to 2.0.")
    if args.list_voices:
        catalog(args.voices_dir, True)
        for name in choices(args.voices_dir, loc, True):
            print(name, "installed" if name in installed(args.voices_dir) else "")
        return
    if args.model:
        if args.voice or args.download:
            parser.error("Use --model or --voice, not both.")
    else:
        names = choices(args.voices_dir, loc, args.download)
        voice = args.voice or (names[0] if names else None)
        if (
            not voice
            or not voice.startswith(args.language + "_")
            or Path(voice).name != voice
        ):
            parser.error("Select a matching --voice. Use --download to install it.")
        if args.download and voice not in installed(args.voices_dir):
            download(args.voices_dir, voice)
        args.model = args.voices_dir / (voice + ".onnx")
    config = Path(str(args.model) + ".json")
    if not args.model.is_file() or not config.is_file():
        parser.error("Piper needs the .onnx and .onnx.json files. Try --download.")
    meta = json.loads(config.read_text(encoding="utf-8"))
    code = meta.get("language", {}).get("code") or args.model.stem.split("-")[0]
    if (
        re.fullmatch("[a-z]{2}_[A-Z]{2}", code)
        and locale(code).split("_")[0] != args.language
    ):
        parser.error("The selected model does not match the game language.")
    if not 0 <= args.speaker < int(meta.get("num_speakers", 1)):
        parser.error("Speaker index out of range")
    print("Piper", args.model.stem, "speaker", args.speaker, flush=True)
