#!/usr/bin/env python3
"""
Lê results.csv e gera os 6 gráficos obrigatórios da atividade.

Uso:
    pip install pandas matplotlib
    python plot_results.py
Saída: fig1_A_fps.png .. fig6_gpu.png (PNG 300 dpi)
"""
import pandas as pd
import matplotlib.pyplot as plt
import numpy as np

CSV = "results.csv"
LIGHT_NAMES = {0: "Sem luz", 1: "Point light", 2: "Spotlight"}
DF = pd.read_csv(CSV)
DF["config"] = DF.apply(
    lambda r: ("A" if r.light_mode == 0 else
               "B" if r.light_mode == 1 else "C")
              + ("_tex" if r.textures == 1 else "_notex"), axis=1)

# Mapa config -> letra (A..F)
def config_letter(row):
    L = row["light_mode"]; T = row["textures"]
    return { (0,0):"A", (1,0):"B", (2,0):"C",
             (0,1):"D", (1,1):"E", (2,1):"F" }[(L,T)]
DF["letter"] = DF.apply(config_letter, axis=1)

def plot_fps_vs_tris(subset, title, fname, line60=True):
    plt.figure(figsize=(10, 6))
    for key, grp in subset.groupby("letter"):
        grp = grp.sort_values("triangles")
        plt.plot(grp["triangles"], grp["avg_fps"], marker="o", label=f"Config {key}")
        # primeiro ponto abaixo de 60
        below = grp[grp["avg_fps"] < 60]
        if not below.empty:
            p = below.iloc[0]
            plt.scatter([p["triangles"]], [p["avg_fps"]],
                        s=180, marker="X", color="red", zorder=5)
            plt.annotate(f"{key}: <60FPS em {int(p['triangles']):,} tris",
                         (p["triangles"], p["avg_fps"]),
                         textcoords="offset points", xytext=(8,-10), fontsize=8)
    if line60:
        plt.axhline(60, color="orange", linestyle="--", label="Limite 60 FPS")
    plt.xlabel("Triângulos por quadro"); plt.ylabel("FPS médio")
    plt.title(title); plt.grid(True, alpha=0.3); plt.legend()
    plt.xscale("log"); plt.tight_layout(); plt.savefig(fname, dpi=300)
    plt.close()

# Fig 1: Config A
plot_fps_vs_tris(DF[DF["letter"] == "A"],
                 "Fig 1 — FPS x Polígonos (Config A: sem luz, sem texturas)",
                 "fig1_A_fps.png")

# Fig 2: A, B, C (iluminação, sem textura)
plot_fps_vs_tris(DF[DF["letter"].isin(["A","B","C"])],
                 "Fig 2 — Comparação de iluminação (sem texturas)",
                 "fig2_luz.png")

# Fig 3: sem textura vs com textura em condições equivalentes
fig, axes = plt.subplots(1, 3, figsize=(16, 5))
pairs = [("A","D","Sem luz"), ("B","E","Point light"), ("C","F","Spotlight")]
for ax, (a, b, name) in zip(axes, pairs):
    for letter in (a, b):
        g = DF[DF["letter"] == letter].sort_values("triangles")
        ax.plot(g["triangles"], g["avg_fps"], marker="o", label=f"Config {letter}")
    ax.axhline(60, color="orange", linestyle="--")
    ax.set_title(f"{name}: {a} (notex) vs {b} (tex)")
    ax.set_xscale("log"); ax.grid(True, alpha=0.3); ax.legend()
plt.tight_layout(); plt.savefig("fig3_texturas.png", dpi=300); plt.close()

# Fig 4: A..F todas
plot_fps_vs_tris(DF, "Fig 4 — Comparação das seis configurações (A–F)",
                 "fig4_todas.png")

# Fig 5: CPU (aqui a atividade mede com ferramenta externa; se você incluir
# colunas cpu_pct e gpu_pct no CSV, este gráfico as usa automaticamente)
if "cpu_pct" in DF.columns:
    plt.figure(figsize=(10, 6))
    for key, grp in DF.groupby("letter"):
        grp = grp.sort_values("triangles")
        plt.plot(grp["triangles"], grp["cpu_pct"], marker="o", label=f"Config {key}")
    plt.xlabel("Triângulos por quadro"); plt.ylabel("CPU (%)")
    plt.title("Fig 5 — Utilização da CPU x Polígonos")
    plt.xscale("log"); plt.grid(True, alpha=0.3); plt.legend()
    plt.tight_layout(); plt.savefig("fig5_cpu.png", dpi=300); plt.close()
else:
    print("[aviso] coluna 'cpu_pct' ausente — Fig 5 não gerada.")

# Fig 6: GPU
if "gpu_pct" in DF.columns:
    plt.figure(figsize=(10, 6))
    for key, grp in DF.groupby("letter"):
        grp = grp.sort_values("triangles")
        plt.plot(grp["triangles"], grp["gpu_pct"], marker="o", label=f"Config {key}")
    plt.xlabel("Triângulos por quadro"); plt.ylabel("GPU (%)")
    plt.title("Fig 6 — Utilização da GPU x Polígonos")
    plt.xscale("log"); plt.grid(True, alpha=0.3); plt.legend()
    plt.tight_layout(); plt.savefig("fig6_gpu.png", dpi=300); plt.close()
else:
    print("[aviso] coluna 'gpu_pct' ausente — Fig 6 não gerada.")

print("Gráficos gerados: fig1..fig6 (PNG 300 dpi).")