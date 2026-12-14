"""
LiveSubs: jak dokładnie i jak szybko rozpoznaje angielską mowę.
Porównanie modeli i ustawień na publicznych zbiorach z ręczną transkrypcją.

Pomiary wykonano wersją z tagiem v0.2.0, która miała jeszcze program
konsolowy livesubs.exe: skrypt podaje mu nagrania. Teraz jest tylko wersja
okienkowa, więc do powtórzenia pomiarów: git checkout v0.2.0, build.bat.

    pip install -r eval/requirements.txt
    python eval/asr_benchmark.py fetch                 # zbiory -> eval/data (ok. 400 MB, raz)
    python eval/asr_benchmark.py run                   # wszystkie konfiguracje (ok. 2 h)
    python eval/asr_benchmark.py run fc480 ultra       # wybrane konfiguracje
    python eval/asr_benchmark.py latency               # po ilu sekundach słowo jest na ekranie
    python eval/asr_benchmark.py live                  # procesor w czasie „filmu” (2 min w tempie rzeczywistym)
    python eval/asr_benchmark.py report                # -> eval/results/README.md

Zbiory (kopie w Hugging Face, części testowe; licencje sprawdzone w kartach
zbiorów i repozytoriach źródłowych):

    librispeech_clean / _other  audiobooki, czytany tekst      CC BY 4.0     openslr/librispeech_asr
    voxpopuli                   Parlament Europejski           CC0           facebook/voxpopuli (en)
    ami                         zebrania, mikrofony nagłowne   CC BY 4.0     edinburghcstr/ami (ihm)
    earnings22                  telekonferencje, akcenty       CC BY-SA 4.0  distil-whisper/earnings22
    peoples                     różne nagrania publiczne       CC BY / BY-SA MLCommons/peoples_speech (clean)

Z każdego zbioru 300 wypowiedzi wybranych stałą regułą (posortowane po
identyfikatorze, co k-ta); niczego na nich nie strojono.

Jak liczone: wypowiedzi zbioru są sklejane w jeden plik WAV z 1 s ciszy
między nimi i podawane programowi livesubs.exe (-i plik), czyli dokładnie tą
samą drogą co dźwięk z filmu, ze strumieniowym modelem i wykrywaniem końca
zdania. WER = (podstawienia + usunięcia + wstawienia) / słowa transkrypcji,
po normalizacji Whisper (whisper-normalizer, MIT; ta sama co w Open ASR
Leaderboard: liczby, pisownia, „uh”, „mm” ujednolicone).

Opóźnienie (latency): model strumieniowy dostaje dźwięk po 0,1 s, jak w
programie; dla każdego słowa: chwila, w której pojawiło się w tekście, minus
jego prawdziwy początek. Prawdziwy początek podaje Parakeet Ultra, który
słyszy całą wypowiedź (czas tokenu, −0,03 s). 100 wypowiedzi AMI i 100
LibriSpeech clean; mediana i 90. percentyl.

Procesor (live): livesubs.exe odtwarza 2 min nagrania zebrania w tempie
rzeczywistym (--realtime), jak przy filmie; czas procesora procesu / czas
nagrania = ułamek jednego rdzenia.
"""

import argparse
import io
import json
import re
import shutil
import subprocess
import sys
import time
import urllib.request
import wave
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent          # projekt
EVAL = ROOT / "eval"
DATA = EVAL / "data"
RES = EVAL / "results"
BIN = EVAL / ".bin"                                    # kopia programu na czas pomiaru
N = 300
GAP_S = 1.0

SETS = {
    "librispeech_clean": dict(repo="openslr/librispeech_asr", cfg="all", split="test.clean", files=1,
                              id=("id",), text="text", licence="CC BY 4.0", label="LibriSpeech clean (audiobooki)"),
    "librispeech_other": dict(repo="openslr/librispeech_asr", cfg="all", split="test.other", files=1,
                              id=("id",), text="text", licence="CC BY 4.0", label="LibriSpeech other (trudniejsze)"),
    "voxpopuli": dict(repo="facebook/voxpopuli", cfg="en", split="test", files=1,
                      id=("audio_id",), text="raw_text", licence="CC0 1.0", label="VoxPopuli (Parlament Europejski)"),
    "ami": dict(repo="edinburghcstr/ami", cfg="ihm", split="test", files=4,
                id=("audio_id",), text="text", licence="CC BY 4.0", label="AMI (zebrania)"),
    "earnings22": dict(repo="distil-whisper/earnings22", cfg="chunked", split="test", files=1,
                       id=("file_id", "segment_id"), text="transcription", licence="CC BY-SA 4.0",
                       label="Earnings-22 (telekonferencje, akcenty)"),
    "peoples": dict(repo="MLCommons/peoples_speech", cfg="clean", split="test", files=1,
                    id=("id",), text="text", licence="CC BY 4.0 / CC BY-SA 4.0", label="People's Speech (różne nagrania)"),
}

