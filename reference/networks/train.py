"""Makes the two small neural networks of the circuit lab's ready circuits, and writes them into circuit/models.cpp.

    digits.tflite   reads a handwritten digit: a picture of 28 x 28 dots goes in, how likely each of the ten digits is comes out
    sine.tflite     the first example of TensorFlow Lite for Microcontrollers: a network that has learned the sine

Needs numpy, torch, scikit-learn, Pillow and flatbuffers; takes some minutes:  python train.py [folder for the .tflite files]

It also writes digits.bin for the checks of the circuit lab: 80 pictures that were not used for the training (28 x 28 bytes
each; 40 drawn, 40 written), which digits they are (a byte each), and how likely PyTorch thinks each of the ten is (32-bit floats).

The first one reckons with whole numbers of 8 bits, as networks on small computers do; the second one with ordinary numbers.

The digits are drawn here: a pen goes along the strokes of which people build each digit, a little different every time. To
them come digits in the handwriting fonts of this computer, and a thousand that people have really written: the "Optical
Recognition of Handwritten Digits" of E. Alpaydin and C. Kaynak (UCI Machine Learning Repository, CC BY 4.0), which are a part
of scikit-learn. The other 797 of those are for the test only.
"""
import base64, math, os, sys
import flatbuffers
import numpy as np
import torch
from PIL import Image, ImageDraw, ImageFont
from torch import nn

HERE = os.path.dirname(os.path.abspath(__file__))
rng = np.random.default_rng(2026)
torch.manual_seed(2026)

# ---- Digits --------------------------------------------------------------------------------------------------------------
# The strokes: points in a box of 1 x 1, y downwards. "~": a smooth line through them, "-": straight ones.
ROUND = [(.5, 0), (.17, .17), (.04, .5), (.17, .84), (.5, 1), (.83, .84), (.96, .5), (.83, .17), (.5, 0)]
STROKES = {
    0: [["~" , ROUND]],
    1: [["-", [(.5, 0), (.5, 1)]], ["-", [(.15, .27), (.55, 0), (.55, 1)]], ["-", [(.15, .25), (.5, 0), (.5, 1)], "-", [(.1, 1), (.9, 1)]]],
    2: [["~", [(.08, .27), (.25, .05), (.6, 0), (.87, .2), (.75, .47), (.4, .75), (.05, 1)], "-", [(.05, 1), (.97, 1)]],
        ["~", [(.1, .2), (.4, 0), (.8, .12), (.8, .42), (.45, .75), (.12, .97), (.12, .82), (.35, .82), (.65, .98), (.97, .93)]]],
    3: [["~", [(.08, .13), (.42, 0), (.8, .12), (.76, .38), (.38, .47)], "~", [(.38, .47), (.82, .58), (.9, .8), (.5, 1), (.05, .87)]],
        ["-", [(.08, .02), (.88, .02), (.4, .42)], "~", [(.4, .42), (.82, .52), (.9, .78), (.5, 1), (.05, .88)]]],
    4: [["-", [(.62, 0), (.03, .66), (.97, .66)], "-", [(.7, .36), (.7, 1)]], ["-", [(.15, 0), (.1, .52), (.9, .5)], "-", [(.78, 0), (.76, 1)]],
        ["-", [(.72, 1), (.72, 0), (.03, .68), (.97, .68)]]],
    5: [["-", [(.88, .01), (.2, 0), (.14, .43)], "~", [(.14, .43), (.5, .35), (.87, .52), (.85, .84), (.45, 1), (.05, .87)]]],
    6: [["~", [(.75, 0), (.38, .2), (.1, .58), (.2, .92), (.55, 1), (.9, .8), (.77, .54), (.42, .5), (.13, .7)]],
        ["~", [(.45, 0), (.18, .4), (.12, .78), (.4, 1), (.82, .88), (.78, .6), (.4, .56), (.14, .74)]]],
    7: [["-", [(.04, .02), (.95, .02), (.4, 1)]], ["-", [(.04, .02), (.95, .02), (.4, 1)], "-", [(.28, .5), (.85, .48)]],
        ["-", [(.05, .16), (.06, .01), (.95, .01)], "~", [(.95, .01), (.62, .45), (.45, 1)]]],
    8: [["~", [(.8, .13), (.5, 0), (.17, .13), (.26, .36), (.72, .6), (.88, .83), (.5, 1), (.12, .84), (.26, .6), (.72, .37), (.8, .13)]],
        ["~", [(.5, .46), (.17, .3), (.22, .06), (.5, 0), (.78, .06), (.83, .3), (.5, .46)], "~", [(.5, .46), (.12, .6), (.12, .87), (.5, 1), (.88, .87), (.88, .6), (.5, .46)]]],
    9: [["~", [(.85, .28), (.6, .03), (.25, .07), (.1, .3), (.3, .52), (.65, .48), (.85, .25)], "-", [(.85, .22), (.82, .6), (.7, 1)]],
        ["~", [(.86, .28), (.6, .02), (.22, .08), (.1, .32), (.34, .52), (.7, .46), (.86, .24)], "~", [(.86, .22), (.88, .6), (.68, .94), (.25, .97)]]],
}


