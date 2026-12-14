#!/usr/bin/env python3
"""
Automatiza os experimentos do benchmark de polígonos.

Dispara o binário em modo --auto para cada (configuração A–F, nível, repetição),
opcionalmente amostra uso de CPU (psutil) e GPU (nvidia-smi), e escreve:

    results_raw.csv  -> uma linha por repetição
    results.csv      -> média por (config, nível), no formato esperado por plot_results.py

Uso:
    python run_experiments.py --binary ./bench --repetitions 3 --levels 0-6
    python run_experiments.py --binary ./bench.exe --sample --levels 0-8

Requisitos opcionais:
    pip install psutil          (para --sample de CPU)
    nvidia-smi no PATH          (para --sample de GPU NVIDIA)
"""
import argparse
import csv
import re
import subprocess
import sys
import threading
import time
from collections import defaultdict
from pathlib import Path

try:
    import psutil
    HAVE_PSUTIL = True
except ImportError:
    HAVE_PSUTIL = False


# ------------- amostragem de recursos (opcional) -------------------------
def nvidia_smi_util():
    """Retorna % de uso médio da GPU NVIDIA (ou None se indisponível)."""
    try:
        r = subprocess.run(
            ["nvidia-smi", "--query-gpu=utilization.gpu",
             "--format=csv,noheader,nounits"],
            capture_output=True, text=True, timeout=2)
        if r.returncode == 0:
            vals = [float(x) for x in r.stdout.strip().splitlines() if x.strip()]
            return sum(vals) / len(vals) if vals else None
    except Exception:
        pass
    return None


class Sampler(threading.Thread):
    """Amostra CPU (psutil) e GPU (nvidia-smi) em paralelo à medição."""
    def __init__(self):
        super().__init__(daemon=True)
        self.stop_flag = False
        self.cpu, self.gpu = [], []

    def run(self):
        if HAVE_PSUTIL:
            psutil.cpu_percent(interval=None)  # prime
        while not self.stop_flag:
            if HAVE_PSUTIL:
                self.cpu.append(psutil.cpu_percent(interval=None))
            g = nvidia_smi_util()
            if g is not None:
                self.gpu.append(g)
            time.sleep(0.5)

    def finish(self):
        self.stop_flag = True
        self.join(timeout=3)
        cpu = sum(self.cpu) / len(self.cpu) if self.cpu else None
        gpu = sum(self.gpu) / len(self.gpu) if self.gpu else None
        return cpu, gpu


# ------------- execução de uma medição -----------------------------------
MEASURE_RE = re.compile(
    r"tris=(\d+).*dur=(\d+)ms frames=(\d+) FPS=([\d.]+)")


def run_once(binary, level, light, tex, duration_ms, sample=False,
             timeout_s=120):
    cmd = [binary, "--auto",
           "--level", str(level),
           "--light", str(light),
           "--tex", str(tex),
           "--duration", str(duration_ms)]
    proc = subprocess.Popen(cmd, stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, text=True, bufsize=1)
    sampler = None
    result = None
    try:
        for line in proc.stdout:
            if sample and sampler is None and "iniciando" in line:
                sampler = Sampler(); sampler.start()
            m = MEASURE_RE.search(line)
            if m:
                result = dict(tris=int(m.group(1)),
                              dur_ms=int(m.group(2)),
                              frames=int(m.group(3)),
                              fps=float(m.group(4)))
        proc.wait(timeout=timeout_s)
    except subprocess.TimeoutExpired:
        proc.kill()
        print(f"    [TIMEOUT] {' '.join(cmd)}", file=sys.stderr)
    finally:
        if sampler is not None:
            cpu, gpu = sampler.finish()
            if result is not None:
                result["cpu_pct"] = cpu
                result["gpu_pct"] = gpu
    return result


# ------------- parsing de --levels --------------------------------------
def parse_levels(s):
    if "-" in s:
        a, b = s.split("-"); return list(range(int(a), int(b) + 1))
    return [int(x) for x in s.split(",")]


