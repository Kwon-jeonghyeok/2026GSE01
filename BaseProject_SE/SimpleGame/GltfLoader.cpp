#include "stdafx.h"
#include "GltfLoader.h"
#include <windows.h>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <functional>
#include <limits>
#include <map>
#include <sstream>
#include <stdexcept>

namespace art
{
    namespace
    {
        void Require(bool condition, const char* error)
        {
            if (!condition)
                throw std::runtime_error(error);
        }

        std::uint32_t U32(const unsigned char* data)
        {
            std::uint32_t value;
            std::memcpy(&value, data, 4);
            return value;
        }

        int Components(const std::string& type)
        {
            if (type == "SCALAR")
                return 1;
            if (type == "VEC2")
                return 2;
            if (type == "VEC3")
                return 3;
            if (type == "VEC4")
                return 4;
            if (type == "MAT4")
                return 16;
            throw std::runtime_error("Unsupported glTF accessor type");
        }

        int Bytes(int type)
        {
            if (type == 5120 || type == 5121)
                return 1;
            if (type == 5122 || type == 5123)
                return 2;
            if (type == 5125 || type == 5126)
                return 4;
            throw std::runtime_error("Unsupported glTF component");
        }

        float Component(const unsigned char* p, int type, bool normalized)
        {
            switch (type)
            {
            case 5120:
            {
                std::int8_t n;
                std::memcpy(&n, p, 1);
                return normalized ? std::max(-1.f, n / 127.f) : float(n);
            }
            case 5121:
                return normalized ? *p / 255.f : float(*p);
            case 5122:
            {
                std::int16_t n;
                std::memcpy(&n, p, 2);
                return normalized ? std::max(-1.f, n / 32767.f) : float(n);
            }
            case 5123:
            {
                std::uint16_t n;
                std::memcpy(&n, p, 2);
                return normalized ? n / 65535.f : float(n);
            }
            case 5125:
            {
                const auto n = U32(p);
                return normalized ? float(double(n) / 4294967295.0) : float(n);
            }
            case 5126:
            {
                float n;
                std::memcpy(&n, p, 4);
                Require(std::isfinite(n), "Nonfinite GLB component");
                return n;
            }
            }
            throw std::runtime_error("Invalid GLB component");
        }

        struct Document
        {
            Json root;
            std::vector<unsigned char> binary;
            std::map<int, std::vector<float>> cache;

            const Json& Accessor(int index) const
            {
                Require(index >= 0 && size_t(index) < root["accessors"].array.size(),
                        "GLB accessor index");
                return root["accessors"][size_t(index)];
            }

            const unsigned char* View(int index, size_t offset, size_t length) const
            {
                Require(index >= 0 && size_t(index) < root["bufferViews"].array.size(),
                        "GLB bufferView index");
                const auto& view = root["bufferViews"][size_t(index)];
                Require(view["buffer"].Int() == 0, "External buffers are unsupported");
                const int base = view["byteOffset"].Int(), size = view["byteLength"].Int(-1);
                Require(base >= 0 && size >= 0 && size_t(base) <= binary.size() &&
                            size_t(size) <= binary.size() - size_t(base),
                        "GLB bufferView range");
                Require(offset <= size_t(size) && length <= size_t(size) - offset,
                        "GLB accessor exceeds bufferView");
                return binary.data() + base + offset;
            }

