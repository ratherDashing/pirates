# Draws the AppImage's icon: a black flag with crossed sabres on a sea-blue disc.
import sys
from PIL import Image, ImageDraw

S = 4  # supersampling
N = 256 * S
img = Image.new("RGBA", (N, N), (0, 0, 0, 0))
d = ImageDraw.Draw(img)
d.ellipse((8 * S, 8 * S, N - 8 * S, N - 8 * S), fill=(24, 74, 122, 255), outline=(214, 170, 60, 255), width=10 * S)
d.rectangle((70 * S, 78 * S, 186 * S, 170 * S), fill=(16, 16, 20, 255))
d.rectangle((62 * S, 66 * S, 70 * S, 206 * S), fill=(214, 170, 60, 255))
d.line((92 * S, 96 * S, 164 * S, 152 * S), fill=(235, 235, 235, 255), width=7 * S)
d.line((164 * S, 96 * S, 92 * S, 152 * S), fill=(235, 235, 235, 255), width=7 * S)
d.ellipse((112 * S, 104 * S, 144 * S, 136 * S), fill=(235, 235, 235, 255))
d.ellipse((119 * S, 113 * S, 126 * S, 121 * S), fill=(16, 16, 20, 255))
d.ellipse((130 * S, 113 * S, 137 * S, 121 * S), fill=(16, 16, 20, 255))
img.resize((256, 256), Image.LANCZOS).save(sys.argv[1])
