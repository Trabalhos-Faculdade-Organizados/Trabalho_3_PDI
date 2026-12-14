#!/usr/bin/env python3
"""
Lê results.csv e gera os 6 gráficos obrigatórios da atividade.

Uso:
    pip install pandas matplotlib
    python plot_results.py
Saída: fig1_A_fps.png .. fig6_gpu.png (PNG 300 dpi)

O CSV precisa ter no mínimo as colunas:
    level, triangles, light_mode, textures, avg_fps
Colunas opcionais:
    cpu_pct, gpu_pct
"""
import pandas as pd
import matplotlib.pyplot as plt

CSV = "results.csv"
DF = pd.read_csv(CSV, na_values=[""])
if DF.empty:
    raise SystemExit(f"{CSV} vazio — rode primeiro o run_experiments.py")

# Mapa (light_mode, textures) -> letra A..F
def config_letter(row):
    L = int(row["light_mode"]); T = int(row["textures"])
    return {(0, 0): "A", (1, 0): "B", (2, 0): "C",
            (0, 1): "D", (1, 1): "E", (2, 1): "F"}[(L, T)]

DF["letter"] = DF.apply(config_letter, axis=1)


def plot_fps_vs_tris(subset, title, fname, line60=True):
    plt.figure(figsize=(10, 6))
    for key, grp in subset.groupby("letter"):
        grp = grp.sort_values("triangles")
        plt.plot(grp["triangles"], grp["avg_fps"], marker="o",
                 label=f"Config {key}")
        below = grp[grp["avg_fps"] < 60]
        if not below.empty:
            p = below.iloc[0]
            plt.scatter([p["triangles"]], [p["avg_fps"]],
                        s=180, marker="X", color="red", zorder=5)
            plt.annotate(
                f"{key}: <60FPS em {int(p['triangles']):,} tris",
                (p["triangles"], p["avg_fps"]),
                textcoords="offset points", xytext=(8, -10), fontsize=8)
    if line60:
        plt.axhline(60, color="orange", linestyle="--", label="Limite 60 FPS")
    plt.xlabel("Triângulos por quadro"); plt.ylabel("FPS médio")
    plt.title(title); plt.grid(True, alpha=0.3); plt.legend()
    plt.xscale("log"); plt.tight_layout()
    plt.savefig(fname, dpi=300); plt.close()


# Fig 1: Config A
plot_fps_vs_tris(DF[DF["letter"] == "A"],
                 "Fig 1 — FPS x Polígonos (Config A: sem luz, sem texturas)",
                 "fig1_A_fps.png")

# Fig 2: A, B, C (comparação de iluminação, sem textura)
plot_fps_vs_tris(DF[DF["letter"].isin(["A", "B", "C"])],
                 "Fig 2 — Comparação de iluminação (sem texturas)",
                 "fig2_luz.png")

# Fig 3: comparação notex vs tex em condições equivalentes (3 subplots)
fig, axes = plt.subplots(1, 3, figsize=(16, 5))
pairs = [("A", "D", "Sem luz"), ("B", "E", "Point light"), ("C", "F", "Spotlight")]
for ax, (a, b, name) in zip(axes, pairs):
    for letter in (a, b):
        g = DF[DF["letter"] == letter].sort_values("triangles")
        if g.empty:
            continue
        ax.plot(g["triangles"], g["avg_fps"], marker="o", label=f"Config {letter}")
        below = g[g["avg_fps"] < 60]
        if not below.empty:
            p = below.iloc[0]
            ax.scatter([p["triangles"]], [p["avg_fps"]],
                       s=120, marker="X", color="red", zorder=5)
    ax.axhline(60, color="orange", linestyle="--")
    ax.set_title(f"{name}: {a} (notex) vs {b} (tex)")
    ax.set_xlabel("Triângulos por quadro"); ax.set_ylabel("FPS médio")
    ax.set_xscale("log"); ax.grid(True, alpha=0.3); ax.legend()
plt.tight_layout(); plt.savefig("fig3_texturas.png", dpi=300); plt.close()

# Fig 4: A..F todas
plot_fps_vs_tris(DF, "Fig 4 — Comparação das seis configurações (A–F)",
                 "fig4_todas.png")

# Fig 5: CPU (só se o CSV tiver cpu_pct preenchido)
if "cpu_pct" in DF.columns and DF["cpu_pct"].notna().any():
    plt.figure(figsize=(10, 6))
    for key, grp in DF.groupby("letter"):
        grp = grp.sort_values("triangles")
        grp = grp[grp["cpu_pct"].notna()]
        if grp.empty:
            continue
        plt.plot(grp["triangles"], grp["cpu_pct"], marker="o",
                 label=f"Config {key}")
    plt.xlabel("Triângulos por quadro"); plt.ylabel("CPU (%)")
    plt.title("Fig 5 — Utilização da CPU x Polígonos")
    plt.xscale("log"); plt.grid(True, alpha=0.3); plt.legend()
    plt.tight_layout(); plt.savefig("fig5_cpu.png", dpi=300); plt.close()
else:
    print("[aviso] coluna 'cpu_pct' ausente ou vazia — Fig 5 não gerada.")

# Fig 6: GPU (idem)
if "gpu_pct" in DF.columns and DF["gpu_pct"].notna().any():
    plt.figure(figsize=(10, 6))
    for key, grp in DF.groupby("letter"):
        grp = grp.sort_values("triangles")
        grp = grp[grp["gpu_pct"].notna()]
        if grp.empty:
            continue
        plt.plot(grp["triangles"], grp["gpu_pct"], marker="o",
                 label=f"Config {key}")
    plt.xlabel("Triângulos por quadro"); plt.ylabel("GPU (%)")
    plt.title("Fig 6 — Utilização da GPU x Polígonos")
    plt.xscale("log"); plt.grid(True, alpha=0.3); plt.legend()
    plt.tight_layout(); plt.savefig("fig6_gpu.png", dpi=300); plt.close()
else:
    print("[aviso] coluna 'gpu_pct' ausente ou vazia — Fig 6 não gerada.")

print("Gráficos gerados: fig1..fig6 (PNG 300 dpi).")