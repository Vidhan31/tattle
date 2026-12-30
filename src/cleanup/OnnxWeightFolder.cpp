#include "OnnxWeightFolder.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <span>
#include <unordered_map>
#include <unordered_set>

namespace tattle::cleanup {

namespace {

constexpr std::size_t kMaxTensorElements = 64ULL * 1024ULL * 1024ULL;
constexpr std::uint32_t kWireVarint = 0;
constexpr std::uint32_t kWire64 = 1;
constexpr std::uint32_t kWireLen = 2;
constexpr std::uint32_t kWire32 = 5;

constexpr std::int32_t kDtFloat = 1;
constexpr std::int32_t kDtUint8 = 2;
constexpr std::int32_t kDtInt8 = 3;

struct RawField {
    std::uint32_t fieldNumber = 0;
    std::uint32_t wireType = 0;
    std::uint64_t varint = 0;
    std::span<const std::uint8_t> bytes;
    std::span<const std::uint8_t> rawSpan;
};

bool readVarint(std::span<const std::uint8_t> buf, std::size_t& pos, std::uint64_t& out) noexcept {
    std::uint64_t value = 0;
    for (unsigned shift = 0; shift < 70; shift += 7) {
        if (pos >= buf.size()) {
            return false;
        }
        const std::uint8_t b = buf[pos++];
        if (shift == 63 && b > 1) {
            return false;
        }
        value |= static_cast<std::uint64_t>(b & 0x7FU) << shift;
        if (b < 0x80U) {
            out = value;
            return true;
        }
    }
    return false;
}

bool parseFields(std::span<const std::uint8_t> buf, std::vector<RawField>& out, std::string& error) {
    out.clear();
    std::size_t pos = 0;
    while (pos < buf.size()) {
        const std::size_t fieldStart = pos;
        std::uint64_t tag = 0;
        if (!readVarint(buf, pos, tag) || tag == 0) {
            error = "invalid protobuf tag varint";
            return false;
        }
        const std::uint64_t fieldNum = tag >> 3;
        if (fieldNum == 0 || fieldNum > std::numeric_limits<std::uint32_t>::max()) {
            error = "protobuf field number out of range";
            return false;
        }
        RawField f;
        f.fieldNumber = static_cast<std::uint32_t>(fieldNum);
        f.wireType = static_cast<std::uint32_t>(tag & 0x07U);
        switch (f.wireType) {
            case kWireVarint:
                if (!readVarint(buf, pos, f.varint)) {
                    error = "truncated protobuf varint";
                    return false;
                }
                break;
            case kWire64:
                if (buf.size() - pos < 8) {
                    error = "truncated protobuf fixed64";
                    return false;
                }
                f.bytes = buf.subspan(pos, 8);
                pos += 8;
                break;
            case kWireLen: {
                std::uint64_t len = 0;
                if (!readVarint(buf, pos, len) || len > buf.size() - pos) {
                    error = "truncated or oversized protobuf length-delimited field";
                    return false;
                }
                f.bytes = buf.subspan(pos, static_cast<std::size_t>(len));
                pos += static_cast<std::size_t>(len);
                break;
            }
            case kWire32:
                if (buf.size() - pos < 4) {
                    error = "truncated protobuf fixed32";
                    return false;
                }
                f.bytes = buf.subspan(pos, 4);
                pos += 4;
                break;
            default:
                error = "unsupported protobuf wire type";
                return false;
        }
        f.rawSpan = buf.subspan(fieldStart, pos - fieldStart);
        out.push_back(f);
    }
    return true;
}

void writeVarint(std::uint64_t value, std::vector<std::uint8_t>& out) {
    while (value >= 0x80U) {
        out.push_back(static_cast<std::uint8_t>((value & 0x7FU) | 0x80U));
        value >>= 7;
    }
    out.push_back(static_cast<std::uint8_t>(value));
}

void writeTag(std::uint32_t fieldNum, std::uint32_t wireType, std::vector<std::uint8_t>& out) {
    writeVarint((static_cast<std::uint64_t>(fieldNum) << 3) | wireType, out);
}

void writeBytesField(std::uint32_t fieldNum, std::span<const std::uint8_t> data, std::vector<std::uint8_t>& out) {
    writeTag(fieldNum, kWireLen, out);
    writeVarint(data.size(), out);
    out.insert(out.end(), data.begin(), data.end());
}

void writeStringField(std::uint32_t fieldNum, std::string_view str, std::vector<std::uint8_t>& out) {
    writeBytesField(fieldNum,
                    std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(str.data()), str.size()), out);
}

std::string asString(std::span<const std::uint8_t> bytes) {
    return std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size());
}