def along(points, smooth):
    """Many points on the line through these (a spline of Catmull and Rom, or straight stretches)."""
    p = np.asarray(points, float)
    if not smooth:
        return np.concatenate([a + (b - a) * np.linspace(0, 1, 10)[:, None] for a, b in zip(p, p[1:])])
    closed = np.allclose(p[0], p[-1], atol=.12)
    q = np.concatenate([[p[-2] if closed else 2 * p[0] - p[1]], p, [p[1] if closed else 2 * p[-1] - p[-2]]])
    t = np.linspace(0, 1, 9)[:, None]
    return np.concatenate([.5 * (2 * b + (c - a) * t + (2 * a - 5 * b + 4 * c - d) * t ** 2 + (3 * b - a - 3 * c + d) * t ** 3) for a, b, c, d in zip(q, q[1:], q[2:], q[3:])])


def turned(points, wide):
    """As a hand would write them today: wider or narrower, leaning, turned a little."""
    a, lean = math.radians(np.clip(rng.normal(0, 7), -18, 18)), np.clip(rng.normal(.06, .16), -.35, .45)
    p = (points - .5) * [wide, 1]
    p = np.stack([p[:, 0] - lean * p[:, 1], p[:, 1]], 1)
    return p @ np.array([[math.cos(a), math.sin(a)], [-math.sin(a), math.cos(a)]])


def drawn(digit):
    """A digit from its strokes, black (0) on white (1), 112 x 112 dots."""
    way = STROKES[digit][rng.integers(len(STROKES[digit]))]
    parts = [along(np.asarray(p) + rng.normal(0, .035, (len(p), 2)), k == "~") for k, p in zip(way[::2], way[1::2])]
    if len(parts) > 1 and way[1][-1] == way[3][0]:
        parts[1] += (parts[0][-1] - parts[1][0]) * np.linspace(1, 0, len(parts[1]))[:, None]  # (the pen was not lifted)
    cut = np.cumsum([len(p) for p in parts])[:-1]
    p = np.split(turned(np.concatenate(parts), rng.uniform(.42, .95)), cut)
    im = Image.new("L", (112, 112), 255)
    pen, thick = ImageDraw.Draw(im), rng.uniform(5, 19)
    for stroke in p:
        q = [tuple(x) for x in stroke * 78 + 56]
        pen.line(q, fill=0, width=int(round(thick)), joint="curve")
        for x, y in (q[0], q[-1]):
            pen.ellipse([x - thick / 2, y - thick / 2, x + thick / 2, y + thick / 2], fill=0)
    return np.asarray(im, np.float32) / 255


FONTS = [f for f in ("segoepr.ttf", "segoeprb.ttf", "segoesc.ttf", "Inkfree.ttf", "BRADHITC.TTF", "LHANDW.TTF", "comic.ttf", "segoeui.ttf", "segoeuil.ttf", "arial.ttf")
         if os.path.exists("C:/Windows/Fonts/" + f)]