# ------------- main ------------------------------------------------------
CONFIG_MAP = {"A": (0, 0), "B": (1, 0), "C": (2, 0),
              "D": (0, 1), "E": (1, 1), "F": (2, 1)}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--binary", default="./bench")
    ap.add_argument("--levels", default="0-10")
    ap.add_argument("--configs", default="ABCDEF")
    ap.add_argument("--repetitions", type=int, default=3)
    ap.add_argument("--duration", type=int, default=10000)
    ap.add_argument("--sample", action="store_true",
                    help="amostra CPU (psutil) e GPU (nvidia-smi)")
    ap.add_argument("--safety", type=float, default=50.0,
                    help="FPS médio abaixo do qual se considera o limite atingido")
    ap.add_argument("--no-early-stop", action="store_true",
                    help="testa todos os níveis mesmo após o limite")
    ap.add_argument("--raw", default="results_raw.csv")
    ap.add_argument("--out", default="results.csv")
    args = ap.parse_args()

    if not Path(args.binary).exists():
        sys.exit(f"Binário não encontrado: {args.binary}")

    levels = parse_levels(args.levels)
    raw_rows = []

    # reseta o CSV que o próprio binário escreve
    Path("results.csv").unlink(missing_ok=True)

    # nível mínimo para permitir early stop (queremos ao menos 3 pontos medidos)
    min_level_for_stop = levels[min(2, len(levels) - 1)]

    for cfg in args.configs:
        light, tex = CONFIG_MAP[cfg]
        print(f"\n=== Config {cfg} (light={light}, tex={tex}) ===")
        for level in levels:
            print(f"  level {level}:")
            reps = []
            for rep in range(1, args.repetitions + 1):
                r = run_once(args.binary, level, light, tex,
                             args.duration, sample=args.sample)
                if r is None:
                    print(f"    rep {rep}: FAIL")
                    continue
                print(f"    rep {rep}: FPS={r['fps']:.2f} tris={r['tris']} "
                      f"cpu={r.get('cpu_pct')} gpu={r.get('gpu_pct')}")
                reps.append(r)
                raw_rows.append({
                    "config": cfg, "level": level, "light": light, "tex": tex,
                    "triangles": r["tris"], "repetition": rep,
                    "frames": r["frames"],
                    "fps": r["fps"],
                    "cpu_pct": r.get("cpu_pct", ""),
                    "gpu_pct": r.get("gpu_pct", ""),
                })
            if not reps:
                continue
            avg = sum(x["fps"] for x in reps) / len(reps)
            print(f"    => mean {avg:.2f} FPS")
            if (not args.no_early_stop and avg < args.safety
                    and level >= min_level_for_stop):
                print(f"  Config {cfg}: limite bem abaixo de 60; encerrando varredura.")
                break

    # ---- grava log bruto ------------------------------------------------
    with open(args.raw, "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=[
            "config", "level", "light", "tex",
            "triangles", "repetition", "frames", "fps", "cpu_pct", "gpu_pct"])
        w.writeheader(); w.writerows(raw_rows)

    # ---- agrega por (config, level) ------------------------------------
    groups = defaultdict(list)
    for r in raw_rows:
        groups[(r["config"], r["level"])].append(r)

    fields = ["level", "triangles", "light_mode", "textures",
              "avg_fps", "duration_ms", "frames", "cpu_pct", "gpu_pct"]
    with open(args.out, "w", newline="") as f:
        w = csv.writer(f); w.writerow(fields)
        for (cfg, level), rows in sorted(groups.items()):
            fps_v = [r["fps"] for r in rows]
            fr_v  = [r["frames"] for r in rows]
            cpu_v = [r["cpu_pct"] for r in rows if r["cpu_pct"] not in ("", None)]
            gpu_v = [r["gpu_pct"] for r in rows if r["gpu_pct"] not in ("", None)]
            w.writerow([
                level,
                rows[0]["triangles"],
                rows[0]["light"],
                rows[0]["tex"],
                round(sum(fps_v) / len(fps_v), 4),
                args.duration,
                int(sum(fr_v) / len(fr_v)),
                round(sum(cpu_v) / len(cpu_v), 2) if cpu_v else "",
                round(sum(gpu_v) / len(gpu_v), 2) if gpu_v else "",
            ])

    print(f"\nOK → {args.raw} (bruto) e {args.out} (agregado para os gráficos)")


if __name__ == "__main__":
    main()