struct NodeInfo {
    std::vector<std::string> inputs;
    std::vector<std::string> outputs;
    std::string name;
    std::string opType;
    std::span<const std::uint8_t> raw;
};

struct TensorInfo {
    std::vector<std::int64_t> dims;
    std::int32_t dataType = 0;
    std::string name;
    std::span<const std::uint8_t> rawData;
    std::vector<float> floatData;
    std::vector<std::int32_t> int32Data;
    std::span<const std::uint8_t> raw;
};

bool parseValueInfoName(std::span<const std::uint8_t> buf, std::string& outName, std::string& error) {
    std::vector<RawField> fields;
    if (!parseFields(buf, fields, error)) {
        return false;
    }
    for (const auto& f : fields) {
        if (f.fieldNumber == 1 && f.wireType == kWireLen) {
            outName = asString(f.bytes);
            return true;
        }
    }
    outName.clear();
    return true;
}

bool parseNode(std::span<const std::uint8_t> buf, NodeInfo& out, std::string& error) {
    std::vector<RawField> fields;
    if (!parseFields(buf, fields, error)) {
        return false;
    }
    out.raw = buf;
    for (const auto& f : fields) {
        if (f.wireType != kWireLen) {
            continue;
        }
        switch (f.fieldNumber) {
            case 1:
                out.inputs.push_back(asString(f.bytes));
                break;
            case 2:
                out.outputs.push_back(asString(f.bytes));
                break;
            case 3:
                out.name = asString(f.bytes);
                break;
            case 4:
                out.opType = asString(f.bytes);
                break;
            default:
                break;
        }
    }
    return true;
}

bool parseTensor(std::span<const std::uint8_t> buf, TensorInfo& out, std::string& error) {
    std::vector<RawField> fields;
    if (!parseFields(buf, fields, error)) {
        return false;
    }
    out.raw = buf;
    for (const auto& f : fields) {
        switch (f.fieldNumber) {
            case 1: // dims (repeated int64, packed or unpacked)
                if (f.wireType == kWireVarint) {
                    out.dims.push_back(static_cast<std::int64_t>(f.varint));
                } else if (f.wireType == kWireLen) {
                    std::size_t p = 0;
                    while (p < f.bytes.size()) {
                        std::uint64_t v = 0;
                        if (!readVarint(f.bytes, p, v)) {
                            error = "invalid packed TensorProto.dims varint";
                            return false;
                        }
                        out.dims.push_back(static_cast<std::int64_t>(v));
                    }
                }
                break;
            case 2: // data_type
                if (f.wireType == kWireVarint) {
                    out.dataType = static_cast<std::int32_t>(f.varint);
                }
                break;
            case 4: // float_data (packed or unpacked)
                if (f.wireType == kWire32 && f.bytes.size() == 4) {
                    float val = 0.0F;
                    std::memcpy(&val, f.bytes.data(), 4);
                    out.floatData.push_back(val);
                } else if (f.wireType == kWireLen) {
                    if (f.bytes.size() % 4 != 0) {
                        error = "invalid packed TensorProto.float_data length";
                        return false;
                    }
                    for (std::size_t p = 0; p < f.bytes.size(); p += 4) {
                        float val = 0.0F;
                        std::memcpy(&val, f.bytes.data() + p, 4);
                        out.floatData.push_back(val);
                    }
                }
                break;
            case 5: // int32_data (packed or unpacked)
                if (f.wireType == kWireVarint) {
                    out.int32Data.push_back(static_cast<std::int32_t>(f.varint));
                } else if (f.wireType == kWireLen) {
                    std::size_t p = 0;
                    while (p < f.bytes.size()) {
                        std::uint64_t v = 0;
                        if (!readVarint(f.bytes, p, v)) {
                            error = "invalid packed TensorProto.int32_data varint";
                            return false;
                        }
                        out.int32Data.push_back(static_cast<std::int32_t>(v));
                    }
                }
                break;
            case 8: // name
                if (f.wireType == kWireLen) {
                    out.name = asString(f.bytes);
                }
                break;
            case 9: // raw_data
                if (f.wireType == kWireLen) {
                    out.rawData = f.bytes;
                }
                break;
            default:
                break;
        }
    }
    return true;
}