def typed(digit):
    font = ImageFont.truetype("C:/Windows/Fonts/" + FONTS[rng.integers(len(FONTS))], 74)
    im = Image.new("L", (112, 112), 255)
    ImageDraw.Draw(im).text((56, 56), str(digit), fill=0, font=font, anchor="mm")
    a, b, c, d = rng.normal(1, .12), rng.normal(0, .14), rng.normal(0, .1), rng.normal(1, .1)
    return np.asarray(im.transform((112, 112), Image.AFFINE, (a, b, 56 * (1 - a - b), c, d, 56 * (1 - c - d)), Image.BILINEAR, fillcolor=255), np.float32) / 255


def prepared(grey):
    """What the programs on the boards do too: where there is ink, enlarged or reduced to 20 dots, in the middle of 28 x 28; ink is 1."""
    ink = np.clip((grey.max() - grey) / max(1e-6, grey.max() - grey.min()), 0, 1)
    rows, cols = np.flatnonzero((ink > .5).any(1)), np.flatnonzero((ink > .5).any(0))
    top, high, left, wide = rows[0], rows[-1] - rows[0] + 1, cols[0], cols[-1] - cols[0] + 1
    size = max(high, wide)
    h, w = max(1, round(20 * high / size)), max(1, round(20 * wide / size))
    part = Image.fromarray(ink[top:top + high, left:left + wide]).resize((w, h), Image.BOX)
    to = np.zeros((28, 28), np.float32)
    y, x = (28 - h) // 2, (28 - w) // 2
    to[y:y + h, x:x + w] = np.asarray(part)
    return to


def many(make, n):
    labels = np.arange(n) % 10
    return np.stack([prepared(make(int(k))) for k in labels]), labels


def written():
    """The real ones have 8 x 8 dots only: they are enlarged smoothly."""
    from sklearn.datasets import load_digits
    data = load_digits()
    big = [Image.fromarray(16 - np.pad(i, 1).astype(np.float32)).resize((100, 100), Image.BICUBIC) for i in data.images]
    return np.stack([prepared(np.clip(np.asarray(b), 0, 16)) for b in big]), data.target