M = "models/"
CONFIGS = {
    # nazwa: (wersja programu, argumenty, opis)
    "fc480": ("release", ["--no-refine"],
              "FastConformer 480 ms, jedno przejście"),
    "fc80": ("release", ["--fast", "--no-refine"],
             "FastConformer 80 ms (--fast), jedno przejście"),
    "zipformer": ("release", ["--model", M + "sherpa-onnx-streaming-zipformer-en-2023-06-26", "--no-refine"],
                  "k2 Zipformer, jedno przejście"),
    "v2": ("release", ["--refine-model", M + "sherpa-onnx-nemo-parakeet-tdt-0.6b-v2-int8"],
           "FastConformer + Parakeet TDT 0.6B v2 (int8)"),
    "ultra": ("release", [],
              "FastConformer + Parakeet Ultra (int8), domyślnie"),
}
# model strumieniowy, który wypisuje słowa na ekran (drugie przejście tylko poprawia)
STREAM = {"fc480": "sherpa-onnx-nemo-streaming-fast-conformer-transducer-en-480ms-int8",
          "fc80": "sherpa-onnx-nemo-streaming-fast-conformer-transducer-en-80ms-int8",
          "zipformer": "sherpa-onnx-streaming-zipformer-en-2023-06-26"}
STREAM["v2"] = STREAM["ultra"] = STREAM["fc480"]
REFERENCE = "sherpa-onnx-nemo-parakeet-tdt-0.6b-ultra-int8"


# ── dane ──────────────────────────────────────────────────────────────────

def download(url: str, path: Path) -> None:
    if path.exists():
        return
    tmp = path.with_suffix(".part")
    for attempt in range(5):
        try:
            with urllib.request.urlopen(url, timeout=120) as r, open(tmp, "wb") as f:
                shutil.copyfileobj(r, f)
            tmp.rename(path)
            return
        except OSError as exc:
            print(f"  pobieranie: {exc}, ponowienie {attempt + 1}", flush=True)
            time.sleep(5 * (attempt + 1))
    raise SystemExit(f"nie udało się pobrać {url}")


