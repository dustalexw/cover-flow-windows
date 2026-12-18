# Builds half.onnx, a stand-in MDX "vocal" model for tests: it returns half of the
# spectrum it is given, so the vocal and instrumental stems each come out as half of
# the mix (above the three bins UVR zeroes). Run: python3 make_half_model.py
import onnx
from onnx import TensorProto, helper

x = helper.make_tensor_value_info("input", TensorProto.FLOAT, ["batch_size", 4, 1024, 16])
y = helper.make_tensor_value_info("output", TensorProto.FLOAT, ["batch_size", 4, 1024, 16])
half = helper.make_tensor("half", TensorProto.FLOAT, [], [0.5])
graph = helper.make_graph([helper.make_node("Mul", ["input", "half"], ["output"])], "half", [x], [y], [half])
model = helper.make_model(graph, opset_imports=[helper.make_opsetid("", 13)], producer_name="cover-flow-tests")
model.ir_version = 8
onnx.checker.check_model(model)
onnx.save(model, "half.onnx")
