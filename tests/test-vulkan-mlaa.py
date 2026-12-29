"""Compare same-frame BGRA8 dumps from the Vulkan MLAA pass with a scalar reference."""
import struct
import sys
from pathlib import Path


def read(path):
    data = Path(path).read_bytes()
    w, h, planes, bits = struct.unpack_from("<iiHH", data, 18)
    assert data[:2] == b"BM" and h < 0 and planes == 1 and bits == 32
    assert struct.unpack_from("<I", data, 10)[0] == 54
    assert len(data) == 54 - 4*w*h
    return w, -h, data[54:]


def compare(before, after):
    w, h, pixels = read(before)
    ow, oh, output = read(after)
    assert (w, h) == (ow, oh) and pixels[3::4] == output[3::4]
    y = [722*b + 7152*g + 2126*r for b,g,r,_ in struct.iter_unpack("4B", pixels)]
    def pos(x, row):
        return min(h-1, max(0,row))*w + min(w-1, max(0,x))

    def end(x, row, dx, dy, step, center, delta):
        sign = 1 if delta > 0 else -1
        for length in range(1,9):
            x += step*dy
            row += step*dx
            if not (0 <= x < w and 0 <= row < h):
                break
            v = y[row*w+x]
            if sign*(y[pos(x+dx,row+dy)]-v) < abs(delta)/2:
                return length if sign*(v-center) > abs(delta)/2 else -length
        return -9

    changed = checked = errors = 0
    for i, (src, dst) in enumerate(zip(memoryview(pixels).cast("I"), memoryview(output).cast("I"))):
        row,x = divmod(i,w)
        if src != dst:
            changed += 1
        elif i%97 and x not in (0,w-1) and row not in (0,h-1):
            continue
        checked += 1
        best, other = 0, i
        for dx,dy in ((1,0),(-1,0),(0,1),(0,-1)):
            n = pos(x+dx,row+dy)
            delta = y[n]-y[i]
            if 25*abs(delta) < max(2550000,3*max(y[i],y[n])):
                continue
            a,b = (end(x,row,dx,dy,step,y[i],delta) for step in (1,-1))
            near = min((a,b),key=abs)
            span = abs(a)+abs(b)-1
            if near < 0 or span < 2:
                continue
            weight = .5-(near-.5)/span
            if weight > best:
                best,other = weight,n
        expected = [round(pixels[i*4+c]*(1-best)+pixels[other*4+c]*best) for c in range(3)]
        if any(abs(output[i*4+c]-expected[c])>1 for c in range(3)):
            errors += 1
    print(f"{w}x{h}, changed {changed}, checked {checked}, mismatches {errors}")
    assert changed and not errors


if __name__ == "__main__":
    compare(*sys.argv[1:])