def fetch() -> None:
    import numpy as np
    import pyarrow.parquet as pq
    import soundfile as sf
    from math import gcd
    from scipy.signal import resample_poly
    for name, spec in SETS.items():
        d = DATA / name
        if (d / "items.jsonl").exists():
            continue
        urls = json.load(urllib.request.urlopen(
            f"https://huggingface.co/api/datasets/{spec['repo']}/parquet"))[spec["cfg"]][spec["split"]][:spec["files"]]
        (d / "raw").mkdir(parents=True, exist_ok=True)
        rows = []
        for k, u in enumerate(urls):
            path = d / "raw" / f"{k}.parquet"
            download(u, path)
            t = pq.read_table(path, columns=[*spec["id"], spec["text"]]).to_pylist()
            rows += [{"file": k, "row": j, "id": "/".join(str(r[c]) for c in spec["id"]), "ref": r[spec["text"]]}
                     for j, r in enumerate(t)]
        rows.sort(key=lambda r: r["id"])
        step = max(1, len(rows) // N)
        chosen = rows[::step][:N]
        (d / "pcm").mkdir(exist_ok=True)
        by_file: dict[int, list[dict]] = {}
        for i, r in enumerate(chosen):
            r["i"] = i
            by_file.setdefault(r["file"], []).append(r)
        for k, rs in by_file.items():
            audio = pq.read_table(d / "raw" / f"{k}.parquet", columns=["audio"])["audio"]
            for r in rs:
                a = audio[r["row"]].as_py()
                x, sr = sf.read(io.BytesIO(a["bytes"]), dtype="float32", always_2d=True)
                x = x.mean(axis=1)
                if sr != 16000:
                    g = gcd(16000, sr)
                    x = resample_poly(x, 16000 // g, sr // g)
                y = np.clip(x * 32768, -32768, 32767).astype(np.int16)
                np.save(d / "pcm" / f"{r['i']}.npy", y)
                r["dur"] = round(len(y) / 16000, 3)
        with open(d / "items.jsonl", "w", encoding="utf-8") as f:
            for r in chosen:
                f.write(json.dumps({k: r[k] for k in ("i", "id", "ref", "dur")}, ensure_ascii=False) + "\n")
        shutil.rmtree(d / "raw", ignore_errors=True)
        print(name, len(chosen), "wypowiedzi,", round(sum(r["dur"] for r in chosen) / 60, 1), "min", flush=True)


def items(name: str) -> list[dict]:
    return [json.loads(l) for l in open(DATA / name / "items.jsonl", encoding="utf-8")]


def set_wav(name: str) -> Path:
    """Wypowiedzi zbioru w jednym pliku, 1 s ciszy po każdej."""
    import numpy as np
    out = DATA / name / "all.wav"
    if out.exists():
        return out
    gap = np.zeros(int(16000 * GAP_S), dtype=np.int16)
    parts = []
    for it in items(name):
        parts += [np.load(DATA / name / "pcm" / f"{it['i']}.npy"), gap]
    with wave.open(str(out), "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(16000)
        w.writeframes(np.concatenate(parts).tobytes())
    return out


# ── pomiar ────────────────────────────────────────────────────────────────

def snapshot(variant: str) -> Path:
    """Kopia programu i bibliotek: przebudowa projektu w trakcie pomiaru go nie zmieni."""
    dst = BIN / variant
    if not (dst / "livesubs.exe").exists():
        src = ROOT / "build" / variant
        if not (src / "livesubs.exe").exists():
            raise SystemExit(f"brak {src / 'livesubs.exe'}: zbuduj wersję v0.2.0 (git checkout v0.2.0, build.bat)")
        dst.mkdir(parents=True, exist_ok=True)
        for f in list(src.glob("*.exe")) + list(src.glob("*.dll")):
            shutil.copy2(f, dst / f.name)
    return dst / "livesubs.exe"


def normaliser():
    from whisper_normalizer.english import EnglishTextNormalizer
    n = EnglishTextNormalizer()
    return lambda s: n(s).split()


def align(ref: list[str], hyp: list[str]) -> tuple[int, int, int]:
    """Podstawienia, usunięcia, wstawienia (najmniejsza liczba błędów); jiwer (Apache-2.0)."""
    import jiwer
    o = jiwer.process_words(" ".join(ref), " ".join(hyp))
    return o.substitutions, o.deletions, o.insertions


def run_one(config: str, name: str) -> dict:
    variant, args, _ = CONFIGS[config]
    exe = snapshot(variant)
    wav = set_wav(name)
    t0 = time.time()
    p = subprocess.run([str(exe), "-i", str(wav), "--no-timestamps", "--no-color", "--threads", "2", *args],
                       cwd=ROOT, capture_output=True, text=True, encoding="utf-8", errors="replace")
    wall = time.time() - t0
    if p.returncode != 0:
        raise SystemExit(f"{config} {name}: kod {p.returncode}\n{p.stderr[-2000:]}")
    m = re.search(r"Koniec: ([\d.]+) s dźwięku.*czas pracy ([\d.]+) s", p.stderr)
    audio_s, work_s = (float(m.group(1)), float(m.group(2))) if m else (None, wall)
    norm = normaliser()
    ref = norm(" ".join(it["ref"] for it in items(name)))
    hyp = norm(p.stdout)
    s, d, i = align(ref, hyp)
    r = {"config": config, "set": name, "ref_words": len(ref), "hyp_words": len(hyp),
         "sub": s, "del": d, "ins": i, "wer": (s + d + i) / len(ref),
         "audio_s": audio_s, "work_s": work_s, "rtf": work_s / audio_s if audio_s else None,
         "date": time.strftime("%Y-%m-%d %H:%M")}
    RES.mkdir(parents=True, exist_ok=True)
    out = RES / "wer"
    out.mkdir(exist_ok=True)
    (out / f"{config}__{name}.json").write_text(json.dumps(r, indent=1), encoding="utf-8")
    (out / f"{config}__{name}.txt").write_text(p.stdout, encoding="utf-8")
    print(f"{config:10s} {name:18s} WER {100 * r['wer']:5.1f} %  (S {s} D {d} I {i})  RTF {r['rtf']:.3f}", flush=True)
    return r


# ── raport ────────────────────────────────────────────────────────────────

def pct(x: float) -> str:
    return f"{100 * x:.1f}".replace(".", ",")


def sec(x: float) -> str:
    return f"{x:.2f}".replace(".", ",")


# ── opóźnienie słów ───────────────────────────────────────────────────────

def onnx(d: Path, part: str) -> str:
    files = sorted(d.glob(f"{part}*.int8.onnx")) or sorted(d.glob(f"{part}*.onnx"))
    return str(files[0])


def word_starts(tokens: list[str], times: list[float]) -> list[tuple[str, float]]:
    """Słowa (bez interpunkcji, małe litery) i czas ich pierwszego tokenu."""
    out: list[tuple[str, float]] = []
    for tok, t in zip(tokens, times):
        if tok.startswith((" ", "\u2581")) or not out:
            out.append(["", t])
        out[-1][0] += tok.strip(" \u2581")
    return [(re.sub(r"[^a-z0-9']", "", w.lower()), t) for w, t in out if re.sub(r"[^a-z0-9']", "", w.lower())]


def latency() -> None:
    import difflib
    import numpy as np
    import sherpa_onnx
    ref_dir = ROOT / "models" / REFERENCE
    offline = sherpa_onnx.OfflineRecognizer.from_transducer(
        encoder=onnx(ref_dir, "encoder"), decoder=onnx(ref_dir, "decoder"), joiner=onnx(ref_dir, "joiner"),
        tokens=str(ref_dir / "tokens.txt"), num_threads=2, model_type="nemo_transducer")
    utts = []
    for name in ("ami", "librispeech_clean"):
        for it in items(name)[:100]:
            x = np.load(DATA / name / "pcm" / f"{it['i']}.npy").astype(np.float32) / 32768.0
            st = offline.create_stream()
            st.accept_waveform(16000, x)
            offline.decode_stream(st)
            ref = word_starts(list(st.result.tokens), [t - 0.03 for t in st.result.timestamps])
            if len(ref) >= 2:
                utts.append((x, ref))
    out = {}
    for model in dict.fromkeys(STREAM[c] for c in ("fc480", "fc80", "zipformer")):
        d = ROOT / "models" / model
        rec = sherpa_onnx.OnlineRecognizer.from_transducer(
            tokens=str(d / "tokens.txt"), encoder=onnx(d, "encoder"), decoder=onnx(d, "decoder"),
            joiner=onnx(d, "joiner"), num_threads=2, sample_rate=16000, feature_dim=80)
        delays = []
        for x, ref in utts:
            st = rec.create_stream()
            seen: list[float] = []   # chwila pojawienia się słowa nr i
            x = np.concatenate([x, np.zeros(16000, dtype=np.float32)])
            for i in range(0, len(x), 1600):
                st.accept_waveform(16000, x[i:i + 1600])
                while rec.is_ready(st):
                    rec.decode_stream(st)
                n = len(rec.get_result(st).split())
                seen += [min(i + 1600, len(x)) / 16000] * max(0, n - len(seen))
            hyp = [re.sub(r"[^a-z0-9']", "", w.lower()) for w in rec.get_result(st).split()]
            m = difflib.SequenceMatcher(None, [w for w, _ in ref], hyp, autojunk=False)
            for blk in m.get_matching_blocks():
                for k in range(blk.size):
                    if blk.b + k < len(seen):
                        delays.append(seen[blk.b + k] - ref[blk.a + k][1])
        delays.sort()
        out[model] = {"median_s": delays[len(delays) // 2], "p90_s": delays[int(len(delays) * 0.9)], "words": len(delays)}
        print(model, sec(out[model]["median_s"]), sec(out[model]["p90_s"]), len(delays), flush=True)
    RES.mkdir(parents=True, exist_ok=True)
    (RES / "latency.json").write_text(json.dumps(out, indent=1), encoding="utf-8")


# ── procesor w czasie „filmu” ─────────────────────────────────────────────

def cpu_seconds(handle: int) -> float:
    """Czas procesora (użytkownik + jądro) zakończonego procesu: GetProcessTimes."""
    import ctypes
    from ctypes import wintypes
    c, e, k, u = (wintypes.FILETIME() for _ in range(4))
    ctypes.windll.kernel32.GetProcessTimes(handle, ctypes.byref(c), ctypes.byref(e), ctypes.byref(k), ctypes.byref(u))
    ft = lambda f: ((f.dwHighDateTime << 32) | f.dwLowDateTime) / 1e7
    return ft(k) + ft(u)


def live(configs: list[str]) -> None:
    import numpy as np
    clip = DATA / "ami" / "live_2min.wav"
    if not clip.exists():
        with wave.open(str(set_wav("ami")), "rb") as w:
            frames = w.readframes(120 * 16000)
        with wave.open(str(clip), "wb") as w:
            w.setnchannels(1)
            w.setsampwidth(2)
            w.setframerate(16000)
            w.writeframes(np.frombuffer(frames, dtype=np.int16).tobytes())
    out = json.loads((RES / "live.json").read_text(encoding="utf-8")) if (RES / "live.json").exists() else {}
    for c in configs:
        variant, args, _ = CONFIGS[c]
        p = subprocess.Popen([str(snapshot(variant)), "-i", str(clip), "--realtime", "--no-color", "--threads", "2", *args],
                             cwd=ROOT, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True, encoding="utf-8",
                             errors="replace")
        _, err = p.communicate()
        cpu = cpu_seconds(int(p._handle))
        m = re.search(r"Koniec: ([\d.]+) s dźwięku", err)
        audio = float(m.group(1)) if m else 120.0
        out[c] = {"cpu_s": round(cpu, 1), "audio_s": audio, "core_share": cpu / audio}
        print(c, f"{100 * cpu / audio:.0f} % jednego rdzenia", flush=True)
    (RES / "live.json").write_text(json.dumps(out, indent=1), encoding="utf-8")


# ── raport ────────────────────────────────────────────────────────────────

def report() -> None:
    rows = {}
    for f in (RES / "wer").glob("*.json"):
        r = json.loads(f.read_text(encoding="utf-8"))
        rows[(r["config"], r["set"])] = r
    lat = json.loads((RES / "latency.json").read_text(encoding="utf-8")) if (RES / "latency.json").exists() else {}
    cpu = json.loads((RES / "live.json").read_text(encoding="utf-8")) if (RES / "live.json").exists() else {}
    configs = [c for c in CONFIGS if all((c, s) in rows for s in SETS)]
    lines = ["# Wyniki: rozpoznawanie angielskiej mowy", "",
             "Wygenerowane przez `python eval/asr_benchmark.py report`; metoda w nagłówku `eval/asr_benchmark.py`.", "",
             "## Na żywo i dokładność", "",
             "| Konfiguracja | Słowo na ekranie po (mediana / 90 %) | Procesor w czasie filmu | Błędne słowa (WER, średnio) |",
             "|---|---|---|---|"]
    for c in configs:
        w = sum(rows[(c, s)]["wer"] for s in SETS) / len(SETS)
        l = lat.get(STREAM[c])
        l_s = f"{sec(l['median_s'])} s / {sec(l['p90_s'])} s" if l else "–"
        if c in ("v2", "ultra") and l:
            l_s += " (poprawka do ok. 1 s później)"
        u = f"{100 * cpu[c]['core_share']:.0f} % jednego rdzenia" if c in cpu else "–"
        lines.append(f"| {CONFIGS[c][2]} | {l_s} | {u} | {pct(w)} % |")
    lines += ["", "## WER według zbioru", "",
              "| Konfiguracja | " + " | ".join(SETS[s]["label"] for s in SETS) + " |",
              "|---|" + "---|" * len(SETS)]
    for c in configs:
        lines.append(f"| {CONFIGS[c][2]} | " + " | ".join(f"{pct(rows[(c, s)]['wer'])} %" for s in SETS) + " |")
    lines += ["", "Każdy zbiór: 300 wypowiedzi z ręczną transkrypcją. Komputer: Ryzen 5 7600X, 2 wątki.", ""]
    (RES / "README.md").write_text("\n".join(lines), encoding="utf-8")
    print("\n".join(lines))


def main() -> None:
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")   # polskie znaki w konsoli Windows
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("cmd", choices=["fetch", "run", "latency", "live", "report"])
    ap.add_argument("configs", nargs="*", help="konfiguracje: " + ", ".join(CONFIGS))
    ap.add_argument("--sets", nargs="*", default=list(SETS), help="zbiory: " + ", ".join(SETS))
    a = ap.parse_args()
    if a.cmd == "fetch":
        fetch()
    elif a.cmd == "run":
        for c in a.configs or list(CONFIGS):
            for s in a.sets:
                run_one(c, s)
    elif a.cmd == "latency":
        latency()
    elif a.cmd == "live":
        live(a.configs or list(CONFIGS))
    else:
        report()


if __name__ == "__main__":
    main()