            const std::vector<float>& Read(int index)
            {
                const auto cached = cache.find(index);
                if (cached != cache.end())
                    return cached->second;
                const auto& a = Accessor(index);
                const int count = a["count"].Int(-1), width = Components(a["type"].Text()),
                          type = a["componentType"].Int(), bytes = Bytes(type);
                Require(count >= 0 && count <= 2000000, "GLB accessor count");
                std::vector<float> values(size_t(count) * width, 0);
                if (a.Has("bufferView"))
                {
                    const int view = a["bufferView"].Int(-1), off = a["byteOffset"].Int();
                    Require(view >= 0 && size_t(view) < root["bufferViews"].array.size() &&
                                off >= 0,
                            "GLB accessor offset");
                    const int stride =
                        root["bufferViews"][size_t(view)]["byteStride"].Int(width * bytes);
                    Require(stride >= width * bytes && stride <= 4096, "GLB byteStride");
                    const size_t length = count ? size_t(count - 1) * stride + width * bytes : 0;
                    const auto* data = View(view, size_t(off), length);
                    for (int i = 0; i < count; ++i)
                        for (int k = 0; k < width; ++k)
                            values[size_t(i) * width + k] =
                                Component(data + size_t(i) * stride + k * bytes,
                                          type,
                                          a["normalized"].Bool());
                }
                if (a.Has("sparse"))
                {
                    const auto& sparse = a["sparse"];
                    const int n = sparse["count"].Int(-1),
                              indexType = sparse["indices"]["componentType"].Int();
                    Require(n >= 0 && n <= count &&
                                (indexType == 5121 || indexType == 5123 || indexType == 5125),
                            "Invalid sparse accessor");
                    const int io = sparse["indices"]["byteOffset"].Int(),
                              vo = sparse["values"]["byteOffset"].Int();
                    Require(io >= 0 && vo >= 0, "Negative sparse offset");
                    const auto* indices = View(sparse["indices"]["bufferView"].Int(-1),
                                               size_t(io),
                                               size_t(n) * Bytes(indexType));
                    const auto* data = View(sparse["values"]["bufferView"].Int(-1),
                                            size_t(vo),
                                            size_t(n) * width * bytes);
                    std::uint32_t previous = 0;
                    for (int i = 0; i < n; ++i)
                    {
                        std::uint32_t vertex = 0;
                        if (indexType == 5121)
                            vertex = indices[i];
                        else if (indexType == 5123)
                        {
                            std::uint16_t x;
                            std::memcpy(&x, indices + i * 2, 2);
                            vertex = x;
                        }
                        else
                            vertex = U32(indices + i * 4);
                        Require(vertex < unsigned(count) && (i == 0 || vertex > previous),
                                "Sparse index out of range/order");
                        previous = vertex;
                        for (int k = 0; k < width; ++k)
                            values[size_t(vertex) * width + k] =
                                Component(data + (size_t(i) * width + k) * bytes,
                                          type,
                                          a["normalized"].Bool());
                    }
                }
                return cache.emplace(index, std::move(values)).first->second;
            }
        };

        Document ReadDocument(const std::wstring& path)
        {
            std::ifstream file(path.c_str(), std::ios::binary | std::ios::ate);
            Require(bool(file), "Cannot open GLB");
            const auto length = file.tellg();
            Require(length >= 20 && length <= 256 * 1024 * 1024, "Invalid GLB length");
            std::vector<unsigned char> bytes(size_t(length), 0);
            file.seekg(0);
            Require(bool(file.read(reinterpret_cast<char*>(bytes.data()), bytes.size())),
                    "Truncated GLB");
            Require(U32(bytes.data()) == 0x46546c67 && U32(bytes.data() + 4) == 2 &&
                        U32(bytes.data() + 8) == bytes.size(),
                    "GLB header/version");
            Document doc;
            bool json = false, bin = false;
            for (size_t offset = 12; offset < bytes.size();)
            {
                Require(bytes.size() - offset >= 8, "GLB chunk header");
                const size_t count = U32(bytes.data() + offset);
                const unsigned type = U32(bytes.data() + offset + 4);
                offset += 8;
                Require(count <= bytes.size() - offset && count % 4 == 0, "GLB chunk size");
                if (type == 0x4e4f534a)
                {
                    Require(!json && offset == 20, "Duplicate/nonfirst GLB JSON chunk");
                    doc.root = Json::Parse(
                        std::string(reinterpret_cast<const char*>(bytes.data() + offset), count));
                    json = true;
                }
                if (type == 0x004e4942)
                {
                    Require(!bin, "Duplicate GLB BIN");
                    doc.binary.assign(bytes.begin() + offset, bytes.begin() + offset + count);
                    bin = true;
                }
                offset += count;
            }
            Require(json && bin && doc.root["asset"]["version"].Text() == "2.0",
                    "Only embedded GLB 2.0 is supported");
            for (const auto& extension : doc.root["extensionsRequired"].array)
                Require(extension.Text() == "KHR_materials_emissive_strength",
                        "Unsupported required glTF extension");
            Require(doc.root["buffers"].array.size() == 1 &&
                        !doc.root["buffers"][size_t(0)].Has("uri"),
                    "External GLB buffers unsupported");
            const int declared = doc.root["buffers"][size_t(0)]["byteLength"].Int(-1);
            Require(declared >= 0 && size_t(declared) <= doc.binary.size() &&
                        doc.binary.size() - declared <= 3,
                    "GLB BIN length mismatch");
            doc.binary.resize(size_t(declared));
            return doc;
        }