bool tensorToFloat(const TensorInfo& t, std::vector<float>& out) {
    out.clear();
    if (t.dataType == kDtFloat) {
        if (!t.floatData.empty()) {
            out = t.floatData;
            return true;
        }
        if (!t.rawData.empty() && t.rawData.size() % 4 == 0) {
            const std::size_t n = t.rawData.size() / 4;
            if (n > kMaxTensorElements) {
                return false;
            }
            out.resize(n);
            std::memcpy(out.data(), t.rawData.data(), t.rawData.size());
            return true;
        }
        return false;
    }
    if (t.dataType == kDtInt8) {
        if (!t.rawData.empty()) {
            if (t.rawData.size() > kMaxTensorElements) {
                return false;
            }
            out.reserve(t.rawData.size());
            for (std::uint8_t b : t.rawData) {
                out.push_back(static_cast<float>(static_cast<std::int8_t>(b)));
            }
            return true;
        }
        if (!t.int32Data.empty()) {
            out.reserve(t.int32Data.size());
            for (std::int32_t v : t.int32Data) {
                out.push_back(static_cast<float>(static_cast<std::int8_t>(v)));
            }
            return true;
        }
        return false;
    }
    if (t.dataType == kDtUint8) {
        if (!t.rawData.empty()) {
            if (t.rawData.size() > kMaxTensorElements) {
                return false;
            }
            out.reserve(t.rawData.size());
            for (std::uint8_t b : t.rawData) {
                out.push_back(static_cast<float>(b));
            }
            return true;
        }
        if (!t.int32Data.empty()) {
            out.reserve(t.int32Data.size());
            for (std::int32_t v : t.int32Data) {
                out.push_back(static_cast<float>(static_cast<std::uint8_t>(v)));
            }
            return true;
        }
        return false;
    }
    return false;
}

std::vector<std::uint8_t> serializeMatMulNode(const std::string& xF32, const std::string& wName,
                                              const std::vector<std::string>& outputs, const std::string& origName) {
    std::vector<std::uint8_t> buf;
    writeStringField(1, xF32, buf);
    writeStringField(1, wName, buf);
    for (const auto& o : outputs) {
        writeStringField(2, o, buf);
    }
    writeStringField(3, origName + "__f32", buf);
    writeStringField(4, "MatMul", buf);
    return buf;
}

std::vector<std::uint8_t> serializeFloatTensor(const std::string& name, const std::vector<std::int64_t>& dims,
                                               const std::vector<float>& values) {
    std::vector<std::uint8_t> buf;
    for (std::int64_t d : dims) {
        writeTag(1, kWireVarint, buf);
        writeVarint(static_cast<std::uint64_t>(d), buf);
    }
    writeTag(2, kWireVarint, buf);
    writeVarint(static_cast<std::uint64_t>(kDtFloat), buf);
    writeStringField(8, name, buf);
    const auto* rawPtr = reinterpret_cast<const std::uint8_t*>(values.data());
    writeBytesField(9, std::span<const std::uint8_t>(rawPtr, values.size() * sizeof(float)), buf);
    return buf;
}

struct QuantMatch {
    std::string xF32;
    std::string wQName;
    std::string wZpName;
    std::string wScaleName;
};

std::optional<QuantMatch> matchQuantMatmul(const std::vector<NodeInfo>& nodes,
                                           const std::unordered_map<std::string, std::size_t>& inits,
                                           const std::unordered_map<std::string, std::size_t>& producers,
                                           const std::string& castOut, const std::string& scalesOut) {
    auto castIt = producers.find(castOut);
    if (castIt == producers.end()) {
        return std::nullopt;
    }
    const NodeInfo& castNode = nodes[castIt->second];
    if (castNode.opType != "Cast" || castNode.inputs.size() != 1) {
        return std::nullopt;
    }
    auto mmiIt = producers.find(castNode.inputs[0]);
    if (mmiIt == producers.end()) {
        return std::nullopt;
    }
    const NodeInfo& mmi = nodes[mmiIt->second];
    if (mmi.opType != "MatMulInteger" || mmi.inputs.size() < 3) {
        return std::nullopt;
    }
    auto dqlIt = producers.find(mmi.inputs[0]);
    if (dqlIt == producers.end()) {
        return std::nullopt;
    }
    const NodeInfo& dql = nodes[dqlIt->second];
    if (dql.opType != "DynamicQuantizeLinear" || dql.inputs.size() != 1 || dql.outputs.size() != 3) {
        return std::nullopt;
    }
    if (mmi.inputs[0] != dql.outputs[0] || mmi.inputs[2] != dql.outputs[2]) {
        return std::nullopt;
    }
    auto mulIt = producers.find(scalesOut);
    if (mulIt == producers.end()) {
        return std::nullopt;
    }
    const NodeInfo& scalesMul = nodes[mulIt->second];
    if (scalesMul.opType != "Mul" || scalesMul.inputs.size() != 2) {
        return std::nullopt;
    }
    std::string wScaleName;
    if (scalesMul.inputs[0] == dql.outputs[1]) {
        wScaleName = scalesMul.inputs[1];
    } else if (scalesMul.inputs[1] == dql.outputs[1]) {
        wScaleName = scalesMul.inputs[0];
    } else {
        return std::nullopt;
    }
    const std::string& wQName = mmi.inputs[1];
    const std::string wZpName = (mmi.inputs.size() > 3) ? mmi.inputs[3] : std::string();
    if (!inits.contains(wQName) || !inits.contains(wScaleName)) {
        return std::nullopt;
    }
    if (!wZpName.empty() && !inits.contains(wZpName)) {
        return std::nullopt;
    }
    return QuantMatch {
        .xF32 = dql.inputs[0],
        .wQName = wQName,
        .wZpName = wZpName,
        .wScaleName = wScaleName,
    };
}

