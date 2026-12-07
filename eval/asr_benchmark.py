"""
LiveSubs: jak dokładnie i jak szybko rozpoznaje angielską mowę.
Porównanie modeli i ustawień na publicznych zbiorach z ręczną transkrypcją.

    pip install -r eval/requirements.txt
    python eval/asr_benchmark.py fetch                 # zbiory -> eval/data (ok. 400 MB, raz)
    python eval/asr_benchmark.py run                   # wszystkie konfiguracje (ok. 2 h)
    python eval/asr_benchmark.py run fc480 ultra       # wybrane konfiguracje
    python eval/asr_benchmark.py speed                 # sama szybkość: AMI, nic innego nie liczy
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
Leaderboard: liczby, pisownia, „uh”, „mm” ujednolicone). Szybkość: RTF =
czas pracy / czas dźwięku (2 wątki procesora), z tego, co program wypisuje
na końcu.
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
    "gpu": ("gpu", ["--gpu"],
            "FastConformer + Parakeet v2 fp16 na karcie graficznej"),
}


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
            raise SystemExit(f"brak {src / 'livesubs.exe'}: zbuduj projekt (build.bat / build_gpu.bat)")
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


def run_one(config: str, name: str, quiet: bool = False) -> dict:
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
    out = RES / ("speed" if quiet else "wer")
    out.mkdir(exist_ok=True)
    (out / f"{config}__{name}.json").write_text(json.dumps(r, indent=1), encoding="utf-8")
    (out / f"{config}__{name}.txt").write_text(p.stdout, encoding="utf-8")
    print(f"{config:10s} {name:18s} WER {100 * r['wer']:5.1f} %  (S {s} D {d} I {i})  RTF {r['rtf']:.3f}", flush=True)
    return r


# ── raport ────────────────────────────────────────────────────────────────

def pct(x: float) -> str:
    return f"{100 * x:.1f}".replace(".", ",")


SHORT = {"fc480": "FastConformer 480 ms", "fc80": "FastConformer 80 ms", "zipformer": "Zipformer",
         "v2": "+ Parakeet v2", "ultra": "+ Parakeet Ultra\n(domyślnie)", "gpu": "+ Parakeet v2 fp16\n(karta graficzna)"}


def chart(configs: list[str], rows: dict, speed: dict) -> bool:
    """Wykres: średni WER (oś pionowa) i szybkość (oś pozioma) każdej konfiguracji."""
    try:
        import matplotlib
        matplotlib.use("Agg")
        import matplotlib.pyplot as plt
    except ImportError:
        return False
    fig, ax = plt.subplots(figsize=(8, 5), dpi=120)
    for c in configs:
        ws = [rows[(c, s)]["wer"] for s in SETS if (c, s) in rows]
        if len(ws) != len(SETS):
            continue
        rs = [rows[(c, s)] for s in SETS]
        rtf = speed[c]["rtf"] if c in speed else sum(r["work_s"] for r in rs) / sum(r["audio_s"] for r in rs)
        two = c in ("v2", "ultra", "gpu")
        ax.scatter(1 / rtf, 100 * sum(ws) / len(ws), s=110, color="#3b6fd6" if two else "#e0883a",
                   edgecolor="black", linewidth=0.6, zorder=3)
        offset = {"v2": (10, 6), "ultra": (10, -16), "zipformer": (-10, -16)}.get(c, (10, 4))
        ax.annotate(SHORT[c], (1 / rtf, 100 * sum(ws) / len(ws)), textcoords="offset points", xytext=offset,
                    fontsize=9, ha="right" if offset[0] < 0 else "left")
    ax.set_xlabel("Szybkość: ile razy szybciej niż czas rzeczywisty (więcej = lepiej)")
    ax.set_ylabel("Średni WER na 6 zbiorach, % (mniej = lepiej)")
    ax.set_title("LiveSubs: dokładność i szybkość konfiguracji")
    ax.grid(True, alpha=0.3, zorder=0)
    ax.set_ylim(0, 35)
    ax.set_xlim(left=5, right=31)
    ax.scatter([], [], color="#e0883a", edgecolor="black", label="jedno przejście (model strumieniowy)")
    ax.scatter([], [], color="#3b6fd6", edgecolor="black", label="dwa przejścia (+ model dokładny)")
    ax.legend(loc="lower right", fontsize=9)
    fig.tight_layout()
    fig.savefig(RES / "wer_szybkosc.png")
    plt.close(fig)
    return True


def report() -> None:
    rows = {}
    for f in (RES / "wer").glob("*.json"):
        r = json.loads(f.read_text(encoding="utf-8"))
        rows[(r["config"], r["set"])] = r
    speed = {}
    for f in (RES / "speed").glob("*.json"):
        r = json.loads(f.read_text(encoding="utf-8"))
        speed[r["config"]] = r
    configs = [c for c in CONFIGS if any((c, s) in rows for s in SETS)]
    lines = ["# Wyniki: rozpoznawanie angielskiej mowy", "",
             "Wygenerowane przez `python eval/asr_benchmark.py report`; opis metody w nagłówku",
             "`eval/asr_benchmark.py`. WER = odsetek błędnych słów (mniej = lepiej), po normalizacji Whisper.",
             "Każdy zbiór: 300 wypowiedzi z ręczną transkrypcją, podanych programowi jako jeden plik",
             "(tą samą drogą co dźwięk z filmu).", "",
             "## WER według zbioru", "",
             "| Konfiguracja | " + " | ".join(SETS[s]["label"] for s in SETS) + " | **Średnio** |",
             "|---|" + "---|" * (len(SETS) + 1)]
    best = {}
    for s in SETS:
        vals = [rows[(c, s)]["wer"] for c in configs if (c, s) in rows]
        best[s] = min(vals) if vals else None
    for c in configs:
        cells, ws = [], []
        for s in SETS:
            r = rows.get((c, s))
            if not r:
                cells.append("–")
                continue
            ws.append(r["wer"])
            cells.append(f"**{pct(r['wer'])} %**" if r["wer"] == best[s] else f"{pct(r['wer'])} %")
        avg = f"**{pct(sum(ws) / len(ws))} %**" if len(ws) == len(SETS) else "–"
        lines.append(f"| {CONFIGS[c][2]} | " + " | ".join(cells) + f" | {avg} |")
    lines += ["", "## Błędy razem i szybkość", "",
              "| Konfiguracja | Słowa w transkrypcji | Podstawienia | Pominięte | Wstawione | WER razem | RTF (wszystkie zbiory) | RTF (sam pomiar szybkości, AMI) | × szybciej niż czas rzeczywisty |",
              "|---|---|---|---|---|---|---|---|---|"]
    for c in configs:
        rs = [rows[(c, s)] for s in SETS if (c, s) in rows]
        if not rs:
            continue
        ref = sum(r["ref_words"] for r in rs)
        S, D, I = (sum(r[k] for r in rs) for k in ("sub", "del", "ins"))
        rtf = sum(r["work_s"] for r in rs) / sum(r["audio_s"] for r in rs)
        sp = speed.get(c)
        sp_rtf = f"{sp['rtf']:.3f}".replace(".", ",") if sp else "–"
        x = f"{1 / sp['rtf']:.0f}×" if sp else f"{1 / rtf:.0f}×"
        rtf_s = f"{rtf:.3f}".replace(".", ",")
        lines.append(f"| {CONFIGS[c][2]} | {ref} | {S} | {D} | {I} | {pct((S + D + I) / ref)} % | "
                     f"{rtf_s} | {sp_rtf} | {x} |")
    if chart(configs, rows, speed):
        lines += ["", "![WER i szybkość](wer_szybkosc.png)"]
    lines += ["", "RTF = czas pracy / czas dźwięku (2 wątki; Ryzen 5 7600X, Radeon RX 7900 GRE). Kolumna",
              "„wszystkie zbiory” była mierzona razem z innymi zadaniami na komputerze; „sam pomiar",
              "szybkości” to osobny przebieg na AMI, gdy nic innego nie liczyło.", ""]
    (RES / "README.md").write_text("\n".join(lines), encoding="utf-8")
    (RES / "summary.json").write_text(json.dumps({"wer": list(rows.values()), "speed": list(speed.values())},
                                                 indent=1), encoding="utf-8")
    print("\n".join(lines))


def main() -> None:
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")   # polskie znaki w konsoli Windows
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("cmd", choices=["fetch", "run", "speed", "report"])
    ap.add_argument("configs", nargs="*", help="konfiguracje: " + ", ".join(CONFIGS))
    ap.add_argument("--sets", nargs="*", default=list(SETS), help="zbiory: " + ", ".join(SETS))
    a = ap.parse_args()
    if a.cmd == "fetch":
        fetch()
    elif a.cmd == "run":
        for c in a.configs or list(CONFIGS):
            for s in a.sets:
                run_one(c, s)
    elif a.cmd == "speed":
        for c in a.configs or list(CONFIGS):
            run_one(c, "ami", quiet=True)
    else:
        report()


if __name__ == "__main__":
    main()