        V3 Vec(const Json& a, V3 fallback = {})
        {
            if (a.kind == Json::Kind::Null)
                return fallback;
            Require(a.array.size() == 3, "Invalid vector");
            return {
                float(a[size_t(0)].Num()), float(a[size_t(1)].Num()), float(a[size_t(2)].Num())};
        }

        std::shared_ptr<Rig> ReadRig(Document& doc)
        {
            auto rig = std::make_shared<Rig>();
            const auto& source = doc.root["nodes"].array;
            Require(!source.empty() && source.size() <= 4096, "Invalid glTF node count");
            rig->nodes.resize(source.size());
            for (size_t i = 0; i < source.size(); ++i)
            {
                const auto& n = source[i];
                auto& out = rig->nodes[i];
                out.name = n["name"].Text("node_" + std::to_string(i));
                out.mesh = n["mesh"].Int(-1);
                out.skin = n["skin"].Int(-1);
                out.rest.position = Vec(n["translation"]);
                out.rest.scale = Vec(n["scale"], {1, 1, 1});
                if (n.Has("rotation"))
                {
                    const auto& q = n["rotation"];
                    Require(q.array.size() == 4, "Invalid quaternion");
                    out.rest.rotation = Unit({float(q[size_t(0)].Num()),
                                              float(q[size_t(1)].Num()),
                                              float(q[size_t(2)].Num()),
                                              float(q[size_t(3)].Num())});
                }
                if (n.Has("matrix"))
                {
                    Require(n["matrix"].array.size() == 16 && !n.Has("translation") &&
                                !n.Has("rotation") && !n.Has("scale"),
                            "Invalid glTF matrix");
                    out.fixed = true;
                    for (size_t j = 0; j < 16; ++j)
                        out.matrix.v[j] = float(n["matrix"][j].Num());
                }
                for (const auto& child : n["children"].array)
                {
                    const int index = child.Int(-1);
                    Require(index >= 0 && size_t(index) < source.size() &&
                                rig->nodes[index].parent < 0,
                            "Invalid node parent");
                    rig->nodes[index].parent = int(i);
                }
            }
            std::vector<int> marks(source.size());
            std::function<void(int)> order = [&](int n)
            {
                Require(marks[n] != 1, "Cycle in GLB node hierarchy");
                if (marks[n] == 2)
                    return;
                marks[n] = 1;
                if (rig->nodes[n].parent >= 0)
                    order(rig->nodes[n].parent);
                marks[n] = 2;
                rig->order.push_back(n);
            };
            for (size_t i = 0; i < source.size(); ++i)
                order(int(i));
            const int scene = doc.root["scene"].Int(0);
            Require(scene >= 0 && size_t(scene) < doc.root["scenes"].array.size(),
                    "Invalid GLB scene");
            std::function<void(int)> activate = [&](int n)
            {
                Require(n >= 0 && size_t(n) < source.size(), "Invalid scene root");
                if (rig->nodes[n].active)
                    return;
                rig->nodes[n].active = true;
                for (const auto& child : source[n]["children"].array)
                    activate(child.Int(-1));
            };
            for (const auto& root : doc.root["scenes"][size_t(scene)]["nodes"].array)
                activate(root.Int(-1));
            if (!doc.root["skins"].array.empty())
            {
                const auto& skin = doc.root["skins"][size_t(0)];
                for (const auto& joint : skin["joints"].array)
                {
                    const int index = joint.Int(-1);
                    Require(index >= 0 && size_t(index) < source.size(), "Invalid skin joint");
                    rig->joints.push_back(index);
                }
                Require(!rig->joints.empty() && rig->joints.size() <= MaxJoints,
                        "Asset exceeds 28 joint shader limit");
                rig->inverseBind.resize(rig->joints.size());
                if (skin.Has("inverseBindMatrices"))
                {
                    const auto& matrices = doc.Read(skin["inverseBindMatrices"].Int(-1));
                    Require(matrices.size() == rig->joints.size() * 16,
                            "Invalid inverse bind matrices");
                    for (size_t i = 0; i < rig->joints.size(); ++i)
                        std::copy_n(matrices.data() + i * 16, 16, rig->inverseBind[i].v.begin());
                }
            }
            for (const auto& anim : doc.root["animations"].array)
            {
                Clip clip;
                clip.name = anim["name"].Text("Clip_" + std::to_string(rig->clips.size()));
                for (const auto& sourceChannel : anim["channels"].array)
                {
                    Channel channel;
                    channel.node = sourceChannel["target"]["node"].Int(-1);
                    channel.path = sourceChannel["target"]["path"].Text();
                    Require(channel.node >= 0 && size_t(channel.node) < source.size() &&
                                !rig->nodes[channel.node].fixed,
                            "Invalid animation node");
                    Require(channel.path == "translation" || channel.path == "rotation" ||
                                channel.path == "scale",
                            "Animated morph weights unsupported; use preset morph baking");
                    channel.width = channel.path == "rotation" ? 4 : 3;
                    const int si = sourceChannel["sampler"].Int(-1);
                    Require(si >= 0 && size_t(si) < anim["samplers"].array.size(),
                            "Invalid animation sampler");
                    const auto& sampler = anim["samplers"][size_t(si)];
                    channel.interpolation = sampler["interpolation"].Text("LINEAR");
                    Require(channel.interpolation == "LINEAR" || channel.interpolation == "STEP" ||
                                channel.interpolation == "CUBICSPLINE",
                            "Unsupported animation interpolation");
                    channel.times = doc.Read(sampler["input"].Int(-1));
                    channel.values = doc.Read(sampler["output"].Int(-1));
                    Require(!channel.times.empty() &&
                                channel.values.size() ==
                                    channel.times.size() * channel.width *
                                        (channel.interpolation == "CUBICSPLINE" ? 3 : 1),
                            "Invalid animation output");
                    for (size_t k = 0; k < channel.times.size(); ++k)
                        Require(channel.times[k] >= 0 &&
                                    (k == 0 || channel.times[k] > channel.times[k - 1]),
                                "Animation times must increase");
                    clip.duration = std::max(clip.duration, channel.times.back());
                    clip.channels.push_back(std::move(channel));
                }
                clip.loop =
                    clip.name == "Idle" || clip.name == "Walk" || clip.name == "Run" ||
                    clip.name.find("_Turn_") != std::string::npos && clip.name.find("Turn_") != 0 ||
                    clip.name == "Jump_Air";
                rig->clips.push_back(std::move(clip));
            }
            return rig;
        }
    } // namespace