bool isScalarOrColBroadcast(const std::vector<std::int64_t>& dims, std::size_t elemCount, std::size_t cols) noexcept {
    if (elemCount == 1) {
        return true;
    }
    if (elemCount != cols) {
        return false;
    }
    if (dims.size() == 1 && static_cast<std::size_t>(dims[0]) == cols) {
        return true;
    }
    if (dims.size() == 2 && dims[0] == 1 && static_cast<std::size_t>(dims[1]) == cols) {
        return true;
    }
    return false;
}

bool hasSubgraphAttribute(const NodeInfo& node, std::string& error) {
    std::vector<RawField> fields;
    if (!parseFields(node.raw, fields, error)) {
        return true;
    }
    for (const auto& f : fields) {
        if (f.fieldNumber == 5 && f.wireType == kWireLen) { // NodeProto.attribute
            std::vector<RawField> attrFields;
            if (!parseFields(f.bytes, attrFields, error)) {
                return true;
            }
            for (const auto& af : attrFields) {
                // AttributeProto.g = 6 (GraphProto), AttributeProto.graphs = 11 (repeated GraphProto)
                if ((af.fieldNumber == 6 || af.fieldNumber == 11) && af.wireType == kWireLen) {
                    return true;
                }
            }
        }
    }
    return false;
}

bool dequantizeWeight(const TensorInfo& wQTensor, const TensorInfo* wZpTensor, const TensorInfo& wScaleTensor,
                      std::vector<float>& outValues) {
    if (wQTensor.dims.size() != 2 || wQTensor.dims[0] <= 0 || wQTensor.dims[1] <= 0) {
        return false;
    }
    const auto rows = static_cast<std::size_t>(wQTensor.dims[0]);
    const auto cols = static_cast<std::size_t>(wQTensor.dims[1]);
    if (rows > kMaxTensorElements / cols) {
        return false;
    }
    std::vector<float> wQ;
    std::vector<float> wScale;
    std::vector<float> wZp = {0.0F};
    if (!tensorToFloat(wQTensor, wQ) || !tensorToFloat(wScaleTensor, wScale)) {
        return false;
    }
    if (wZpTensor && !tensorToFloat(*wZpTensor, wZp)) {
        return false;
    }
    if (wQ.size() != rows * cols) {
        return false;
    }
    if (!isScalarOrColBroadcast(wScaleTensor.dims, wScale.size(), cols)) {
        return false;
    }
    if (wZpTensor && !isScalarOrColBroadcast(wZpTensor->dims, wZp.size(), cols)) {
        return false;
    }
    if (!wZpTensor && wZp.size() != 1) {
        return false;
    }
    outValues.resize(wQ.size());
    for (std::size_t i = 0; i < wQ.size(); ++i) {
        const std::size_t col = i % cols;
        const float zp = (wZp.size() == 1) ? wZp[0] : wZp[col];
        const float sc = (wScale.size() == 1) ? wScale[0] : wScale[col];
        const float val = (wQ[i] - zp) * sc;
        if (!std::isfinite(val)) {
            return false;
        }
        outValues[i] = val;
    }
    return true;
}

} // namespace

