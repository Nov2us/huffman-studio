# -*- coding: utf-8 -*-
"""Generate the benchmark chart used by the course-design report."""
import os
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.font_manager import FontProperties

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "docs", "screenshots", "09-benchmark.png")

font_path = r"C:\Windows\Fonts\msyh.ttc"
font = FontProperties(fname=font_path)
font_bold = FontProperties(fname=r"C:\Windows\Fonts\msyhbd.ttc")

names = ["chinese.txt", "english.txt", "repeated.txt", "source.c", "random.bin"]
saved = [27.39, 46.23, 41.18, 36.41, -1.62]
colors = ["#4F46E5"] * 4 + ["#F59E0B"]

fig, ax = plt.subplots(figsize=(7.6, 3.5), dpi=220)
fig.patch.set_facecolor("white")
ax.set_facecolor("#F8F9FC")
bars = ax.barh(names[::-1], saved[::-1], color=colors[::-1], height=0.56)
ax.axvline(0, color="#9AA3B8", linewidth=0.9)
ax.grid(axis="x", color="#E5E9F2", linewidth=0.8)
ax.set_axisbelow(True)
ax.set_xlim(-8, 55)
ax.set_xlabel("空间节省比例（%）", fontproperties=font, fontsize=10, color="#4A5168")
for label in ax.get_xticklabels() + ax.get_yticklabels():
    label.set_fontproperties(font)
    label.set_fontsize(9.5)
    label.set_color("#3A4054")
for spine in ("top", "right", "left"):
    ax.spines[spine].set_visible(False)
ax.spines["bottom"].set_color("#D7DCE8")
for bar, value in zip(bars, saved[::-1]):
    if value >= 0:
        ax.text(value + 0.9, bar.get_y() + bar.get_height() / 2,
                f"{value:.2f}%", va="center", fontproperties=font_bold,
                fontsize=9.5, color="#3730A3")
    else:
        ax.text(value - 0.9, bar.get_y() + bar.get_height() / 2,
                f"{value:.2f}%", va="center", ha="right",
                fontproperties=font_bold, fontsize=9.5, color="#B45309")
ax.set_title("哈夫曼压缩空间节省比例", fontproperties=font_bold, fontsize=13,
             color="#1E2438", pad=12, loc="left")
plt.tight_layout()
plt.savefig(OUT, facecolor="white", bbox_inches="tight")
print(OUT)