    std::shared_ptr<Model> LoadGLB(const std::wstring& path, float femaleFit)
    {
        Document doc = ReadDocument(path);
        auto model = std::make_shared<Model>();
        model->rig = ReadRig(doc);
        auto& rig = *model->rig;
        std::vector<M4> global(rig.nodes.size());
        for (int i : rig.order)
        {
            const auto& n = rig.nodes[i];
            global[i] = n.fixed ? n.matrix : Matrix(n.rest);
            if (n.parent >= 0)
                global[i] = global[n.parent] * global[i];
        }
        for (size_t ni = 0; ni < rig.nodes.size(); ++ni)
        {
            const auto& node = rig.nodes[ni];
            if (!node.active || node.mesh < 0)
                continue;
            Require(size_t(node.mesh) < doc.root["meshes"].array.size(), "Invalid GLB mesh");
            const auto& mesh = doc.root["meshes"][size_t(node.mesh)];
            std::vector<int> remap;
            if (node.skin >= 0)
            {
                Require(size_t(node.skin) < doc.root["skins"].array.size(), "Invalid mesh skin");
                const auto& skin = doc.root["skins"][size_t(node.skin)];
                for (const auto& joint : skin["joints"].array)
                {
                    const auto found =
                        std::find(rig.joints.begin(), rig.joints.end(), joint.Int(-1));
                    Require(found != rig.joints.end(), "Multiple incompatible skins");
                    remap.push_back(int(found - rig.joints.begin()));
                }
            }
            for (const auto& primitive : mesh["primitives"].array)
            {
                Require(primitive["mode"].Int(4) == 4, "Only triangle primitives are supported");
                const auto& attrs = primitive["attributes"];
                const auto& p = doc.Read(attrs["POSITION"].Int(-1));
                const auto& normals = doc.Read(attrs["NORMAL"].Int(-1));
                Require(p.size() % 3 == 0 && normals.size() == p.size(),
                        "Invalid position/normal data");
                const size_t count = p.size() / 3;
                const std::vector<float>*joints = nullptr, *weights = nullptr;
                if (node.skin >= 0)
                {
                    joints = &doc.Read(attrs["JOINTS_0"].Int(-1));
                    weights = &doc.Read(attrs["WEIGHTS_0"].Int(-1));
                    Require(joints->size() == count * 4 && weights->size() == count * 4,
                            "Invalid skin attributes");
                }
                Json material;
                if (primitive.Has("material"))
                {
                    const int mi = primitive["material"].Int(-1);
                    Require(mi >= 0 && size_t(mi) < doc.root["materials"].array.size(),
                            "Invalid material index");
                    material = doc.root["materials"][size_t(mi)];
                }
                const auto& pbr = material["pbrMetallicRoughness"];
                Require(
                    !pbr.Has("baseColorTexture") && !material.Has("normalTexture") &&
                        !material.Has("emissiveTexture"),
                    "Textured GLB requires a texture extension to this color-material importer");
                Require(material["alphaMode"].Text("OPAQUE") != "BLEND",
                        "Blended GLB materials unsupported");
                float color[4]{1, 1, 1, 1}, emissive[3]{};
                if (pbr.Has("baseColorFactor"))
                    for (size_t k = 0; k < 4; ++k)
                        color[k] = float(pbr["baseColorFactor"][k].Num(1));
                const float strength = float(
                    material["extensions"]["KHR_materials_emissive_strength"]["emissiveStrength"]
                        .Num(1));
                for (size_t k = 0; k < 3; ++k)
                    emissive[k] = float(material["emissiveFactor"][k].Num()) * strength;
                const size_t base = model->vertices.size();
                Require(base + count <= 2000000, "Model vertex limit exceeded");
                for (size_t i = 0; i < count; ++i)
                {
                    Vertex v;
                    v.position = {p[i * 3], p[i * 3 + 1], p[i * 3 + 2]};
                    v.normal = {normals[i * 3], normals[i * 3 + 1], normals[i * 3 + 2]};
                    std::copy_n(color, 4, v.color);
                    std::copy_n(emissive, 3, v.emissive);
                    if (joints)
                    {
                        float sum = 0;
                        for (size_t k = 0; k < 4; ++k)
                        {
                            const float j = (*joints)[i * 4 + k];
                            Require(j >= 0 && std::floor(j) == j && j < remap.size(),
                                    "Skin joint range");
                            v.joints[k] = float(remap[size_t(j)]);
                            v.weights[k] = (*weights)[i * 4 + k];
                            Require(v.weights[k] >= 0, "Negative skin weight");
                            sum += v.weights[k];
                        }
                        Require(sum > 1e-8f, "Zero skin weight");
                        for (float& weight : v.weights)
                            weight /= sum;
                    }
                    model->vertices.push_back(v);
                }
                const auto& targets = primitive["targets"].array;
                for (size_t target = 0; target < targets.size(); ++target)
                {
                    const auto& nodeJson = doc.root["nodes"][ni];
                    float weight = float((nodeJson.Has("weights") ? nodeJson["weights"][target]
                                                                  : mesh["weights"][target])
                                             .Num());
                    if (femaleFit >= 0 &&
                        mesh["extras"]["targetNames"][target].Text() == "FemaleFit")
                        weight = femaleFit;
                    if (weight == 0)
                        continue;
                    for (const auto& kind : {"POSITION", "NORMAL"})
                    {
                        if (!targets[target].Has(kind))
                            continue;
                        const auto& delta = doc.Read(targets[target][kind].Int(-1));
                        Require(delta.size() == count * 3, "Morph accessor size");
                        for (size_t i = 0; i < count; ++i)
                        {
                            auto& v = model->vertices[base + i];
                            V3& field = std::string(kind) == "POSITION" ? v.position : v.normal;
                            field = field +
                                    V3{delta[i * 3], delta[i * 3 + 1], delta[i * 3 + 2]} * weight;
                        }
                    }
                }
                if (node.skin < 0)
                    for (size_t i = 0; i < count; ++i)
                    {
                        auto& v = model->vertices[base + i];
                        v.position = global[ni].Point(v.position);
                        v.normal = global[ni].Normal(v.normal);
                    }
                if (primitive.Has("indices"))
                {
                    const auto& indices = doc.Read(primitive["indices"].Int(-1));
                    Require(indices.size() % 3 == 0, "Triangle index count");
                    for (float index : indices)
                    {
                        Require(index >= 0 && std::floor(index) == index && index < count,
                                "Mesh index out of range");
                        model->indices.push_back(unsigned(base + size_t(index)));
                    }
                }
                else
                {
                    Require(count % 3 == 0, "Nonindexed triangle count");
                    for (size_t i = 0; i < count; ++i)
                        model->indices.push_back(unsigned(base + i));
                }
            }
        }
        Require(!model->indices.empty(), "GLB has no drawable triangles");
        return model;
    }