bool foldDynamicQuantizedMatmuls(const std::vector<std::uint8_t>& inputBytes, std::optional<std::size_t> expectedFolds,
                                 OnnxFoldResult& out, std::string& error) {
    out = {};
    if (inputBytes.empty()) {
        error = "ONNX model payload is empty";
        return false;
    }

    std::vector<RawField> modelFields;
    if (!parseFields(inputBytes, modelFields, error)) {
        error = "failed to parse ONNX ModelProto: " + error;
        return false;
    }

    const RawField* graphField = nullptr;
    for (const auto& f : modelFields) {
        if (f.fieldNumber == 7 && f.wireType == kWireLen) {
            if (graphField != nullptr) {
                error = "ONNX ModelProto contains multiple graph fields";
                return false;
            }
            graphField = &f;
        }
    }
    if (!graphField) {
        error = "ONNX ModelProto has no graph";
        return false;
    }

    std::vector<RawField> graphFields;
    if (!parseFields(graphField->bytes, graphFields, error)) {
        error = "failed to parse ONNX GraphProto: " + error;
        return false;
    }

    std::vector<NodeInfo> nodes;
    std::vector<TensorInfo> initializers;
    std::vector<std::string> graphInputs;
    std::vector<std::string> graphOutputs;

    for (const auto& f : graphFields) {
        if (f.wireType != kWireLen) {
            continue;
        }
        if (f.fieldNumber == 1) {
            NodeInfo n;
            if (!parseNode(f.bytes, n, error)) {
                return false;
            }
            nodes.push_back(std::move(n));
        } else if (f.fieldNumber == 5) {
            TensorInfo t;
            if (!parseTensor(f.bytes, t, error)) {
                return false;
            }
            initializers.push_back(std::move(t));
        } else if (f.fieldNumber == 11) {
            std::string name;
            if (!parseValueInfoName(f.bytes, name, error)) {
                return false;
            }
            graphInputs.push_back(std::move(name));
        } else if (f.fieldNumber == 12) {
            std::string name;
            if (!parseValueInfoName(f.bytes, name, error)) {
                return false;
            }
            graphOutputs.push_back(std::move(name));
        }
    }

    std::unordered_map<std::string, std::size_t> initMap;
    for (std::size_t i = 0; i < initializers.size(); ++i) {
        initMap.emplace(initializers[i].name, i);
    }
    std::vector<std::string> realInputs;
    for (const auto& inp : graphInputs) {
        if (!initMap.contains(inp)) {
            realInputs.push_back(inp);
        }
    }

    std::unordered_map<std::string, std::size_t> producers;
    for (std::size_t i = 0; i < nodes.size(); ++i) {
        for (const auto& o : nodes[i].outputs) {
            producers.emplace(o, i);
        }
    }

    struct NewInit {
        std::string name;
        std::vector<std::uint8_t> serialized;
    };
    std::unordered_map<std::size_t, std::vector<std::uint8_t>> replacements;
    std::unordered_map<std::string, std::string> dequantCache;
    std::unordered_set<std::string> usedInitNames;
    for (const auto& init : initializers) {
        usedInitNames.insert(init.name);
    }
    std::vector<NewInit> newInits;
    std::vector<NodeInfo> rewrittenNodes = nodes;

    for (std::size_t i = 0; i < nodes.size(); ++i) {
        const NodeInfo& mulOut = nodes[i];
        if (mulOut.opType != "Mul" || mulOut.inputs.size() != 2 || mulOut.outputs.size() != 1) {
            continue;
        }
        auto m = matchQuantMatmul(nodes, initMap, producers, mulOut.inputs[0], mulOut.inputs[1]);
        if (!m) {
            m = matchQuantMatmul(nodes, initMap, producers, mulOut.inputs[1], mulOut.inputs[0]);
        }
        if (!m) {
            continue;
        }

        const std::string cacheKey = m->wQName + "\x1f" + m->wZpName + "\x1f" + m->wScaleName;
        std::string wName;
        if (auto it = dequantCache.find(cacheKey); it != dequantCache.end()) {
            wName = it->second;
        } else {
            const TensorInfo& wQ = initializers[initMap[m->wQName]];
            const TensorInfo* wZp = m->wZpName.empty() ? nullptr : &initializers[initMap[m->wZpName]];
            const TensorInfo& wScale = initializers[initMap[m->wScaleName]];
            std::vector<float> fp32;
            if (!dequantizeWeight(wQ, wZp, wScale, fp32)) {
                continue;
            }
            wName = wQ.name + "__dequant_f32";
            std::size_t suffix = 1;
            while (usedInitNames.contains(wName)) {
                wName = wQ.name + "__dequant_f32_" + std::to_string(suffix++);
            }
            usedInitNames.insert(wName);
            newInits.push_back(NewInit {
                .name = wName,
                .serialized = serializeFloatTensor(wName, wQ.dims, fp32),
            });
            dequantCache.emplace(cacheKey, wName);
        }

        replacements.emplace(i, serializeMatMulNode(m->xF32, wName, mulOut.outputs, mulOut.name));
        rewrittenNodes[i].inputs = {m->xF32, wName};
        rewrittenNodes[i].opType = "MatMul";
    }

    const std::size_t foldedCount = replacements.size();
    if (expectedFolds.has_value() && foldedCount != *expectedFolds) {
        error = "cleanup ONNX folded " + std::to_string(foldedCount) + " projections, expected " +
                std::to_string(*expectedFolds);
        return false;
    }

    out.foldedMatmuls = foldedCount;
    out.inputs = std::move(realInputs);
    out.outputs = std::move(graphOutputs);

    if (foldedCount == 0) {
        out.modelBytes = inputBytes;
        return true;
    }

    // Prune dead nodes and initializers reachable backward from graph outputs,
    // unless a node carries a nested subgraph attribute (If/Loop/Scan) that may capture outer values.
    bool hasNestedSubgraph = false;
    for (const auto& node : rewrittenNodes) {
        std::string attrErr;
        if (hasSubgraphAttribute(node, attrErr)) {
            hasNestedSubgraph = true;
            break;
        }
    }
    std::unordered_set<std::string> live(out.outputs.begin(), out.outputs.end());
    std::vector<bool> keepNode(rewrittenNodes.size(), hasNestedSubgraph);
    if (hasNestedSubgraph) {
        for (const auto& init : initializers) {
            live.insert(init.name);
        }
        for (const auto& ni : newInits) {
            live.insert(ni.name);
        }
    } else {
        for (std::size_t idx = rewrittenNodes.size(); idx > 0; --idx) {
            const std::size_t i = idx - 1;
            bool producesLive = false;
            for (const auto& o : rewrittenNodes[i].outputs) {
                if (live.contains(o)) {
                    producesLive = true;
                    break;
                }
            }
            if (producesLive) {
                keepNode[i] = true;
                for (const auto& inp : rewrittenNodes[i].inputs) {
                    live.insert(inp);
                }
            }
        }
    }

    std::vector<std::uint8_t> newGraph;
    newGraph.reserve(graphField->bytes.size() + inputBytes.size());

    std::size_t nodeIdx = 0;
    std::size_t initIdx = 0;
    bool insertedNewInits = false;
    for (const auto& f : graphFields) {
        if (f.fieldNumber == 1 && f.wireType == kWireLen) {
            if (keepNode[nodeIdx]) {
                if (auto it = replacements.find(nodeIdx); it != replacements.end()) {
                    writeBytesField(1, it->second, newGraph);
                } else {
                    newGraph.insert(newGraph.end(), f.rawSpan.begin(), f.rawSpan.end());
                }
            }
            ++nodeIdx;
        } else if (f.fieldNumber == 5 && f.wireType == kWireLen) {
            if (live.contains(initializers[initIdx].name)) {
                newGraph.insert(newGraph.end(), f.rawSpan.begin(), f.rawSpan.end());
            }
            ++initIdx;
        } else {
            if (!insertedNewInits && f.fieldNumber > 5) {
                for (const auto& ni : newInits) {
                    if (live.contains(ni.name)) {
                        writeBytesField(5, ni.serialized, newGraph);
                    }
                }
                insertedNewInits = true;
            }
            newGraph.insert(newGraph.end(), f.rawSpan.begin(), f.rawSpan.end());
        }
    }
    if (!insertedNewInits) {
        for (const auto& ni : newInits) {
            if (live.contains(ni.name)) {
                writeBytesField(5, ni.serialized, newGraph);
            }
        }
    }

    out.modelBytes.reserve(inputBytes.size() + (newGraph.size() > graphField->bytes.size()
                                                    ? newGraph.size() - graphField->bytes.size()
                                                    : 0));
    for (const auto& f : modelFields) {
        if (&f == graphField) {
            writeBytesField(7, newGraph, out.modelBytes);
        } else {
            out.modelBytes.insert(out.modelBytes.end(), f.rawSpan.begin(), f.rawSpan.end());
        }
    }
    return true;
}

} // namespace tattle::cleanup
