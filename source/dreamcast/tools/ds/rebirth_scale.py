"""REBIRTH MODE's balance scale (Deadly Silence touch screen 9): its pictures,
from melonDS captures of the DS screen (dreamcast/overrides/sources/
rebirth_ds/scale, each the lower screen at native 256x192; how they were
taken is in Research/DS_Rebirth/PUZZLES.md).

    rebirth_scale.py SOURCES OVERRIDES_USA

On the DS the wall and shelf are a 2D picture and the scale (cpac model
0x19e) and the five gems (0x19f-0x1a2) are 3D. The scale moves in two ways:
its beam and needle turn about the stand (node rotation, 0xe0 of 4096 a turn
at most) and its two pans with their posts slide up and down (by tilt/16 px,
14 at most). Three captures hold the three end poses: level (gems on the
shelf), left pan down 14 (all gems on it) and right pan down 14. From them:
- the still picture: each pixel from a pose in which no moving part (by
  their places in that pose) covers it (the few never seen: the nearest
  seen pixel along the row);
- each pan with its post, from the level pose (slid up and down);
- the beam and needle, from the level pose, turned by the game about PIVOT;
- the front: still pixels the moving parts go behind (the stand, the base);
- the gems, from the level pose on the shelf.
check_*.png shows each pose rebuilt from the pieces beside the capture.

Writes REBIRTH/SCBG.RAW (256x256 RGBA, the still picture at 0,0),
SCFRONT.RAW (256x256 RGBA, the front, see-through elsewhere) and SCSPR.RAW
(512x256 RGBA: the left pan at (0,0) and the right pan at (80,0), 80x64,
their level place's top left at LEFT_AT/RIGHT_AT; the beam at (160,0),
BEAM x BEAM, the pivot in its middle; gem kinds 0x19f, 0x1a0, 0x1a1, 0x1a2
at (24k, 128), 24x24, their place in the middle; the pointer at (300, 128),
26x24, from CHSPR). RebirthPuzzle.cpp has the same layout.
"""
import math
import os
import sys

import numpy as np
from PIL import Image

PIVOT = (128.0, 86.0)           # the beam's turning point (fitted, see main)
TURN = 0xe0 * 2 * math.pi / 4096  # the beam at a pan's lowest
PAN = 14                        # px a pan moves at most
LEFT_RECTS = [(42, 52, 114, 80), (74, 78, 92, 112)]     # bowl, post (x0, y0, x1, y1), level
RIGHT_RECTS = [(142, 52, 214, 80), (167, 78, 185, 112)]
LEFT_AT, RIGHT_AT = (38, 40), (138, 40)    # the pan pictures' top left, level
PAN_W, PAN_H = 80, 64
BEAM_RECTS = [(126, 60, 131, 83), (88, 79, 122, 95), (134, 79, 176, 95)]   # needle, arms (level)
BEAM = 112
FRONT_RECTS = [(116, 50, 141, 112), (36, 100, 220, 150)]    # the stand, the base
GEMS = [(64, 0), (96, 1), (128, 2), (208, 3)]   # level shelf x -> gem picture (0x19f, 0x1a0, 0x1a1, 0x1a2)
GEM_Y = 152
TOL = 24


def load(src, name):
    return np.array(Image.open(os.path.join(src, name + '.png')).convert('RGB')).astype(int)


def rect_mask(rects, dy=0):
    m = np.zeros((192, 256), bool)
    for x0, y0, x1, y1 in rects:
        m[max(0, y0 + dy):max(0, y1 + dy), x0:x1] = True
    return m


def turned(img, angle, fill=0):
    """img (192x256xC) turned by angle (radians, clockwise on the screen) about PIVOT."""
    h, w = img.shape[:2]
    yy, xx = np.mgrid[0:h, 0:w]
    c, s = math.cos(angle), math.sin(angle)
    dx, dy = xx + 0.5 - PIVOT[0], yy + 0.5 - PIVOT[1]
    sx = PIVOT[0] + c * dx + s * dy - 0.5         # inverse rotation
    sy = PIVOT[1] - s * dx + c * dy - 0.5
    ix, iy = np.rint(sx).astype(int), np.rint(sy).astype(int)
    ok = (ix >= 0) & (ix < w) & (iy >= 0) & (iy < h)
    out = np.full(img.shape, fill, img.dtype)
    out[ok] = img[iy[ok], ix[ok]]
    return out