    std::wstring AssetPath(const std::wstring& root, const std::string& relative)
    {
        Require(!relative.empty() && relative.find(':') == std::string::npos &&
                    relative[0] != '/' && relative[0] != '\\',
                "Asset path must be relative");
        std::string path = relative;
        std::replace(path.begin(), path.end(), '\\', '/');
        std::istringstream parts(path);
        std::string part;
        while (std::getline(parts, part, '/'))
            Require(part != ".." && !part.empty(), "Unsafe asset path");
        const int size = MultiByteToWideChar(
            CP_UTF8, MB_ERR_INVALID_CHARS, path.data(), int(path.size()), nullptr, 0);
        Require(size > 0, "Invalid UTF-8 asset path");
        std::wstring wide(size, 0);
        MultiByteToWideChar(
            CP_UTF8, MB_ERR_INVALID_CHARS, path.data(), int(path.size()), &wide[0], size);
        return root + L"\\" + wide;
    }

    int Rig::FindClip(const std::string& name) const
    {
        for (size_t i = 0; i < clips.size(); ++i)
            if (clips[i].name == name)
                return int(i);
        return -1;
    }

    int Rig::FindNode(const std::string& name) const
    {
        for (size_t i = 0; i < nodes.size(); ++i)
            if (nodes[i].name == name)
                return int(i);
        return -1;
    }

