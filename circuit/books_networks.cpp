// =============================================================================
//  circuit/books_networks.cpp  -  the libraries that run neural networks
// =============================================================================
//  onnxruntime and TensorFlow Lite (tflite_runtime, or ai_edge_litert, as it is called
//  now) for a Raspberry Pi, microlite for MicroPython, TensorFlowLite.h for sketches. What
//  they do themselves is little: the work is done by _networks (network_python.cpp).
// =============================================================================
#include "machine.hpp"

namespace ckt {
namespace {

constexpr int           kPi = Book::Pi, kMicro = Book::Micro;
const std::vector<Book> kBooks = {
    {"onnxruntime.capi.onnxruntime_pybind11_state", kPi, R"py(
import _networks as _n
Fail, InvalidArgument, NoSuchFile, NoModel, EngineError, RuntimeException = _n.Fail, _n.InvalidArgument, _n.NoSuchFile, _n.NoModel, _n.EngineError, _n.RuntimeException
InvalidProtobuf, ModelLoaded, NotImplemented, InvalidGraph, EPFail = _n.InvalidProtobuf, _n.ModelLoaded, _n.NotImplemented, _n.InvalidGraph, _n.EPFail
_kinds = {1: (Fail, "FAIL"), 2: (InvalidArgument, "INVALID_ARGUMENT"), 3: (NoSuchFile, "NO_SUCHFILE"), 7: (InvalidProtobuf, "INVALID_PROTOBUF"), 9: (NotImplemented, "NOT_IMPLEMENTED"), 10: (InvalidGraph, "INVALID_GRAPH")}
def _fault(code, text):
    kind, name = _kinds[code]
    return kind("[ONNXRuntimeError] : %d : %s : %s" % (code, name, text))
)py", nullptr},
    {"onnxruntime", kPi, R"py(
import _networks as _n, numpy as _np, warnings as _w
from onnxruntime.capi.onnxruntime_pybind11_state import _fault
__version__ = "1.23.2"
_all = ["AzureExecutionProvider", "CPUExecutionProvider"]
class _Choice:
    def __init__(self, kind, name, value):
        self._kind, self.name, self.value = kind, name, value
    def __repr__(self):
        return "<%s.%s: %d>" % (self._kind, self.name, self.value)
    def __str__(self):
        return self._kind + "." + self.name
    def __int__(self):
        return self.value
    def __hash__(self):
        return hash(self.value)
    def __eq__(self, other):
        return isinstance(other, _Choice) and other._kind == self._kind and other.value == self.value
class GraphOptimizationLevel:
    pass
class ExecutionMode:
    pass
class ExecutionOrder:
    pass
def _choices(of, name, all):
    for word, value in all:
        setattr(of, word, _Choice(name, word, value))
_choices(GraphOptimizationLevel, "GraphOptimizationLevel", [("ORT_DISABLE_ALL", 0), ("ORT_ENABLE_BASIC", 1), ("ORT_ENABLE_EXTENDED", 2), ("ORT_ENABLE_LAYOUT", 3), ("ORT_ENABLE_ALL", 99)])
_choices(ExecutionMode, "ExecutionMode", [("ORT_SEQUENTIAL", 0), ("ORT_PARALLEL", 1)])
_choices(ExecutionOrder, "ExecutionOrder", [("DEFAULT", 0), ("PRIORITY_BASED", 1), ("MEMORY_EFFICIENT", 2)])
class _Options:
    def __init__(self):
        for k in self._known:
            super().__setattr__(k, self._known[k])
    def __setattr__(self, name, value):
        if name not in self._known:
            raise AttributeError("'onnxruntime.capi.onnxruntime_pybind11_state.%s' object has no attribute '%s'" % (type(self).__name__, name))
        was = self._known[name]
        if isinstance(was, bool) != isinstance(value, bool) or not isinstance(value, type(was)):
            raise TypeError("%s.%s: %s is needed, not %r" % (type(self).__name__, name, "one of %s's" % was._kind if isinstance(was, _Choice) else type(was).__name__, value))
        super().__setattr__(name, value)
class SessionOptions(_Options):
    _known = {"enable_cpu_mem_arena": True, "enable_mem_pattern": True, "enable_mem_reuse": True, "enable_profiling": False, "execution_mode": ExecutionMode.ORT_SEQUENTIAL,
              "execution_order": ExecutionOrder.DEFAULT, "graph_optimization_level": GraphOptimizationLevel.ORT_ENABLE_ALL, "inter_op_num_threads": 0, "intra_op_num_threads": 0,
              "log_severity_level": -1, "log_verbosity_level": 0, "logid": "", "optimized_model_filepath": "", "profile_file_prefix": "onnxruntime_profile_",
              "use_deterministic_compute": False, "use_per_session_threads": True}
    def __init__(self):
        super().__init__()
        object.__setattr__(self, "_more", {})
    def add_session_config_entry(self, key, value):
        self._more[key] = value
    def get_session_config_entry(self, key):
        if key not in self._more:
            raise RuntimeError("SessionOptions does not have configuration with key: " + key)
        return self._more[key]
    def add_free_dimension_override_by_name(self, name, size):
        pass
    def register_custom_ops_library(self, path):
        raise _fault(1, "Failed to load library " + path + " with error: it cannot be loaded into the lab")
class RunOptions(_Options):
    _known = {"log_severity_level": -1, "log_verbosity_level": 0, "logid": "", "only_execute_path_to_fetches": False, "terminate": False, "training_mode": False}
    def add_run_config_entry(self, key, value):
        pass
class NodeArg:
    def __init__(self, name, type, shape):
        self.name, self.type, self.shape = name, type, shape
    def __str__(self):
        return "NodeArg(name=%r, type=%r, shape=%r)" % (self.name, self.type, self.shape)
class ModelMetadata:
    def __init__(self, a):
        self.version, self.producer_name, self.description, self.domain, self.graph_name, self.graph_description, self.custom_metadata_map = a[3:10]
class OrtValue:
    def __init__(self, a):
        self._a = _np.asarray(a)
    @staticmethod
    def ortvalue_from_numpy(a, device_type="cpu", device_id=0):
        return OrtValue(a)
    @staticmethod
    def ortvalue_from_shape_and_type(shape, element_type=_np.float32, device_type="cpu", device_id=0):
        return OrtValue(_np.zeros(shape, element_type))
    def numpy(self): return self._a
    def shape(self): return list(self._a.shape)
    def data_type(self): return "tensor(%s)" % {"float32": "float", "float64": "double"}.get(str(self._a.dtype), str(self._a.dtype))
    def element_type(self): return {"float32": 1, "uint8": 2, "int8": 3, "uint16": 4, "int16": 5, "int32": 6, "int64": 7, "bool": 9, "float16": 10, "float64": 11, "uint32": 12, "uint64": 13}.get(str(self._a.dtype), 0)
    def device_name(self): return "cpu"
    def has_value(self): return True
    def is_tensor(self): return True
class InferenceSession:
    def __init__(self, path_or_bytes, sess_options=None, providers=None, provider_options=None, **kwargs):
        if hasattr(path_or_bytes, "__fspath__"):
            path_or_bytes = path_or_bytes.__fspath__()
        if not isinstance(path_or_bytes, (str, bytes)):
            raise TypeError("Unable to load from type '%s'" % type(path_or_bytes))
        self._options = sess_options or SessionOptions()
        for p in providers or []:
            p = p[0] if isinstance(p, tuple) else p
            if p not in _all:
                _w.warn("Specified provider '%s' is not in available provider names.Available providers: '%s'" % (p, ", ".join(_all)))
        named = isinstance(path_or_bytes, str)
        n = _n.read(path_or_bytes)
        if not isinstance(n, tuple) and n.about()[0]:
            n = 7, "Protobuf parsing failed."
        if isinstance(n, tuple):
            code, text = n
            if code == 3:
                text = "Load model from %s failed:Load model %s failed. File doesn't exist" % (path_or_bytes, path_or_bytes)
            elif code == 7 and not named:
                text = "Failed to load model because protobuf parsing failed."
            elif named and code != 9:
                text = "Load model from %s failed:%s" % (path_or_bytes, text)
            raise _fault(code, text)
        self._n = n
        self._in, self._out, self._spare = [[NodeArg(*p) for p in n.ports(k)] for k in range(3)]
        self._about = ModelMetadata(n.about())
        self._cores = min(4, self._options.intra_op_num_threads or 4)
    def get_inputs(self): return self._in
    def get_outputs(self): return self._out
    def get_overridable_initializers(self): return self._spare
    def get_modelmeta(self): return self._about
    def get_providers(self): return ["CPUExecutionProvider"]
    def get_provider_options(self): return {"CPUExecutionProvider": {}}
    def get_session_options(self): return self._options
    def set_providers(self, providers=None, provider_options=None): pass
    def enable_fallback(self): pass
    def disable_fallback(self): pass
    def run(self, output_names, input_feed, run_options=None):
        if not isinstance(input_feed, dict):
            raise AttributeError("'%s' object has no attribute 'keys'" % str(type(input_feed))[8:-2])
        if output_names is not None and not isinstance(output_names, (list, tuple)):
            raise TypeError("run(): the names of the outputs are a list, or None for all of them, not %r" % (output_names,))
        return self._n.run(output_names, input_feed, self._cores)
    def run_with_ort_values(self, output_names, input_dict_ort_values, run_options=None):
        return [OrtValue(a) for a in self.run(output_names, {k: v.numpy() for k, v in input_dict_ort_values.items()})]
def get_available_providers(): return list(_all)
def get_all_providers(): return list(_all)
def get_device(): return "CPU"
def get_version_string(): return __version__
def get_build_info(): return "ORT Build Info: git-branch=rel-1.23.2, build type=Release (the lab's own)"
def set_default_logger_severity(level): pass
def set_default_logger_verbosity(level): pass
def set_seed(seed): pass
def disable_telemetry_events(): pass
def enable_telemetry_events(): pass
)py", nullptr},
    // TensorFlow Lite. The words of its errors are its own.
    {"_lite", kPi, R"py(
import _networks as _n, numpy as _np
class OpResolverType:
    AUTO, BUILTIN, BUILTIN_REF, BUILTIN_WITHOUT_DEFAULT_DELEGATES = 0, 1, 2, 3
def load_delegate(library, options=None):
    raise ValueError("Failed to load delegate from " + str(library))
class SignatureRunner:
    def __init__(self, interpreter, signature_key):
        self._i = interpreter
        if signature_key not in interpreter._signatures:
            raise ValueError("Invalid signature_key provided: '%s'." % signature_key)
        self._inputs, self._outputs = interpreter._signatures[signature_key]
    def __call__(self, **kwargs):
        if len(kwargs) != len(self._inputs):
            raise ValueError("Invalid number of inputs provided for running a SignatureDef, expected %s vs provided %s" % (len(self._inputs), len(kwargs)))
        for name in kwargs:
            if name not in self._inputs:
                raise ValueError("Invalid Input name (%s) for SignatureDef" % name)
            self._i.resize_tensor_input(self._inputs[name], _np.shape(kwargs[name]))
        self._i.allocate_tensors()
        for name in kwargs:
            self._i.set_tensor(self._inputs[name], kwargs[name])
        self._i.invoke()
        return {name: self._i.get_tensor(self._outputs[name]) for name in self._outputs}
    def _details(self, of):
        all = self._i.get_tensor_details()
        return {name: all[of[name]] for name in of}
    def get_input_details(self): return self._details(self._inputs)
    def get_output_details(self): return self._details(self._outputs)
class Interpreter:
    _block = False
    def __init__(self, model_path=None, model_content=None, experimental_delegates=None, num_threads=None, experimental_op_resolver_type=OpResolverType.AUTO, experimental_preserve_all_tensors=False,
                 experimental_disable_delegate_clustering=False, experimental_default_delegate_latest_features=False, **more):
        if num_threads is not None:
            if not isinstance(num_threads, int):
                raise ValueError("type of num_threads should be int")
            if num_threads < 1:
                raise ValueError("num_threads should >= 1")
        if hasattr(model_path, "__fspath__"):
            model_path = model_path.__fspath__()
        if model_path and not model_content:
            source = model_path
        elif model_content and not model_path:
            source = bytes(model_content)
        elif not model_path and not model_content:
            raise ValueError("`model_path` or `model_content` must be specified.")
        else:
            raise ValueError("Can't both provide `model_path` and `model_content`")
        n = _n.read(source)
        if not isinstance(n, tuple) and not n.about()[0]:
            n = 7, ""
        if isinstance(n, tuple):
            code, text = n
            if code == 3:
                raise ValueError("Could not open '%s'." % model_path)
            if code == 9:
                raise ValueError("Didn't find op for builtin opcode '%s'. An older version of this builtin might be supported. Are you using an old TFLite binary with a newer model?\nRegistration failed.\n(The lab does not know this layer.)" % text)
            if model_path:
                with open(model_path, "rb") as f:
                    source = f.read(8)
            if source[4:8] != b"TFL3":
                raise ValueError("The model is not a valid Flatbuffer buffer" if len(source) < 8 else "Model provided has model identifier '%s', should be 'TFL3'\n" % source[4:8].decode("latin-1"))
            raise ValueError(text)
        self._n = n
        self._cores = num_threads or 1
        if experimental_preserve_all_tensors:
            n.keeps(True)
        self._signatures = {key: (dict(ins), dict(outs)) for key, ins, outs in n.signatures()}
    def _tell(self, all):
        r = []
        for name, index, shape, signature, kind, scales, zeros, axis in all:
            q = {"scales": scales, "zero_points": zeros, "quantized_dimension": axis}
            if self._block:
                q["block_size"] = 0
            r.append({"name": name, "index": index, "shape": _np.array(shape, dtype=_np.int32), "shape_signature": _np.array(signature, dtype=_np.int32), "dtype": getattr(_np, kind),
                      "quantization": (float(scales[0]), int(zeros[0])) if len(scales) == 1 else (0.0, 0), "quantization_parameters": q, "sparsity_parameters": {}})
        return r
    def allocate_tensors(self): self._n.allocate()
    def get_input_details(self): return self._tell(self._n.details(0))
    def get_output_details(self): return self._tell(self._n.details(1))
    def get_tensor_details(self, subgraph_index=0): return self._tell(self._n.details(2))
    def set_tensor(self, tensor_index, value): self._n.put(tensor_index, value)
    def get_tensor(self, tensor_index, subgraph_index=0): return self._n.take(tensor_index)
    def tensor(self, tensor_index): return lambda: self._n.look(tensor_index)
    def invoke(self): self._n.invoke(self._cores)
    def reset_all_variables(self): self._n.reset()
    def num_subgraphs(self): return 1
    def resize_tensor_input(self, input_index, tensor_size, strict=False): self._n.resize(input_index, tuple(int(k) for k in tensor_size), strict)
    def get_signature_list(self): return {key: {"inputs": list(s[0]), "outputs": list(s[1])} for key, s in self._signatures.items()}
    def get_signature_runner(self, signature_key=None):
        if signature_key is None:
            if len(self._signatures) != 1:
                raise ValueError("SignatureDef signature_key is None and model has %d Signatures. None is only allowed when the model has 1 SignatureDef" % len(self._signatures))
            signature_key = list(self._signatures)[0]
        return SignatureRunner(self, signature_key)
)py", nullptr},
    {"tflite_runtime", kPi, "__version__ = \"2.14.0\"\n", nullptr},
    {"tflite_runtime.interpreter", kPi, "from _lite import Interpreter, SignatureRunner, OpResolverType, load_delegate\n", nullptr},
    {"ai_edge_litert", kPi, "__version__ = \"2.0.3\"\n", nullptr},
    {"ai_edge_litert.interpreter", kPi, R"py(
from _lite import Interpreter as _I, SignatureRunner, OpResolverType, load_delegate
class Interpreter(_I):
    _block = True
)py", nullptr},
    // For MicroPython on an ESP32 or a Pico: https://github.com/mocleiri/tensorflow-micropython-examples
    {"microlite", kMicro, R"py(
import _networks as _n
class interpreter:
    def __init__(self, model, size, input_callback, output_callback):
        for f, what in ((input_callback, "Input"), (output_callback, "Output")):
            if f is not None and not callable(f):
                raise ValueError("Invalid %s Callback Handler" % what)
        n = _n.read(bytes(model))
        if isinstance(n, tuple) and n[0] in (1, 9):
            raise ValueError("Didn't find op for builtin opcode '%s': the lab does not know this layer" % n[1] if n[0] == 9 else n[1])
        if isinstance(n, tuple) or not n.about()[0]:
            raise ValueError("Model provided is schema version 0 not equal to supported version 3.")
        needs = n.reserve(size)
        if needs:
            raise ValueError("AllocateTensors() failed: the tensor arena has %d bytes, and this network needs about %d" % (size, needs))
        n.allocate()
        self._n, self._in, self._out = n, input_callback, output_callback
    def invoke(self):
        if self._in is not None:
            self._in(self)
        self._n.invoke()
        if self._out is not None:
            self._out(self)
        return 0
    def getInputTensor(self, index):
        return self._n.slot(0, index)
    def getOutputTensor(self, index):
        return self._n.slot(1, index)
)py", nullptr},
    // For sketches on an ESP32 or a Pico: TensorFlow Lite Micro, as its own examples use it, and two libraries that make it simpler.
    {"_tflm", Book::Sketch, R"py(
import _networks as _n
def MicroPrintf(s): print(s)
def InitializeTarget(): pass
class ErrorReporter:
    def Report(self, s):
        print(s)
        return 0
class MicroErrorReporter(ErrorReporter): pass
_reporter = MicroErrorReporter()
def GetMicroErrorReporter(): return _reporter
class Model:
    def __init__(self, data):
        self._n = _n.read(bytes([k & 255 for k in data]))
        self._fine = not isinstance(self._n, tuple) and self._n.about()[0] or isinstance(self._n, tuple) and self._n[0] == 9
    def version(self): return 3 if self._fine else 0
def GetModel(data): return Model(data)
class MicroOpResolver:
    def has(self, op): return True
class AllOpsResolver(MicroOpResolver):
    def __init__(self, reporter=None): pass
class MicroMutableOpResolver(MicroOpResolver):
    def __init__(self, ops, reporter=None): self._most, self._all = ops, []
    def has(self, op): return op in self._all
    def _add(self, op):
        if op in self._all:
            print("Calling AddBuiltin with the same op more than once is not supported (Op: %s)." % op)
            return 1
        if len(self._all) >= self._most:
            print("Couldn't register builtin op %s, resolver size is too small (%d)." % (op, self._most))
            return 1
        self._all.append(op)
        return 0
def _adds(op): return lambda self: self._add(op)
_ops = """
Abs ABS Add ADD AddN ADD_N ArgMax ARG_MAX ArgMin ARG_MIN AssignVariable ASSIGN_VARIABLE AveragePool2D AVERAGE_POOL_2D BatchMatMul BATCH_MATMUL BatchToSpaceNd
BATCH_TO_SPACE_ND BroadcastArgs BROADCAST_ARGS BroadcastTo BROADCAST_TO CallOnce CALL_ONCE Cast CAST Ceil CEIL Concatenation CONCATENATION Conv2D CONV_2D Cos COS CumSum
CUMSUM DepthToSpace DEPTH_TO_SPACE DepthwiseConv2D DEPTHWISE_CONV_2D Dequantize DEQUANTIZE DetectionPostprocess TFLite_Detection_PostProcess Div DIV Elu ELU
EmbeddingLookup EMBEDDING_LOOKUP Equal EQUAL Exp EXP ExpandDims EXPAND_DIMS Fill FILL Floor FLOOR FloorDiv FLOOR_DIV FloorMod FLOOR_MOD FullyConnected FULLY_CONNECTED
Gather GATHER GatherNd GATHER_ND Greater GREATER GreaterEqual GREATER_EQUAL HardSwish HARD_SWISH If IF L2Normalization L2_NORMALIZATION L2Pool2D L2_POOL_2D LeakyRelu
LEAKY_RELU Less LESS LessEqual LESS_EQUAL Log LOG LogicalAnd LOGICAL_AND LogicalNot LOGICAL_NOT LogicalOr LOGICAL_OR Logistic LOGISTIC LogSoftmax LOG_SOFTMAX Maximum
MAXIMUM MaxPool2D MAX_POOL_2D Mean MEAN Minimum MINIMUM MirrorPad MIRROR_PAD Mul MUL Neg NEG NotEqual NOT_EQUAL Pack PACK Pad PAD PadV2 PADV2 Prelu PRELU Quantize
QUANTIZE ReadVariable READ_VARIABLE ReduceAll REDUCE_ALL ReduceMax REDUCE_MAX ReduceMin REDUCE_MIN Relu RELU Relu6 RELU6 Reshape RESHAPE ResizeBilinear RESIZE_BILINEAR
ResizeNearestNeighbor RESIZE_NEAREST_NEIGHBOR ReverseV2 REVERSE_V2 Round ROUND Rsqrt RSQRT SelectV2 SELECT_V2 Shape SHAPE Sin SIN Slice SLICE Softmax SOFTMAX
SpaceToBatchNd SPACE_TO_BATCH_ND SpaceToDepth SPACE_TO_DEPTH Split SPLIT SplitV SPLIT_V Sqrt SQRT Square SQUARE SquaredDifference SQUARED_DIFFERENCE Squeeze SQUEEZE
StridedSlice STRIDED_SLICE Sub SUB Sum SUM Svdf SVDF Tanh TANH Transpose TRANSPOSE TransposeConv TRANSPOSE_CONV UnidirectionalSequenceLSTM UNIDIRECTIONAL_SEQUENCE_LSTM
Unpack UNPACK VarHandle VAR_HANDLE While WHILE ZerosLike ZEROS_LIKE
""".split()
for _k in range(0, len(_ops), 2):
    setattr(MicroMutableOpResolver, "Add" + _ops[_k], _adds(_ops[_k + 1]))
class TfLiteIntArray:
    def __init__(self, all): self.size, self.data = len(all), list(all)
class TfLiteQuantizationParams:
    def __init__(self, scale, zero): self.scale, self.zero_point = scale, zero
_kinds = {"float32": (1, 4, "f"), "int32": (2, 4, "i32"), "uint8": (3, 1, "uint8"), "int64": (4, 8, "i64"), "bool": (6, 1, "b"), "int16": (7, 2, "i16"), "int8": (9, 1, "int8")}
_names = {0: "NOTYPE", 1: "FLOAT32", 2: "INT32", 3: "UINT8", 4: "INT64", 5: "STRING", 6: "BOOL", 7: "INT16", 9: "INT8", 10: "FLOAT16", 11: "FLOAT64"}
def TfLiteTypeGetName(type): return _names.get(type, "Unknown type")
class TfLitePtrUnion:
    def __init__(self, word, all):
        self._word = word
        for k in ("int8", "uint8") if word in ("int8", "uint8") else (word,):  # (the same bytes)
            setattr(self, k, all)
    def __getattr__(self, name):
        raise TypeError("the numbers of this tensor are in data.%s, not in data.%s (a real board would misread its bytes)" % (self._word, name))
class TfLiteTensor:
    def __init__(self, slot):
        self._slot = slot
        self.name, kind, shape, scale, zero = slot.about()
        self.type, size, word = _kinds[kind]
        n = 1
        for k in shape:
            n *= k
        self.dims, self.params, self.bytes, self._all = TfLiteIntArray(shape), TfLiteQuantizationParams(scale, zero), n * size, [0.0 if word == "f" else 0] * n
        self.data = TfLitePtrUnion(word, self._all)
class MicroInterpreter:
    def __init__(self, model, resolver, arena, size, reporter=None, *more):
        if len(arena) < size:
            raise IndexError("the arena has %d bytes, and the interpreter is told %d (a real one would overwrite other memory)" % (len(arena), size))
        self._model, self._resolver, self._size, self._in, self._out = model, resolver, size, None, None
    def AllocateTensors(self):
        if self._in is not None:
            return 0
        n = self._model._n
        if isinstance(n, tuple):
            print("Failed to get registration from op code %s (the lab does not know this layer)" % n[1] if n[0] == 9 else "Failed starting model allocation.")
            return 1
        for op in n.layers():
            if not self._resolver.has(op):
                print("Failed to get registration from op code " + op)
                return 1
        needs = n.reserve(self._size)
        if needs:
            print("Failed to resize buffer. Requested: %d, available %d, missing: %d" % (needs, self._size, needs - self._size))
            return 1
        n.allocate()
        self._in, self._out = [TfLiteTensor(n.slot(0, k)) for k in range(len(n.ports(0)))], [TfLiteTensor(n.slot(1, k)) for k in range(len(n.ports(1)))]
        return 0
    def Invoke(self):
        if self.AllocateTensors():
            return 1
        for t in self._in:
            t._slot.fill(t._all)
        self._model._n.invoke()
        for t in self._out:
            t._slot.pour(t._all)
        return 0
    def _one(self, all, k, what):
        if all is None:
            raise RuntimeError("the tensors are there only after AllocateTensors() (a real board would crash)")
        if 0 <= k < len(all):
            return all[k]
        print("%s index %d out of range (length is %d)" % (what, k, len(all)))
    def input(self, k): return self._one(self._in, k, "Input")
    def output(self, k): return self._one(self._out, k, "Output")
    def input_tensor(self, k): return self.input(k)
    def output_tensor(self, k): return self.output(k)
    def _typed(self, t, word): return t._all if t and t.data._word == word else None
    def typed_input_tensor_float(self, k): return self._typed(self.input(k), "f")
    def typed_input_tensor_int8_t(self, k): return self._typed(self.input(k), "int8")
    def typed_input_tensor_uint8_t(self, k): return self._typed(self.input(k), "uint8")
    def typed_output_tensor_float(self, k): return self._typed(self.output(k), "f")
    def typed_output_tensor_int8_t(self, k): return self._typed(self.output(k), "int8")
    def typed_output_tensor_uint8_t(self, k): return self._typed(self.output(k), "uint8")
    def inputs_size(self): return len(self._model._n.ports(0))
    def outputs_size(self): return len(self._model._n.ports(1))
    def initialization_status(self): return 0
    def arena_used_bytes(self): return self._model._n.about()[12]
    def Reset(self):
        self._model._n.reset()
        return 0
    def ResetVariableTensors(self): return self.Reset()
)py", nullptr},
    {"TensorFlowLite.h", Book::Sketch, R"py(
from _tflm import (MicroPrintf, InitializeTarget, ErrorReporter, MicroErrorReporter, GetMicroErrorReporter, Model, GetModel, MicroOpResolver, AllOpsResolver, MicroMutableOpResolver, TfLiteIntArray, TfLiteQuantizationParams,
                   TfLiteTypeGetName, TfLitePtrUnion, TfLiteTensor, MicroInterpreter)
)py", R"h(
#include <Print.h>
#define TFLITE_SCHEMA_VERSION 3
#define TF_LITE_REPORT_ERROR(reporter, ...) (reporter)->Report(__VA_ARGS__)
enum TfLiteStatus { kTfLiteOk = 0, kTfLiteError = 1, kTfLiteDelegateError = 2, kTfLiteApplicationError = 3 };
enum TfLiteType { kTfLiteNoType = 0, kTfLiteFloat32 = 1, kTfLiteInt32 = 2, kTfLiteUInt8 = 3, kTfLiteInt64 = 4, kTfLiteString = 5, kTfLiteBool = 6, kTfLiteInt16 = 7, kTfLiteComplex64 = 8, kTfLiteInt8 = 9, kTfLiteFloat16 = 10, kTfLiteFloat64 = 11 };
const char* TfLiteTypeGetName(TfLiteType type);
void MicroPrintf(...);
class TfLiteIntArray { public: int size; int* data; };
class TfLiteQuantizationParams { public: float scale; int32_t zero_point; };
class TfLitePtrUnion { public: float* f; int8_t* int8; uint8_t* uint8; int16_t* i16; int32_t* i32; int64_t* i64; bool* b; char* raw; };
class TfLiteTensor { public: TfLiteType type; TfLitePtrUnion data; TfLiteIntArray* dims; TfLiteQuantizationParams params; size_t bytes; const char* name; };
namespace tflite {
void InitializeTarget();
class ErrorReporter { public: int Report(...); };
class MicroErrorReporter : public ErrorReporter { public: MicroErrorReporter(); };
ErrorReporter* GetMicroErrorReporter();
class Model { public: uint32_t version(); };
const Model* GetModel(const uint8_t* data);
class MicroOpResolver { public: bool has(const char* name); };
class AllOpsResolver : public MicroOpResolver { public: AllOpsResolver(ErrorReporter* reporter = nullptr); };
template <int ops> class MicroMutableOpResolver : public MicroOpResolver {
public:
  MicroMutableOpResolver(int ops, ErrorReporter* reporter = nullptr);
  TfLiteStatus AddAbs(); TfLiteStatus AddAdd(); TfLiteStatus AddAddN(); TfLiteStatus AddArgMax(); TfLiteStatus AddArgMin(); TfLiteStatus AddAssignVariable();
  TfLiteStatus AddAveragePool2D(); TfLiteStatus AddBatchMatMul(); TfLiteStatus AddBatchToSpaceNd(); TfLiteStatus AddBroadcastArgs(); TfLiteStatus AddBroadcastTo();
  TfLiteStatus AddCallOnce(); TfLiteStatus AddCast(); TfLiteStatus AddCeil(); TfLiteStatus AddConcatenation(); TfLiteStatus AddConv2D(); TfLiteStatus AddCos();
  TfLiteStatus AddCumSum(); TfLiteStatus AddDepthToSpace(); TfLiteStatus AddDepthwiseConv2D(); TfLiteStatus AddDequantize(); TfLiteStatus AddDetectionPostprocess();
  TfLiteStatus AddDiv(); TfLiteStatus AddElu(); TfLiteStatus AddEmbeddingLookup(); TfLiteStatus AddEqual(); TfLiteStatus AddExp(); TfLiteStatus AddExpandDims();
  TfLiteStatus AddFill(); TfLiteStatus AddFloor(); TfLiteStatus AddFloorDiv(); TfLiteStatus AddFloorMod(); TfLiteStatus AddFullyConnected(); TfLiteStatus AddGather();
  TfLiteStatus AddGatherNd(); TfLiteStatus AddGreater(); TfLiteStatus AddGreaterEqual(); TfLiteStatus AddHardSwish(); TfLiteStatus AddIf();
  TfLiteStatus AddL2Normalization(); TfLiteStatus AddL2Pool2D(); TfLiteStatus AddLeakyRelu(); TfLiteStatus AddLess(); TfLiteStatus AddLessEqual(); TfLiteStatus AddLog();
  TfLiteStatus AddLogicalAnd(); TfLiteStatus AddLogicalNot(); TfLiteStatus AddLogicalOr(); TfLiteStatus AddLogistic(); TfLiteStatus AddLogSoftmax();
  TfLiteStatus AddMaximum(); TfLiteStatus AddMaxPool2D(); TfLiteStatus AddMean(); TfLiteStatus AddMinimum(); TfLiteStatus AddMirrorPad(); TfLiteStatus AddMul();
  TfLiteStatus AddNeg(); TfLiteStatus AddNotEqual(); TfLiteStatus AddPack(); TfLiteStatus AddPad(); TfLiteStatus AddPadV2(); TfLiteStatus AddPrelu();
  TfLiteStatus AddQuantize(); TfLiteStatus AddReadVariable(); TfLiteStatus AddReduceAll(); TfLiteStatus AddReduceMax(); TfLiteStatus AddReduceMin();
  TfLiteStatus AddRelu(); TfLiteStatus AddRelu6(); TfLiteStatus AddReshape(); TfLiteStatus AddResizeBilinear(); TfLiteStatus AddResizeNearestNeighbor();
  TfLiteStatus AddReverseV2(); TfLiteStatus AddRound(); TfLiteStatus AddRsqrt(); TfLiteStatus AddSelectV2(); TfLiteStatus AddShape(); TfLiteStatus AddSin();
  TfLiteStatus AddSlice(); TfLiteStatus AddSoftmax(); TfLiteStatus AddSpaceToBatchNd(); TfLiteStatus AddSpaceToDepth(); TfLiteStatus AddSplit();
  TfLiteStatus AddSplitV(); TfLiteStatus AddSqrt(); TfLiteStatus AddSquare(); TfLiteStatus AddSquaredDifference(); TfLiteStatus AddSqueeze();
  TfLiteStatus AddStridedSlice(); TfLiteStatus AddSub(); TfLiteStatus AddSum(); TfLiteStatus AddSvdf(); TfLiteStatus AddTanh(); TfLiteStatus AddTranspose();
  TfLiteStatus AddTransposeConv(); TfLiteStatus AddUnidirectionalSequenceLSTM(); TfLiteStatus AddUnpack(); TfLiteStatus AddVarHandle(); TfLiteStatus AddWhile();
  TfLiteStatus AddZerosLike();
};
class MicroInterpreter {
public:
  MicroInterpreter(const Model* model, const MicroOpResolver& resolver, uint8_t* arena, size_t size, ErrorReporter* reporter = nullptr);
  TfLiteStatus AllocateTensors();
  TfLiteStatus Invoke();
  TfLiteStatus Reset();
  TfLiteStatus ResetVariableTensors();
  TfLiteStatus initialization_status();
  TfLiteTensor* input(size_t index);
  TfLiteTensor* output(size_t index);
  TfLiteTensor* input_tensor(size_t index);
  TfLiteTensor* output_tensor(size_t index);
  float* typed_input_tensor_float(int index);
  int8_t* typed_input_tensor_int8_t(int index);
  uint8_t* typed_input_tensor_uint8_t(int index);
  float* typed_output_tensor_float(int index);
  int8_t* typed_output_tensor_int8_t(int index);
  uint8_t* typed_output_tensor_uint8_t(int index);
  size_t inputs_size();
  size_t outputs_size();
  size_t arena_used_bytes();
};
}
)h"},
    {"TensorFlowLite_ESP32.h", Book::Sketch, "", "#include <TensorFlowLite.h>\n"},
    {"Chirale_TensorFlowLite.h", Book::Sketch, "", "#include <TensorFlowLite.h>\n"},
    {"tflm_esp32.h", Book::Sketch, "", "#include <TensorFlowLite.h>\n"},
    {"tflm_cortexm.h", Book::Sketch, "", "#include <TensorFlowLite.h>\n"},
    {"ArduTFLite.h", Book::Sketch, R"py(
import _tflm as _t
_i = None
def modelInit(model, arena, size):
    global _i
    m = _t.GetModel(model)
    if m.version() != 3:
        print("Model schema version mismatch!")
        return False
    _i = _t.MicroInterpreter(m, _t.AllOpsResolver(), arena, size)
    return _i.AllocateTensors() == 0
def _at(t, k, what):
    if t is None or k < 0 or k >= t.bytes // 4:
        print(what + " tensor index out of range!")
        return None
    return t.data.f
def modelSetInput(x, k):
    all = _at(_i and _i.input(0), k, "Input")
    if all is None:
        return False
    all[k] = x
    return True
def modelRunInference(): return _i is not None and _i.Invoke() == 0
def modelGetOutput(k):
    all = _at(_i and _i.output(0), k, "Output")
    return -1.0 if all is None else all[k]
)py", R"h(
#include <TensorFlowLite.h>
bool modelInit(const uint8_t* model, uint8_t* arena, int size);
bool modelSetInput(float value, int index);
bool modelRunInference();
float modelGetOutput(int index);
)h"},
    {"EloquentTinyML.h", Book::Sketch, R"py(
import time, _tflm as _t
class Exception_:
    def __init__(self): self._s = ""
    def isOk(self): return self._s == ""
    def toString(self): return self._s or "No error"
class Benchmark:
    def __init__(self): self._us = 0
    def microseconds(self): return self._us
    def millis(self): return self._us // 1000
class Sequential:
    def __init__(self, ops, size):
        self.resolver, self.exception, self.benchmark = _t.MicroMutableOpResolver(ops), Exception_(), Benchmark()
        self.classification, self._size, self._i = 0, size, None
    def setNumInputs(self, n): pass
    def setNumOutputs(self, n): pass
    def _says(self, s):
        self.exception._s = s
        return self.exception
    def begin(self, data):
        m = _t.GetModel(data)
        if m.version() != 3:
            return self._says("Model version mismatch")
        i = _t.MicroInterpreter(m, self.resolver, [0] * self._size, self._size)
        if i.AllocateTensors():
            return self._says("AllocateTensors() failed")
        self._i = i
        return self._says("")
    def predict(self, x):
        if self._i is None:
            return self._says("begin() has not been called, or it failed")
        t, since = self._i.input(0), time.ticks_us()
        all, p = t._all, t.params
        if len(x) < len(all):
            raise IndexError("the network takes %d numbers, and the array has %d" % (len(all), len(x)))
        for k in range(len(all)):
            all[k] = x[k] if t.type == 1 or p.scale == 0 else max(-128 if t.type == 9 else 0, min(127 if t.type == 9 else 255, round(x[k] / p.scale) + p.zero_point))
        if self._i.Invoke():
            return self._says("Invoke() failed")
        self.benchmark._us = time.ticks_us() - since
        r = self._i.output(0)
        self.classification = r._all.index(max(r._all)) if len(r._all) > 1 else int(self.output(0) > 0.5)
        return self._says("")
    def output(self, k=0):
        r = self._i.output(0)
        return float(r._all[k]) if r.type == 1 or r.params.scale == 0 else (r._all[k] - r.params.zero_point) * r.params.scale
class TfLite:
    def __init__(self, ins, outs, size):
        self._s, self._outs = Sequential(1, size), outs
        self._s.resolver = _t.AllOpsResolver()
    def begin(self, data): return self._s.begin(data).isOk()
    def initialized(self): return self._s._i is not None
    def predict(self, x, y=None):
        fine = self._s.predict(x).isOk()
        for k in range(self._outs if y is not None and fine else 0):
            y[k] = self._s.output(k)
        return self._s.output(0) if fine else 0.0
    def predictClass(self, x):
        self._s.predict(x)
        return self._s.classification
    def probaToClass(self, y): return y.index(max(y))
    def getErrorMessage(self): return self._s.exception.toString()
    def errorMessage(self): return self._s.exception.toString()
)py", R"h(
#include <TensorFlowLite.h>
#define TF_NUM_OPS 16
namespace Eloquent {
class Exception_ { public: bool isOk(); const char* toString(); };
class Benchmark { public: uint32_t microseconds(); uint32_t millis(); };
namespace TF {
template <int ops, int arena> class Sequential {
public:
  Sequential(int ops, int arena);
  tflite::MicroMutableOpResolver resolver;
  Exception_ exception;
  Benchmark benchmark;
  uint8_t classification;
  void setNumInputs(uint16_t n);
  void setNumOutputs(uint16_t n);
  Exception_& begin(const uint8_t* model);
  Exception_& predict(float* x);
  float output(uint16_t index = 0);
};
}
namespace TinyML {
template <int inputs, int outputs, int arena> class TfLite {
public:
  TfLite(int inputs, int outputs, int arena);
  bool begin(const uint8_t* model);
  bool initialized();
  float predict(float* x);
  float predict(float* x, float* y);
  uint8_t predictClass(float* x);
  uint8_t probaToClass(float* y);
  const char* getErrorMessage();
  const char* errorMessage();
};
}
}
)h"},
    {"eloquent_tinyml.h", Book::Sketch, "", "#include <EloquentTinyML.h>\n"}};

}  // namespace

const std::vector<Book>& networkBooks() { return kBooks; }

}  // namespace ckt
