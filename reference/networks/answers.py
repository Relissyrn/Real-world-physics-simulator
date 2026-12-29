"""Asks the real tools what neural networks have to answer, and keeps that in answers.bin for the checks of the circuit lab.

Needs numpy, onnx, onnxruntime and torch; made with onnx 1.19.1, onnxruntime 1.23.2 and torch 2.10.0:  python answers.py

What is in the file:
    single operators    for each operator the smallest two of the ONNX project's own tests, with the answers that come with them
                        (https://github.com/onnx/onnx, Apache License 2.0). Where onnxruntime gives other answers than those,
                        the test is left out.
    networks            small ones of every kind, made with PyTorch, and what onnxruntime answers to random numbers; some of
                        them with 8 bits too, made by onnxruntime's own tools

One after the other, for each: the number of pieces, and before each piece its length (32 bits, the lowest first). The pieces
are a line "name inputs outputs relative absolute" (how many there are, and how far off an answer may be), the model, and the
inputs and outputs as ONNX's TensorProto.
"""
import collections, glob, io, logging, os, struct, tempfile, warnings
import numpy as np
import onnx
import onnxruntime as ort
import torch
from onnx import numpy_helper
from torch import nn
from torch.nn import functional as F

warnings.filterwarnings("ignore")
logging.disable(logging.CRITICAL)
HERE = os.path.dirname(os.path.abspath(__file__))
rng = np.random.default_rng(5)
torch.manual_seed(3)
file = open(os.path.join(HERE, "answers.bin"), "wb")
count = collections.Counter()


def keep(kind, name, model, ins, outs, relative=1e-3, absolute=1e-7):
    pieces = [f"{name} {len(ins)} {len(outs)} {relative:g} {absolute:g}".encode(), model, *ins, *outs]
    file.write(struct.pack("<I", len(pieces)) + b"".join(struct.pack("<I", len(p)) + p for p in pieces))
    count[kind] += 1


def ask(model, feeds, plain=False):
    how = ort.SessionOptions()
    how.log_severity_level, how.intra_op_num_threads = 4, 1
    if plain:  # every layer as it stands in the file, and none joined with the next one
        how.graph_optimization_level = ort.GraphOptimizationLevel.ORT_DISABLE_ALL
    return ort.InferenceSession(model, how, providers=["CPUExecutionProvider"]).run(None, feeds)


# ---- Single operators ----------------------------------------------------------------------------------------------------------
# Left out: what is random or only for training, and what the lab does not know: lists of tensors, texts, numbers of 4 bits and
# the short floats of 8 and 16 bits that only the largest networks use, and these operators.
RANDOM = {"Bernoulli", "RandomNormal", "RandomNormalLike", "RandomUniform", "RandomUniformLike", "Multinomial"}
TRAINING = {"Adagrad", "Adam", "Momentum", "Gradient", "NegativeLogLikelihoodLoss", "SoftmaxCrossEntropyLoss"}
UNKNOWN = {"Attention", "DeformConv", "ImageDecoder", "RotaryEmbedding", "StringNormalizer", "TensorScatter", "TfIdfVectorizer", "TreeEnsemble"}
KINDS = {onnx.TensorProto.DataType.Value(k) for k in "BOOL INT8 UINT8 INT16 UINT16 INT32 UINT32 INT64 UINT64 FLOAT16 FLOAT DOUBLE COMPLEX64 COMPLEX128".split()}


def known(graph):
    for p in [*graph.input, *graph.output]:
        if p.type.WhichOneof("value") != "tensor_type" or p.type.tensor_type.elem_type not in KINDS:
            return False
    ends = [t.data_type in KINDS for o in graph.node for a in o.attribute for t in [a.t] if a.type == onnx.AttributeProto.TENSOR]
    return all(ends) and all(known(a.g) for o in graph.node for a in o.attribute if a.type == onnx.AttributeProto.GRAPH)


def agrees(folder, ins, outs):
    """onnxruntime does not say something else. (It does not know all of them itself.)"""
    values = lambda all_: [numpy_helper.to_array(onnx.load_tensor_from_string(p)) for p in all_]
    graph = onnx.load(folder + "/model.onnx").graph
    try:
        got = ask(folder + "/model.onnx", {p.name: v for p, v in zip(graph.input, values(ins))})
    except Exception:
        return True
    return all(np.allclose(a, b, 1e-3, 1e-5, equal_nan=True) for a, b in zip(got, values(outs)) if np.asarray(a).size)