    std::vector<TRS> Rig::Sample(int clipIndex, double seconds) const
    {
        std::vector<TRS> result;
        result.reserve(nodes.size());
        for (const auto& node : nodes)
            result.push_back(node.rest);
        if (clipIndex < 0 || size_t(clipIndex) >= clips.size())
            return result;
        const auto& clip = clips[clipIndex];
        const float time =
            clip.duration > 0
                ? float(clip.loop ? std::fmod(std::max(0.0, seconds), clip.duration)
                                  : std::min(double(clip.duration), std::max(0.0, seconds)))
                : 0;
        for (const auto& channel : clip.channels)
        {
            const auto upper = std::upper_bound(channel.times.begin(), channel.times.end(), time);
            const size_t left = upper == channel.times.begin()
                                    ? 0
                                    : size_t(upper - channel.times.begin() - 1),
                         right = std::min(left + 1, channel.times.size() - 1);
            const float duration = channel.times[right] - channel.times[left],
                        t = duration > 0
                                ? std::max(0.f,
                                           std::min(1.f, (time - channel.times[left]) / duration))
                                : 0;
            float out[4]{};
            if (channel.interpolation == "CUBICSPLINE")
            {
                const float t2 = t * t, t3 = t2 * t;
                for (int k = 0; k < channel.width; ++k)
                {
                    const float p = channel.values[(left * 3 + 1) * channel.width + k],
                                q = channel.values[(right * 3 + 1) * channel.width + k];
                    out[k] = (2 * t3 - 3 * t2 + 1) * p +
                             (t3 - 2 * t2 + t) * duration *
                                 channel.values[(left * 3 + 2) * channel.width + k] +
                             (-2 * t3 + 3 * t2) * q +
                             (t3 - t2) * duration * channel.values[(right * 3) * channel.width + k];
                }
            }
            else if (channel.path == "rotation" && channel.interpolation == "LINEAR")
            {
                const float *a = channel.values.data() + left * 4,
                            *b = channel.values.data() + right * 4;
                const Q4 q = Slerp({a[0], a[1], a[2], a[3]}, {b[0], b[1], b[2], b[3]}, t);
                out[0] = q.x;
                out[1] = q.y;
                out[2] = q.z;
                out[3] = q.w;
            }
            else
                for (int k = 0; k < channel.width; ++k)
                {
                    const float a = channel.values[left * channel.width + k],
                                b = channel.values[right * channel.width + k];
                    out[k] = channel.interpolation == "STEP" ? a : a + (b - a) * t;
                }
            auto& node = result[channel.node];
            if (channel.path == "rotation")
                node.rotation = Unit({out[0], out[1], out[2], out[3]});
            else if (channel.path == "translation")
                node.position = {out[0], out[1], out[2]};
            else
                node.scale = {out[0], out[1], out[2]};
        }
        return result;
    }

    std::vector<M4> Rig::Palette(const std::vector<TRS>& local) const
    {
        Require(local.size() == nodes.size(), "Pose node count");
        std::vector<M4> global(nodes.size());
        for (int index : order)
        {
            const auto& node = nodes[index];
            global[index] = node.fixed ? node.matrix : Matrix(local[index]);
            if (node.parent >= 0)
                global[index] = global[node.parent] * global[index];
        }
        std::vector<M4> out;
        out.reserve(joints.size());
        for (size_t i = 0; i < joints.size(); ++i)
            out.push_back(global[joints[i]] * inverseBind[i]);
        return out;
    }
} // namespace art
