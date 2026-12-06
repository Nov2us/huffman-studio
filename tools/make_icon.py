from PIL import Image, ImageDraw

S = 1024
img = Image.new("RGBA", (S, S), (0, 0, 0, 0))
d = ImageDraw.Draw(img)

# 陶土红竖向渐变：暖色主色，和界面里的强调色保持一致。
grad = Image.new("RGBA", (S, S))
gd = ImageDraw.Draw(grad)
top = (201, 112, 74)
bot = (156, 66, 46)
for y in range(S):
    t = y / (S - 1)
    c = tuple(int(top[i] * (1 - t) + bot[i] * t) for i in range(3)) + (255,)
    gd.line([(0, y), (S, y)], fill=c)
mask = Image.new("L", (S, S), 0)
md = ImageDraw.Draw(mask)
md.rounded_rectangle([40, 40, S - 40, S - 40], radius=220, fill=255)
img.paste(grad, (0, 0), mask)

# White Huffman tree.
d = ImageDraw.Draw(img)
nodes = [
    ((512, 300), 40),
    ((350, 510), 34), ((674, 510), 34),
    ((240, 748), 30), ((466, 748), 30), ((558, 748), 30), ((784, 748), 30),
]
edges = [(0, 1), (0, 2), (1, 3), (1, 4), (2, 5), (2, 6)]
for a, b in edges:
    d.line([nodes[a][0], nodes[b][0]], fill=(255, 255, 255, 238), width=26)
for (x, y), r in nodes:
    d.ellipse([x - r, y - r, x + r, y + r], fill=(255, 255, 255, 255))

# Slight inner rim.
d.rounded_rectangle([40, 40, S - 40, S - 40], radius=220,
                    outline=(255, 255, 255, 34), width=4)

img.save("src/app.ico", format="ICO",
         sizes=[(16, 16), (24, 24), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)])
img.resize((256, 256), Image.LANCZOS).save("dist/app-icon.png")
print("icon written")