def main():
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    src, out = sys.argv[1:]
    level, ldown, rdown = load(src, 'level_floor'), load(src, 'left_down'), load(src, 'right_down')
    poses = [(level, 0, 0, 0.0), (ldown, PAN, -PAN, -TURN), (rdown, -PAN, PAN, TURN)]
    beam_level = rect_mask(BEAM_RECTS)
    gem_level = np.zeros((192, 256), bool)
    for x, k in GEMS + [(176, 0)]:
        gem_level[GEM_Y - 12:GEM_Y + 8, x - 12:x + 12] = True
    # what covers each pixel in each pose
    cover = []
    for i, (img, dl, dr, ang) in enumerate(poses):
        c = rect_mask(LEFT_RECTS, dl) | rect_mask(RIGHT_RECTS, dr)
        c |= turned(beam_level.astype(np.uint8), ang).astype(bool)
        if i == 0:
            c |= gem_level
        else:   # the gems ride the lower pan
            c |= rect_mask([(40, 50, 116, 80)], PAN) if dl > 0 else rect_mask([(140, 50, 216, 80)], PAN)
        cover.append(c)
    still = np.zeros((192, 256, 3), int)
    known = np.zeros((192, 256), bool)
    for i in (0, 1, 2):
        take = ~cover[i] & ~known
        still[take] = poses[i][0][take]
        known |= take
    # never seen (always under a post or the stand's back): the nearest seen
    # pixel along the row, the wall carrying on from beside it
    for y in range(192):
        for x in range(256):
            if not known[y, x]:
                for d in range(1, 256):
                    if x + d < 256 and known[y, x + d]:
                        still[y, x] = still[y, x + d]
                        break
                    if x - d >= 0 and known[y, x - d]:
                        still[y, x] = still[y, x - d]
                        break
    diff = lambda a, b: np.abs(a - b).sum(2) > TOL
    # the pans, from the level pose (the middle of their travel: their shading
    # changes a little up and down, as a 3D model's would; slid, they are off
    # the least both ways)
    pans = []
    for rects, img, at in ((LEFT_RECTS, level, LEFT_AT), (RIGHT_RECTS, level, RIGHT_AT)):
        area = rect_mask(rects)
        # moved away in both other poses; the post (below the bowl) is dark
        dark = level.sum(2) < 3 * 90
        bowl = rect_mask([rects[0]]) & (diff(img, ldown) | diff(img, rdown))
        for y in range(192):                    # a bowl row is whole between its ends
            xs = np.nonzero(bowl[y])[0]
            if len(xs) > 4:
                bowl[y, xs[0]:xs[-1] + 1] = True
        post = rect_mask([rects[1]]) & ~rect_mask([rects[0]]) & diff(img, ldown) & diff(img, rdown) & dark
        m = bowl | post
        spr = np.zeros((PAN_H, PAN_W, 4), np.uint8)
        x0, y0 = at[0], at[1]
        for y in range(PAN_H):
            for x in range(PAN_W):
                sx, sy = x0 + x, y0 + y
                if 0 <= sy < 192 and m[sy, sx]:
                    spr[y, x, :3] = img[sy, sx]
                    spr[y, x, 3] = 255
        # the post's lower end, hidden in the base at level: from the pose
        # in which this pan is up (left: right-down, right: left-down)
        up = rdown if rects is LEFT_RECTS else ldown
        px0, py0, px1, py1 = rects[1]
        cols = np.nonzero(post.sum(0) >= 3)[0]
        um = rect_mask([rects[1]], -PAN) & diff(up, still) & (up.sum(2) < 3 * 90)
        um[:, :] &= np.isin(np.arange(256), cols)[None, :]
        for y in range(PAN_H):
            for x in range(PAN_W):
                sx, sy = x0 + x, y0 + y - PAN
                if spr[y, x, 3] == 0 and px0 <= sx < px1 and 0 <= sy < 192 and um[sy, sx] and y0 + y >= py0 + 8:
                    spr[y, x, :3] = up[sy, sx]
                    spr[y, x, 3] = 255
        pans.append(spr)
    # the beam and needle, level
    bm = beam_level & diff(level, ldown) & diff(level, rdown) & ~rect_mask(LEFT_RECTS) & ~rect_mask(RIGHT_RECTS)
    beam = np.zeros((BEAM, BEAM, 4), np.uint8)
    bx0, by0 = int(PIVOT[0] - BEAM / 2), int(PIVOT[1] - BEAM / 2)
    for y in range(BEAM):
        for x in range(BEAM):
            sx, sy = bx0 + x, by0 + y
            if 0 <= sx < 256 and 0 <= sy < 192 and bm[sy, sx]:
                beam[y, x, :3] = level[sy, sx]
                beam[y, x, 3] = 255
    # the front: still pixels inside the stand and base areas that are the
    # same in all three poses
    same = ~diff(level, ldown) & ~diff(level, rdown)
    front_m = rect_mask(FRONT_RECTS) & same
    front = np.zeros((256, 256, 4), np.uint8)
    front[:192, :, :3] = still
    front[:192, :, 3] = np.where(front_m, 255, 0)
    # the gems
    gems = []
    for x, k in GEMS:
        g = np.zeros((24, 24, 4), np.uint8)
        m = diff(level, still)
        for y in range(24):
            for xx in range(24):
                sx, sy = x - 12 + xx, GEM_Y - 12 + y
                if m[sy, sx]:
                    g[y, xx, :3] = level[sy, sx]
                    g[y, xx, 3] = 255
        gems.append(g)
    # check: rebuild the poses
    def place(canvas, spr, x0, y0):
        h, w = spr.shape[:2]
        for y in range(h):
            for x in range(w):
                if spr[y, x, 3] and 0 <= y0 + y < 192 and 0 <= x0 + x < 256:
                    canvas[y0 + y, x0 + x] = spr[y, x, :3]
    for name, (img, dl, dr, ang) in zip(('level', 'left_down', 'right_down'), poses):
        c = still.copy()
        full = np.zeros((192, 256, 4), np.uint8)
        full[by0:by0 + BEAM, bx0:bx0 + BEAM] = beam[:min(BEAM, 192 - by0)]
        rb = turned(full, ang)
        c[rb[:, :, 3] > 0] = rb[rb[:, :, 3] > 0, :3]
        place(c, pans[0], LEFT_AT[0], LEFT_AT[1] + dl)
        place(c, pans[1], RIGHT_AT[0], RIGHT_AT[1] + dr)
        c[front_m] = still[front_m]
        if name == 'level':
            for x, k in GEMS + [(176, 0)]:
                place(c, gems[k], x - 12, GEM_Y - 12)
        err = np.abs(c - img).sum(2) > TOL
        print('%-10s rebuilt: %d pixels off' % (name, err.sum()))
        both = np.concatenate([c, img, np.where(err[:, :, None], [255, 0, 255], img)], 1).astype(np.uint8)
        Image.fromarray(both).save(os.path.join(src, 'check_%s.png' % name))
    # the files
    bg = np.zeros((256, 256, 4), np.uint8)
    bg[:192, :, :3] = still
    bg[:192, :, 3] = 255
    sheet = np.zeros((256, 512, 4), np.uint8)
    sheet[0:PAN_H, 0:PAN_W] = pans[0]
    sheet[0:PAN_H, 80:80 + PAN_W] = pans[1]
    sheet[0:BEAM, 160:160 + BEAM] = beam
    for k, g in enumerate(gems):
        sheet[128:152, 24 * k:24 * k + 24] = g
    chspr = os.path.join(out, 'REBIRTH', 'CHSPR.RAW')
    if os.path.exists(chspr):
        c = np.frombuffer(open(chspr, 'rb').read(), np.uint8).reshape(128, 256, 4)
        sheet[128:152, 300:326] = c[48:72, 200:226]
    folder = os.path.join(out, 'REBIRTH')
    os.makedirs(folder, exist_ok=True)
    open(os.path.join(folder, 'SCBG.RAW'), 'wb').write(bg.tobytes())
    open(os.path.join(folder, 'SCFRONT.RAW'), 'wb').write(front.tobytes())
    open(os.path.join(folder, 'SCSPR.RAW'), 'wb').write(sheet.tobytes())
    Image.fromarray(sheet).save(os.path.join(src, 'check_sprites.png'))
    print('scale: SCBG.RAW, SCFRONT.RAW, SCSPR.RAW')


if __name__ == '__main__':
    main()
