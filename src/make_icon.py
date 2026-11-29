from PIL import Image, ImageDraw

SIZE = 256
img = Image.new("RGBA", (SIZE, SIZE), (0, 0, 0, 0))
d = ImageDraw.Draw(img)

# 圆角背景
d.rounded_rectangle([8, 8, SIZE - 8, SIZE - 8], radius=52, fill=(37, 99, 235, 255))

WHITE = (255, 255, 255, 255)


def down_arrow(draw, x, top, bottom, half_w, head_h):
    draw.rectangle([x - half_w // 2, top, x + half_w // 2, bottom - head_h], fill=WHITE)
    draw.polygon([(x - half_w, bottom - head_h), (x + half_w, bottom - head_h), (x, bottom)],
                 fill=WHITE)


def up_arrow(draw, x, top, bottom, half_w, head_h):
    draw.rectangle([x - half_w // 2, top + head_h, x + half_w // 2, bottom], fill=WHITE)
    draw.polygon([(x - half_w, top + head_h), (x + half_w, top + head_h), (x, top)],
                 fill=WHITE)


cx = SIZE // 2
down_arrow(d, cx - 40, 52, 204, 32, 48)   # 左：向下
up_arrow(d, cx + 40, 52, 204, 32, 48)     # 右：向上

img.save("app.ico", sizes=[(16, 16), (24, 24), (32, 32), (48, 48),
                           (64, 64), (128, 128), (256, 256)])
print("app.ico written")