tests = collections.defaultdict(list)
for folder in glob.glob(os.path.join(os.path.dirname(onnx.__file__), "backend", "test", "data", "node", "*")):
    name = os.path.basename(folder)[5:]
    files = sorted(glob.glob(folder + "/test_data_set_0/*.pb"))
    if "training" in name or name.startswith("bernoulli") or not files:
        continue
    model = onnx.load(folder + "/model.onnx")
    old = {o.domain: o.version for o in model.opset_import}.get("", 9) < 9  # (some operators meant something else then)
    if old or any(o.domain not in ("", "ai.onnx", "ai.onnx.ml") or o.op_type in UNKNOWN or "Sequence" in o.op_type for o in model.graph.node) or not known(model.graph):
        continue
    read = lambda what: [open(folder + f"/test_data_set_0/{what}_{k}.pb", "rb").read() for k in range(sum(os.path.basename(f).startswith(what) for f in files))]
    size = os.path.getsize(folder + "/model.onnx") + sum(map(os.path.getsize, files))
    for op in {o.op_type for o in model.graph.node}:
        tests[op].append((len(model.graph.node), size, name, folder, read("input"), read("output")))
done = set()
for op in sorted(tests):
    if op in RANDOM | TRAINING:
        continue
    for nodes, size, name, folder, ins, outs in sorted(tests[op], key=lambda t: t[:3])[:2]:
        if name in done or size > 40000 or not agrees(folder, ins, outs):
            continue
        done.add(name)
        keep("single operators", name, open(folder + "/model.onnx", "rb").read(), ins, outs)


# ---- Networks --------------------------------------------------------------------------------------------------------------------
def network(name, net, *ins, kind="networks", **options):
    to = io.BytesIO()
    torch.onnx.export(net.eval(), ins, to, opset_version=17, dynamo=False, input_names=[f"x{k}" for k in range(len(ins))], **options)
    feeds = {f"x{k}": x.numpy() for k, x in enumerate(ins)}
    write(kind, name, to.getvalue(), feeds)
    return to.getvalue()


def write(kind, name, model, feeds, plain=False):
    keep(kind, name, model, [numpy_helper.from_array(x).SerializeToString() for x in feeds.values()],
         [numpy_helper.from_array(np.asarray(x)).SerializeToString() for x in ask(model, feeds, plain)], 1e-3, 2e-6)


class Reader(nn.Module):  # as LeNet: strokes, then what they make up
    def __init__(self):
        super().__init__()
        self.a, self.b, self.c, self.d = nn.Conv2d(1, 4, 5, padding=2), nn.Conv2d(4, 8, 5), nn.Linear(32, 16), nn.Linear(16, 10)

    def forward(self, x):
        x = F.max_pool2d(F.relu(self.a(x)), 2)
        x = F.max_pool2d(F.relu(self.b(x)), 2)
        return F.log_softmax(self.d(torch.tanh(self.c(x.flatten(1)))), 1)


def narrow(n, to, step):  # as MobileNet has them
    return nn.Sequential(nn.Conv2d(n, n, 3, step, 1, groups=n, bias=False), nn.BatchNorm2d(n), nn.Hardswish(), nn.Conv2d(n, to, 1, bias=False), nn.BatchNorm2d(to), nn.ReLU6())


class Remembers(nn.Module):
    def __init__(self, cells, **how):
        super().__init__()
        self.cells = cells(5, 6, **how)
        self.out = nn.Linear(12 if how.get("bidirectional") else 6, 3)

    def forward(self, x):
        return self.out(self.cells(x)[0])


class Writer(nn.Module):  # as a language model: words so far, and how likely each one is next
    def __init__(self):
        super().__init__()
        self.words, self.places = nn.Embedding(20, 16), nn.Parameter(torch.randn(1, 12, 16))
        self.ask, self.out, self.even, self.next = nn.Linear(16, 48), nn.Linear(16, 16), nn.LayerNorm(16), nn.Linear(16, 20, bias=False)

    def forward(self, t):
        x = self.words(t) + self.places[:, :t.shape[1]]
        n, long, wide = x.shape
        q, k, v = self.ask(self.even(x)).view(n, long, 3, 2, 8).permute(2, 0, 3, 1, 4).unbind(0)
        x = x + self.out(F.scaled_dot_product_attention(q, k, v, is_causal=True).transpose(1, 2).reshape(n, long, wide))
        return self.next(x), torch.topk(self.next(x)[:, -1], 3)[1]


class Painter(nn.Module):  # as U-Net: smaller, larger again, and past that
    def __init__(self):
        super().__init__()
        self.a, self.b, self.up, self.out = nn.Conv2d(1, 4, 3, 1, 1), nn.Conv2d(4, 8, 3, 2, 1), nn.ConvTranspose2d(8, 4, 4, 2, 1), nn.Conv2d(8, 1, 1)
        self.group, self.each, self.bend = nn.GroupNorm(4, 8), nn.InstanceNorm2d(4, affine=True), nn.PReLU(4)

    def forward(self, x):
        a = self.bend(self.each(self.a(x)))
        b = F.leaky_relu(self.group(self.b(a)), 0.1)
        return torch.sigmoid(self.out(torch.cat([a, self.up(b)], 1))), F.interpolate(b, scale_factor=2, mode="bilinear", align_corners=False), F.interpolate(b, scale_factor=2)