def digits():
    real, label = written()
    x = [many(drawn, 60000), many(typed, 8000), (np.tile(real[:1000], (6, 1, 1)), np.tile(label[:1000], 6))]
    X, Y = torch.tensor(np.concatenate([a for a, _ in x]))[:, None], torch.tensor(np.concatenate([b for _, b in x]))
    tests = {"drawn": many(drawn, 5000), "typed": many(typed, 1000), "written": (real[1000:], label[1000:])}
    net = nn.Sequential(nn.Conv2d(1, 8, 3), nn.ReLU(), nn.MaxPool2d(2), nn.Conv2d(8, 16, 3), nn.ReLU(), nn.MaxPool2d(2), nn.Flatten(), nn.Dropout(.2), nn.Linear(400, 32), nn.ReLU(), nn.Linear(32, 10))
    rounds, size = 8, 128
    learn = torch.optim.AdamW(net.parameters(), 2e-3, weight_decay=1e-3)
    plan = torch.optim.lr_scheduler.OneCycleLR(learn, 4e-3, total_steps=rounds * (len(X) // size))
    for turn in range(rounds):
        net.train()
        for k in torch.randperm(len(X))[:len(X) // size * size].view(-1, size):
            loss = nn.functional.cross_entropy(net(X[k]), Y[k], label_smoothing=.03)
            learn.zero_grad(), loss.backward(), learn.step(), plan.step()
        net.eval()
        with torch.no_grad():
            print("digits, round %d: right" % (turn + 1), ", ".join("%s %.2f %%" % (n, 100 * (net(torch.tensor(a)[:, None]).argmax(1).numpy() == b).mean()) for n, (a, b) in tests.items()), flush=True)
    return net, X[torch.randperm(len(X))[:2000]], tests


def sine():
    """How well it goes depends on where it starts: the best of eight."""
    x, tries = torch.linspace(0, 2 * math.pi, 1000)[:, None], []
    for _ in range(8):
        net = nn.Sequential(nn.Linear(1, 16), nn.ReLU(), nn.Linear(16, 16), nn.ReLU(), nn.Linear(16, 1))
        learn = torch.optim.Adam(net.parameters(), 1e-2)
        plan = torch.optim.lr_scheduler.CosineAnnealingLR(learn, 4000)
        for _ in range(4000):
            loss = ((net(x) - x.sin()) ** 2).mean()
            learn.zero_grad(), loss.backward(), learn.step(), plan.step()
        off = (net(x) - x.sin()).abs().detach()
        tries.append((float(off.max()), float(off.mean()), net.eval()))
    best = min(tries, key=lambda t: t[0])
    print("sine: off by %.4f on average, by %.4f at most" % (best[1], best[0]))
    return best[2], x


# ---- As a .tflite ---------------------------------------------------------------------------------------------------------
class Lite:
    """Writes the file: a table of tensors and a list of operators (tensorflow/lite/schema/schema.fbs)."""
    KINDS = {"float32": 0, "int32": 2, "int8": 9}

    def __init__(self, about):
        self.about, self.tensors, self.buffers, self.codes, self.ops = about, [], [b""], [], []

    def tensor(self, name, shape, scale, zero, data=None):  # scale 0: ordinary numbers
        if data is not None:
            self.buffers.append(data.tobytes())
        kind = data.dtype.name if data is not None else "int8" if np.all(scale) else "float32"
        self.tensors.append((name, list(shape), kind, len(self.buffers) - 1 if data is not None else 0, np.atleast_1d(scale), np.atleast_1d(zero)))
        return len(self.tensors) - 1

    def op(self, code, ins, outs, table, options, version):
        if (code, version) not in self.codes:
            self.codes.append((code, version))
        self.ops.append((self.codes.index((code, version)), ins, outs, table, options))

    def write(self, first, last):
        b = flatbuffers.Builder(1 << 15)

        def vector(items, size, put):
            b.StartVector(size, len(items), size)
            for i in reversed(items):
                put(i)
            return b.EndVector()

        def table(slots, *fields):
            b.StartObject(slots)
            for put, slot, value, usual in fields:
                put(slot, value, usual)
            return b.EndObject()

        ref, i32, i8, f32 = b.PrependUOffsetTRelativeSlot, b.PrependInt32Slot, b.PrependInt8Slot, b.PrependFloat32Slot
        ints = lambda v: vector([int(i) for i in v], 4, b.PrependInt32)
        refs = lambda v: vector(v, 4, b.PrependUOffsetTRelative)

        def bytes_(data):
            b.StartVector(1, len(data), 16)
            b.head -= len(data)
            b.Bytes[b.head:b.head + len(data)] = data
            return b.EndVector()

        buffers = [table(1, (ref, 0, bytes_(d), 0)) if d else table(1) for d in self.buffers]
        tensors = []
        for name, shape, kind, buffer, scale, zero in self.tensors:
            s, z = (vector([float(i) for i in scale], 4, b.PrependFloat32), vector([int(i) for i in zero], 8, b.PrependInt64)) if np.all(scale) else (0, 0)
            means, name, shape = table(7, (ref, 2, s, 0), (ref, 3, z, 0)), b.CreateString(name), ints(shape)
            tensors.append(table(6, (ref, 0, shape, 0), (i8, 1, self.KINDS[kind], 0), (b.PrependUint32Slot, 2, buffer, 0), (ref, 3, name, 0), (ref, 4, means, 0)))
        ops = []
        for code, ins, outs, kind, options in self.ops:
            with_, ins, outs = table(8, *[(f32 if isinstance(v, float) else i32 if v > 127 or slot in WIDE.get(kind, ()) else i8, slot, v, 0) for slot, v in options]), ints(ins), ints(outs)
            ops.append(table(5, (b.PrependUint32Slot, 0, code, 0), (ref, 1, ins, 0), (ref, 2, outs, 0), (b.PrependUint8Slot, 3, kind, 0), (ref, 4, with_, 0)))
        codes = [table(4, (i8, 0, c, 0), (i32, 2, v, 1), (i32, 3, c, 0)) for c, v in self.codes]
        all_, first, last, ops, name = refs(tensors), ints(first), ints(last), refs(ops), b.CreateString("main")
        graph = refs([table(5, (ref, 0, all_, 0), (ref, 1, first, 0), (ref, 2, last, 0), (ref, 3, ops, 0), (ref, 4, name, 0))])
        codes, about, buffers = refs(codes), b.CreateString(self.about), refs(buffers)
        b.Finish(table(5, (b.PrependUint32Slot, 0, 3, 0), (ref, 1, codes, 0), (ref, 2, graph, 0), (ref, 3, about, 0), (ref, 4, buffers, 0)), file_identifier=b"TFL3")
        return bytes(b.Output())


WIDE = {1: (1, 2, 4, 5), 5: (1, 2, 3, 4), 17: ()}  # which options are numbers of 32 bits: of a convolution, of a pooling


def spread(x):
    """The step and the zero with which 8 bits reach from the smallest to the largest number."""
    low, high = min(float(x.min()), 0.), max(float(x.max()), 0.)
    step = (high - low) / 255
    return np.float32(step), int(np.clip(round(-128 - low / step), -128, 127))


@torch.no_grad()
def small(net, x, softmax, about, first, last, whole=True):
    """The network as a file. whole: with whole numbers of 8 bits; the samples in x then show how large the numbers become."""
    lite = Lite(about)
    layers = [m for m in net if not isinstance(m, nn.Dropout)]
    reach = spread if whole else lambda x: (np.float32(0), 0)
    step, zero = reach(x)
    picture = x.dim() == 4
    at = start = lite.tensor(first, (1, x.shape[2], x.shape[3], 1) if picture else (1, x.shape[1]), step, zero)
    k, maps = 0, None
    while k < len(layers):
        m = layers[k]
        if isinstance(m, nn.Flatten):
            maps = x.shape[1:]
        x = m(x)
        if isinstance(m, (nn.Conv2d, nn.Linear)):
            fused = k + 1 < len(layers) and isinstance(layers[k + 1], nn.ReLU)
            if fused:
                k, x = k + 1, layers[k + 1](x)
            to, zero_to = reach(x)
            w, bias = m.weight.detach().numpy(), m.bias.detach().numpy()
            if not whole:
                scale, q = np.float32(0), w
            elif isinstance(m, nn.Conv2d):
                w = w.transpose(0, 2, 3, 1)
                scale = (np.abs(w).max((1, 2, 3)) / 127).astype(np.float32)           # one step for each filter
                q = np.round(w / scale[:, None, None, None])
            else:
                if maps:                                                               # PyTorch counts the maps first, TensorFlow last
                    w, maps = w.reshape(-1, *maps).transpose(0, 2, 3, 1).reshape(len(w), -1), None
                scale = np.float32(np.abs(w).max() / 127)
                q = np.round(w / scale)
            wide = (scale * step).astype(np.float32)
            if whole:
                q, bias = np.clip(q, -127, 127).astype(np.int8), np.round(bias / wide).astype(np.int32)
            wi = lite.tensor("weights_%d" % k, q.shape, scale, np.zeros_like(np.atleast_1d(scale), int), q)
            bi = lite.tensor("bias_%d" % k, bias.shape, wide, np.zeros_like(np.atleast_1d(wide), int), bias)
            shape = (1, x.shape[2], x.shape[3], x.shape[1]) if x.dim() == 4 else (1, x.shape[1])
            out = lite.tensor("layer_%d" % k if k + 1 < len(layers) or softmax else last, shape, to, zero_to)
            if isinstance(m, nn.Conv2d):
                lite.op(3, [at, wi, bi], [out], 1, [(0, 1), (1, 1), (2, 1), (3, int(fused)), (4, 1), (5, 1)], 3)   # CONV_2D, without a margin
            else:
                lite.op(9, [at, wi, bi], [out], 8, [(0, int(fused))], 4 if whole else 1)                           # FULLY_CONNECTED
            at, step, zero = out, to, zero_to
        elif isinstance(m, nn.MaxPool2d):
            out = lite.tensor("layer_%d" % k, (1, x.shape[2], x.shape[3], x.shape[1]), step, zero)
            lite.op(17, [at], [out], 5, [(0, 1), (1, 2), (2, 2), (3, 2), (4, 2)], 2)                               # MAX_POOL_2D
            at = out
        k += 1
    if softmax:
        out = lite.tensor(last, (1, x.shape[1]), np.float32(1 / 256), -128)
        lite.op(25, [at], [out], 9, [(0, 1.0)], 2)
        at = out
    return lite.write([start], [at])


def main():
    folder = sys.argv[1] if len(sys.argv) > 1 else ""
    net, x, tests = digits()
    some = np.round(np.concatenate([tests["drawn"][0][:40], tests["written"][0][:40]]) * 255).astype(np.uint8)
    with torch.no_grad(), open(os.path.join(HERE, "digits.bin"), "wb") as to:
        to.write(some.tobytes() + np.concatenate([tests["drawn"][1][:40], tests["written"][1][:40]]).astype(np.uint8).tobytes())
        to.write(net(torch.tensor(some[:, None] / np.float32(255))).softmax(1).numpy().tobytes())
    files = {"digits.tflite": small(net, x, True, "Reads a handwritten digit. Trained by reference/networks/train.py", "picture", "digits")}
    net, x = sine()
    files["sine.tflite"] = small(net, x, False, "The sine of 0 to 2 pi. Trained by reference/networks/train.py", "x", "sine_x", whole=False)
    text = '''// =============================================================================
//  circuit/models.cpp  -  small neural networks for the ready circuits
// =============================================================================
//  Written by reference/networks/train.py: the files themselves, as base64.
// =============================================================================
#include "models.hpp"

namespace ckt {
namespace {

'''
    for name, data in files.items():
        print(name, len(data), "bytes")
        if folder:
            open(os.path.join(folder, name), "wb").write(data)
        lines = base64.b64encode(data).decode()
        lines = [lines[k:k + 160] for k in range(0, len(lines), 160)]
        text += "const char* const k%s[] = {\n%s};\n" % (name.split(".")[0].capitalize(), "".join('    "%s",\n' % s for s in lines))
    text += "\n}  // namespace\n\n" + CODE + "\n}  // namespace ckt\n"
    open(os.path.join(HERE, "..", "..", "circuit", "models.cpp"), "w", newline="\n").write(text)
    if folder:
        x = np.concatenate([a for a, _ in tests.values()])
        np.save(os.path.join(folder, "digits_x.npy"), np.round(x * 255).astype(np.uint8))
        np.save(os.path.join(folder, "digits_y.npy"), np.concatenate([b for _, b in tests.values()]).astype(np.uint8))


CODE = '''template <size_t N>
std::string joined(const char* const (&lines)[N]) {
    std::string  r;
    unsigned int bits = 0, have = 0;
    for (const char* l : lines)
        for (; *l && *l != '='; ++l) {
            const char c = *l;
            bits = bits << 6 | static_cast<unsigned int>(c >= 'a' ? c - 'a' + 26 : c >= 'A' ? c - 'A' : c >= '0' ? c - '0' + 52 : c == '+' ? 62 : 63);
            if ((have += 6) >= 8) have -= 8, r += static_cast<char>(bits >> have & 255);
        }
    return r;
}

std::string modelNamed(const std::string& name) { return name == "digits.tflite" ? joined(kDigits) : name == "sine.tflite" ? joined(kSine) : std::string(); }
'''

main()