class Finder(nn.Module):  # the end of a network that finds things in pictures
    def __init__(self):
        super().__init__()
        self.a, self.b, self.bend = nn.Conv2d(3, 6, 3, 4, 1), nn.Conv2d(6, 21, 1), nn.SiLU()

    def forward(self, x):
        p = self.b(self.bend(self.a(x)))
        n, _, h, w = p.shape
        p = p.view(n, 3, 7, h, w).permute(0, 1, 3, 4, 2).sigmoid()
        places = torch.stack(torch.meshgrid(torch.arange(w), torch.arange(h), indexing="xy"), 2).float()
        return torch.cat([(p[..., :2] * 2 - 0.5 + places) * 4, p[..., 2:]], -1).flatten(1, 3)


class Odds(nn.Module):  # and what is seldom met
    def __init__(self):
        super().__init__()
        self.c, self.t, self.d = nn.Conv1d(4, 6, 5, 2, 3, 2), nn.ConvTranspose1d(6, 4, 3, 2, 1, 1, dilation=2), nn.Conv3d(2, 4, (3, 2, 1), (1, 2, 1), (1, 0, 1), groups=2)

    def forward(self, x, y):
        return (self.t(self.c(x)), self.d(y), F.avg_pool2d(x[None], 3, 2, 1, ceil_mode=True), F.max_pool2d(x[None], 3, 2, 1, ceil_mode=True), F.elu(x).cumsum(1), F.softplus(x), F.pad(x, (1, 2), "reflect"),
                torch.einsum("bct,bdt->bcd", x, x), x.std((1, 2)), torch.where(x > 0, x, -x ** 2), F.gelu(x, approximate="tanh"), x.argmax(1),
                F.grid_sample(x[:, None], torch.tanh(y[:, 0, :2, :3, :2]), align_corners=False))


r = torch.randn
made = {}
made["reader"] = network("reader", Reader(), r(2, 1, 16, 16)), (2, 1, 16, 16)
network("mobile", nn.Sequential(nn.Conv2d(3, 4, 3, 2, 1), narrow(4, 8, 1), narrow(8, 12, 2), nn.AdaptiveAvgPool2d(1), nn.Flatten(), nn.Linear(12, 5), nn.Softmax(1)), r(2, 3, 16, 16))
made["lstm"] = network("lstm", Remembers(nn.LSTM, num_layers=2, batch_first=True), r(2, 7, 5)), (2, 7, 5)
network("lstm-both-ways", Remembers(nn.LSTM, bidirectional=True), r(7, 2, 5))
network("gru", Remembers(nn.GRU, bidirectional=True, batch_first=True), r(2, 7, 5))
network("rnn", Remembers(nn.RNN, nonlinearity="relu"), r(7, 2, 5))
made["transformer"] = network("transformer", nn.TransformerEncoder(nn.TransformerEncoderLayer(16, 2, 24, batch_first=True, activation="gelu"), 1), r(2, 6, 16)), (2, 6, 16)
network("writer", Writer(), torch.randint(0, 20, (2, 9)), dynamic_axes={"x0": {0: "batch", 1: "time"}})
network("painter", Painter(), r(1, 1, 16, 12))
network("finder", Finder(), r(1, 3, 32, 24))
network("odds", Odds(), r(3, 4, 15), r(3, 2, 4, 6, 3))

from onnxruntime.quantization import CalibrationDataReader, QuantFormat, QuantType, quantize_dynamic, quantize_static


class Samples(CalibrationDataReader):
    def __init__(self, shape):
        self.all = iter([{"x0": rng.standard_normal(shape).astype(np.float32)} for _ in range(8)])

    def get_next(self):
        return next(self.all, None)


with tempfile.TemporaryDirectory() as folder:
    a, b = folder + "/a.onnx", folder + "/b.onnx"
    for name, (model, shape) in made.items():
        open(a, "wb").write(model)
        x = {"x0": rng.standard_normal(shape).astype(np.float32)}
        if name != "lstm":
            quantize_dynamic(a, b, weight_type=QuantType.QInt8 if name == "transformer" else QuantType.QUInt8)
            write("networks with 8 bits", name + "-8-dynamic", open(b, "rb").read(), x, True)
        for form in (QuantFormat.QDQ, QuantFormat.QOperator):
            quantize_static(a, b, Samples(shape), quant_format=form, per_channel=True, activation_type=QuantType.QUInt8, weight_type=QuantType.QInt8)
            write("networks with 8 bits", name + ("-8-qdq" if form == QuantFormat.QDQ else "-8-qop"), open(b, "rb").read(), x, True)

print(", ".join(f"{n} {k}" for k, n in count.items()), "in", file.tell(), "bytes")
