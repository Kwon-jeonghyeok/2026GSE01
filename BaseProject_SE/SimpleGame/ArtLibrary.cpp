#include "stdafx.h"
#include "ArtLibrary.h"
#include "GltfLoader.h"
#include "Dependencies/glew.h"
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <functional>
#include <iostream>
#include <map>
#include <set>
#include <stdexcept>
#include <utility>

namespace art
{
    namespace
    {
        constexpr float Pi = 3.14159265358979323846f;

        float Angle(float a)
        {
            while (a > Pi)
                a -= 2 * Pi;
            while (a < -Pi)
                a += 2 * Pi;
            return a;
        }

        struct Preset
        {
            std::string id, role;
            float fit = 0;
            std::vector<int> parts;
        };

        struct Part
        {
            std::string file, slot;
        };

        struct GPU
        {
            GLuint vertices = 0, indices = 0;
            GLsizei count = 0;
            float scale = .75f;
            std::shared_ptr<Rig> rig;

            ~GPU()
            {
                if (vertices)
                    glDeleteBuffers(1, &vertices);
                if (indices)
                    glDeleteBuffers(1, &indices);
            }
        };

        struct PoseState
        {
            std::int64_t cx = 0, cy = 0;
            double x = 0, y = 0, time = 0, clock = 0, previousClock = 0;
            float yaw = 0, fade = 1, rate = 1, health = -1, hit = 0;
            int clip = -1, previous = -1;
            std::uint64_t seen = 0;
            const GPU* model = nullptr;
        };

        struct Instance
        {
            float origin[4]{}, effects[4]{};
        };

        struct Submission
        {
            std::shared_ptr<GPU> gpu;
            Instance instance;
            std::vector<M4> bones;
        };
    } // namespace

    struct ArtLibrary::Impl
    {
        GLuint program = 0, instances = 0;
        bool ready = false, instancing = false;
        std::uint64_t frame = 0;
        std::function<void(const std::string&)> log;
        std::wstring root, v1, v2;
        Json config, contract, animationMetadata;
        std::map<int, Part> parts, environment;
        std::map<std::string, std::string> mobs;
        std::vector<Preset> presets;
        std::shared_ptr<Model> canonical;
        std::map<std::string, std::shared_ptr<Model>> decoded;
        std::map<std::string, std::shared_ptr<GPU>> gpuCache;
        std::map<std::uint64_t, PoseState> poses;
        std::vector<Submission> pending;
        DrawStats stats;
        std::vector<Instance> instanceData;
        GLint attributes[8]{};
        GLint bonesUniform = -1, originUniform = -1, effectsUniform = -1, viewportUniform = -1,
              instancesUniform = -1, skinUniform = -1, hdrUniform = -1, boostUniform = -1;

        ~Impl()
        {
            pending.clear();
            gpuCache.clear();
            if (instances)
                glDeleteBuffers(1, &instances);
            if (program)
                glDeleteProgram(program);
        }

        void Note(const std::string& line)
        {
            if (log)
                log("[Art] " + line);
        }

        void ClipMetadata(Rig& rig, const std::string& id)
        {
            for (auto& clip : rig.clips)
                for (const auto& entry : animationMetadata["clips"].array)
                    if (entry["rig_id"].Text() == id && entry["clip"].Text() == clip.name)
                    {
                        clip.loop = entry["loop"].Bool(clip.loop);
                        clip.referenceSpeed = float(entry["reference_speed_m_s"].Num());
                        break;
                    }
        }

        std::shared_ptr<Model> Decode(const std::string& relative, float fit = -1)
        {
            const auto key = relative + "#fit=" + std::to_string(fit);
            auto old = decoded.find(key);
            if (old != decoded.end())
                return old->second;
            auto model = LoadGLB(AssetPath(root, relative), fit);
            decoded[key] = model;
            Note("loaded file=" + relative + " vertices=" + std::to_string(model->vertices.size()) +
                 " triangles=" + std::to_string(model->indices.size() / 3) +
                 " clips=" + std::to_string(model->rig->clips.size()));
            return model;
        }

        void Initialize()
        {
            wchar_t exe[32768]{};
            const DWORD size = GetModuleFileNameW(nullptr, exe, 32768);
            if (!size || size >= 32768)
                throw std::runtime_error("Cannot locate runtime Art directory");
            std::wstring path(exe, size);
            root = path.substr(0, path.find_last_of(L"\\/")) + L"\\Art";
            config = Json::File(AssetPath(root, "runtime_bindings.json"));
            const std::string legacy = config["legacy_root"].Text("LowPoly_Medieval_v1");
            const std::string animated = config["animated_root"].Text("LowPoly_Animated_v2");
            v1 = AssetPath(root, legacy);
            v2 = AssetPath(root, animated);
            contract = Json::File(AssetPath(v1, "metadata/assembly_contract.json"));
            animationMetadata = Json::File(AssetPath(v2, "metadata/animation_catalog.json"));
            const auto catalog = Json::File(AssetPath(v2, "metadata/part_catalog_rigged.json"));
            for (const auto& entry : catalog["parts"].array)
            {
                const int index = entry["part_index"].Int();
                if (index <= 0)
                    throw std::runtime_error("Invalid part_index");
                if (entry["rig_id"].Text() != "NPC")
                    continue;
                if (!parts
                         .emplace(index,
                                  Part{animated + "/" + entry["file"].Text(), entry["slot"].Text()})
                         .second)
                    throw std::runtime_error("Duplicate NPC part_index");
            }
            const auto env = Json::File(AssetPath(v1, "metadata/part_catalog.json"));
            for (const auto& entry : env["parts"].array)
                if (entry["kind"].Text() == "environment")
                {
                    const int index = entry["part_index"].Int();
                    if (!environment
                             .emplace(
                                 index,
                                 Part{legacy + "/" + entry["file"].Text(), entry["slot"].Text()})
                             .second)
                        throw std::runtime_error("Duplicate environment part_index");
                }
            const auto presetData = Json::File(AssetPath(v2, "metadata/npc_presets_rigged.json"));
            canonical = Decode(animated + "/" + presetData["animation_source"].Text());
            ClipMetadata(*canonical->rig, "NPC");
            for (const auto& entry : presetData["presets"].array)
            {
                const auto& selected = entry["parts"];
                for (const auto& pair : contract["pairing"].object)
                {
                    const int torso = std::stoi(pair.first);
                    if (selected["torso"].Int() == torso &&
                        selected["arms"].Int() != pair.second.Int())
                        throw std::runtime_error("NPC torso/arm pair mismatch");
                }
                for (const auto& rule : contract["constraints"].array)
                {
                    bool applies = true;
                    for (const auto& condition : rule["if"].object)
                        applies =
                            applies && selected[condition.first].Int() == condition.second.Int();
                    if (!applies)
                        continue;
                    for (const auto& requirement : rule["require"].object)
                        if (selected[requirement.first].Int() != requirement.second.Int())
                            throw std::runtime_error("NPC assembly requirement violated");
                    for (const auto& forbidden : rule["forbid_hair"].array)
                        if (selected["hair"].Int() == forbidden.Int())
                            throw std::runtime_error("NPC hair slot conflict");
                }
                Preset preset;
                preset.id = entry["npc_id"].Text();
                preset.role = entry["role"].Text();
                preset.fit = float(entry["morph_weights"]["FemaleFit"].Num());
                if (preset.fit < 0 || preset.fit > 1)
                    throw std::runtime_error("FemaleFit outside [0,1]");
                for (const auto& slot : presetData["slots"].array)
                {
                    const int index = selected[slot.Text()].Int();
                    if (!index)
                        continue;
                    const auto part = parts.find(index);
                    if (part == parts.end() || part->second.slot != slot.Text())
                        throw std::runtime_error("Preset references invalid part/slot");
                    preset.parts.push_back(index);
                }
                if (preset.parts.empty())
                    throw std::runtime_error("Empty NPC preset");
                presets.push_back(std::move(preset));
            }
            const auto mobData = Json::File(AssetPath(v2, "metadata/mob_catalog.json"));
            for (const auto& entry : mobData["mobs"].array)
                mobs.emplace(entry["mob_id"].Text(), animated + "/" + entry["file"].Text());
            if (presets.empty() || environment.empty() || mobs.empty())
                throw std::runtime_error("Empty runtime asset catalog");
            if (canonical->rig->joints.empty() || canonical->rig->FindClip("Idle") < 0 ||
                canonical->rig->FindClip("Walk") < 0 || canonical->rig->FindClip("Run") < 0)
                throw std::runtime_error("NPC animation source lacks required skeleton/clips");
            std::set<std::string> presetIds;
            for (const auto& preset : presets)
                if (!presetIds.insert(preset.id).second)
                    throw std::runtime_error("Duplicate NPC preset ID");
            for (const auto& group : config["environment_groups"].object)
                for (const auto& entry : group.second.array)
                    if (!environment.count(entry.Int()))
                        throw std::runtime_error(
                            "Environment binding references unknown part_index");
            for (const char* group : {"hostile_mobs", "wildlife"})
                for (const auto& id : config[group].array)
                    if (!mobs.count(id.Text()))
                        throw std::runtime_error("Unknown mob binding");
            if (!mobs.count(config["boss"].Text()))
                throw std::runtime_error("Unknown boss binding");
            const char* names[] = {"assetPosition",
                                   "assetNormal",
                                   "assetJoints",
                                   "assetWeights",
                                   "assetColor",
                                   "assetEmission",
                                   "instanceOrigin",
                                   "instanceEffects"};
            for (int i = 0; i < 8; ++i)
            {
                attributes[i] = glGetAttribLocation(program, names[i]);
                if (attributes[i] < 0)
                    throw std::runtime_error("Missing art shader attribute");
            }
            bonesUniform = glGetUniformLocation(program, "bones[0]");
            originUniform = glGetUniformLocation(program, "originScaleYaw");
            effectsUniform = glGetUniformLocation(program, "drawEffects");
            viewportUniform = glGetUniformLocation(program, "viewport");
            instancesUniform = glGetUniformLocation(program, "useInstances");
            skinUniform = glGetUniformLocation(program, "useSkin");
            hdrUniform = glGetUniformLocation(program, "linearTarget");
            boostUniform = glGetUniformLocation(program, "emissiveBoost");
            if (bonesUniform < 0 || originUniform < 0 || effectsUniform < 0 ||
                viewportUniform < 0 || instancesUniform < 0 || skinUniform < 0 || hdrUniform < 0 ||
                boostUniform < 0)
                throw std::runtime_error("Missing art shader uniform");
            glGenBuffers(1, &instances);
            if (!instances)
                throw std::runtime_error("Cannot allocate art instance stream");
            pending.reserve(512);
            instanceData.reserve(512);
            Note("catalog ready NPC_presets=" + std::to_string(presets.size()) + " environment=" +
                 std::to_string(environment.size()) + " mobs=" + std::to_string(mobs.size()) +
                 " interpolation=GLB-native CPU-pose GPU-skinning max-bones=28");
            ready = true;
        }

        std::shared_ptr<Model> Assemble(const Preset& preset)
        {
            auto result = std::make_shared<Model>();
            result->rig = canonical->rig;
            const auto& destination = *canonical->rig;
            for (int index : preset.parts)
            {
                const auto part = Decode(parts.at(index).file, preset.fit);
                std::vector<int> remap;
                for (size_t j = 0; j < part->rig->joints.size(); ++j)
                {
                    const std::string& name = part->rig->nodes[part->rig->joints[j]].name;
                    const int node = destination.FindNode(name);
                    const auto found =
                        std::find(destination.joints.begin(), destination.joints.end(), node);
                    if (found == destination.joints.end())
                        throw std::runtime_error("NPC part joint missing from shared rig: " + name);
                    const int target = int(found - destination.joints.begin());
                    for (size_t k = 0; k < 16; ++k)
                        if (std::abs(part->rig->inverseBind[j].v[k] -
                                     destination.inverseBind[target].v[k]) > .002f)
                            throw std::runtime_error("NPC inverse bind mismatch: " + name);
                    remap.push_back(target);
                }
                const unsigned base = unsigned(result->vertices.size());
                for (auto vertex : part->vertices)
                {
                    for (float& j : vertex.joints)
                    {
                        if (j < 0 || size_t(j) >= remap.size())
                            throw std::runtime_error("Part joint remap range");
                        j = float(remap[size_t(j)]);
                    }
                    result->vertices.push_back(vertex);
                }
                for (unsigned vertex : part->indices)
                    result->indices.push_back(base + vertex);
            }
            return result;
        }

        std::shared_ptr<GPU>
        Upload(const std::string& key, const std::shared_ptr<Model>& model, float scale)
        {
            auto gpu = std::make_shared<GPU>();
            gpu->rig = model->rig;
            gpu->scale = scale;
            gpu->count = GLsizei(model->indices.size());
            glGenBuffers(1, &gpu->vertices);
            glGenBuffers(1, &gpu->indices);
            if (!gpu->vertices || !gpu->indices)
                throw std::runtime_error("Cannot allocate asset mesh buffers");
            glBindBuffer(GL_ARRAY_BUFFER, gpu->vertices);
            glBufferData(GL_ARRAY_BUFFER,
                         model->vertices.size() * sizeof(Vertex),
                         model->vertices.data(),
                         GL_STATIC_DRAW);
            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, gpu->indices);
            glBufferData(GL_ELEMENT_ARRAY_BUFFER,
                         model->indices.size() * sizeof(unsigned),
                         model->indices.data(),
                         GL_STATIC_DRAW);
            glBindBuffer(GL_ARRAY_BUFFER, 0);
            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
            stats.bytes +=
                model->vertices.size() * sizeof(Vertex) + model->indices.size() * sizeof(unsigned);
            ++stats.created;
            Note("mesh cached key=" + key + " triangles=" + std::to_string(gpu->count / 3) +
                 " buffers=2 immutable");
            gpuCache[key] = gpu;
            return gpu;
        }

        std::shared_ptr<GPU> Resolve(const Request& request)
        {
            std::string key, file, rigId;
            float scale = .75f;
            const Preset* preset = nullptr;
            if (request.kind == AssetKind::Environment)
            {
                int part = request.part;
                if (part <= 0)
                {
                    const char* names[] = {
                        "nature", "trees", "homes", "shops", "grass", "landmarks"};
                    const int group = -part;
                    if (group < 0 || group >= 6)
                        return nullptr;
                    const auto& choices = config["environment_groups"][names[group]].array;
                    if (choices.empty())
                        return nullptr;
                    part = choices[request.appearance % choices.size()].Int();
                }
                const auto entry = environment.find(part);
                if (entry == environment.end())
                    return nullptr;
                key = "ENV_" + std::to_string(part);
                file = entry->second.file;
                scale = float(config["environment_scale"][std::to_string(part)].Num(.65));
            }
            else if (request.kind == AssetKind::Monster || request.kind == AssetKind::Wildlife)
            {
                if (request.kind == AssetKind::Wildlife)
                {
                    const auto& list = config["wildlife"].array;
                    if (list.empty())
                        return nullptr;
                    rigId = list[request.appearance % list.size()].Text();
                }
                else if (request.part)
                    rigId = config["boss"].Text("BOSS_MAGE");
                else
                {
                    const auto& list = config["hostile_mobs"].array;
                    if (list.empty())
                        return nullptr;
                    rigId = list[request.appearance % list.size()].Text();
                }
                const auto entry = mobs.find(rigId);
                if (entry == mobs.end())
                    return nullptr;
                key = "MOB_" + rigId;
                file = entry->second;
                scale = float(config["mob_scale"][rigId].Num(.75));
            }
            else
            {
                const std::string role =
                    request.kind == AssetKind::Player
                        ? config["player_role"].Text("MAGE")
                        : config["npc_role"][std::to_string(request.role)].Text("CIVILIAN");
                std::vector<const Preset*> choices;
                for (const auto& entry : presets)
                    if (entry.role == role)
                        choices.push_back(&entry);
                if (choices.empty())
                    throw std::runtime_error("No preset for role " + role);
                // Rendezvous selection is independent of catalog array order.
                std::uint64_t best = 0;
                for (const auto* candidate : choices)
                {
                    std::uint64_t score = 1469598103934665603ULL;
                    for (unsigned char c : candidate->id)
                    {
                        score ^= c;
                        score *= 1099511628211ULL;
                    }
                    score ^= request.appearance;
                    score ^= score >> 30;
                    score *= 0xbf58476d1ce4e5b9ULL;
                    score ^= score >> 27;
                    if (!preset || score > best)
                    {
                        best = score;
                        preset = candidate;
                    }
                }
                key = "NPC_" + preset->id;
                scale = float(config["character_scale"].Num(.75));
            }
            const auto old = gpuCache.find(key);
            if (old != gpuCache.end())
                return old->second;
            try
            {
                if (!std::isfinite(scale) || scale <= 0 || scale > 10)
                    throw std::runtime_error("Invalid runtime asset scale");
                auto model = preset ? Assemble(*preset) : Decode(file);
                if (!rigId.empty())
                    ClipMetadata(*model->rig, rigId);
                return Upload(key, model, scale);
            }
            catch (const std::exception& error)
            {
                Note("FAILED key=" + key + " reason=" + error.what());
                gpuCache[key] = nullptr;
                return nullptr;
            }
        }

        Submission MakeSubmission(const Request& request, const std::shared_ptr<GPU>& gpu)
        {
            Submission draw;
            draw.gpu = gpu;
            draw.instance.origin[0] = request.screenX;
            draw.instance.origin[1] = request.screenY;
            draw.instance.origin[2] = gpu->scale;
            draw.instance.effects[0] = request.depth;
            draw.instance.effects[1] = request.emission;
            draw.instance.effects[2] = request.hurt;
            if (gpu->rig->joints.empty())
            {
                draw.instance.origin[3] = 0;
                return draw;
            }
            auto& state = poses[request.identity];
            const double dt = request.time - state.time;
            bool reset = state.model != gpu.get() || dt < 0 || dt > .5 || !state.seen;
            float dx = 0, dz = 0;
            if (!reset)
            {
                dx = float(double(request.cx - state.cx) * 16 + request.x - state.x);
                dz = float(double(request.cy - state.cy) * 16 + request.y - state.y);
                if (std::hypot(dx, dz) > 8)
                {
                    reset = true;
                    dx = dz = 0;
                }
            }
            const float speed = dt > .0001 && !reset ? float(std::hypot(dx, dz) / dt) : 0;
            const float target =
                std::atan2(speed > .025f ? dx : request.faceX, speed > .025f ? dz : request.faceY);
            const float change = Angle(target - state.yaw);
            const bool running = speed / gpu->scale > 1.1f;
            std::string clip = speed > .025f ? (running ? "Run" : "Walk") : "Idle";
            if (speed > .025f && std::abs(change) > .12f)
                clip += change > 0 ? "_Turn_R" : "_Turn_L";
            if (!request.clip.empty())
                clip = request.clip;
            const int next = !reset && dt <= 0 ? state.clip : gpu->rig->FindClip(clip);
            if (reset)
            {
                state.model = gpu.get();
                state.clip = next;
                state.previous = next;
                state.clock = next >= 0 && gpu->rig->clips[next].loop
                                  ? double(request.appearance % 997) * .013
                                  : 0;
                state.previousClock = state.clock;
                state.fade = 1;
                state.yaw = target;
                state.rate = 1;
            }
            else
            {
                if (next != state.clip)
                {
                    state.previous = state.clip;
                    state.previousClock = state.clock;
                    state.clip = next;
                    state.clock = 0;
                    if (state.previous >= 0 && next >= 0)
                    {
                        const auto& old = gpu->rig->clips[state.previous];
                        const auto& incoming = gpu->rig->clips[next];
                        if (old.loop && incoming.loop && old.duration > 0 &&
                            incoming.duration > 0 && old.name != "Idle" && incoming.name != "Idle")
                            state.clock = std::fmod(state.previousClock, old.duration) /
                                          old.duration * incoming.duration;
                    }
                    state.fade = 0;
                }
                state.fade = std::min(1.f, state.fade + float(dt) / .16f);
                state.yaw =
                    Angle(state.yaw + Angle(target - state.yaw) * std::min(1.f, float(dt) * 12));
                float rate = 1;
                if (next >= 0 && speed > .025f && request.clip.empty())
                {
                    const float reference = gpu->rig->clips[next].referenceSpeed;
                    if (reference > .01f)
                        rate = std::max(.25f, std::min(3.f, speed / gpu->scale / reference));
                }
                state.clock += dt * rate;
                state.previousClock += dt * state.rate;
                state.rate = rate;
            }
            if (reset)
            {
                state.health = request.health;
                state.hit = 0;
            }
            else
            {
                state.hit = std::max(0.f, state.hit - float(std::max(0.0, dt)));
                if (request.health >= 0 && state.health >= 0 && request.health < state.health)
                    state.hit = .3f;
                state.health = request.health;
            }
            draw.instance.effects[2] = std::max(request.hurt, state.hit / .3f);
            state.cx = request.cx;
            state.cy = request.cy;
            state.x = request.x;
            state.y = request.y;
            state.time = request.time;
            state.seen = frame;
            auto local = gpu->rig->Sample(state.clip, state.clock);
            if (state.fade < 1)
            {
                const auto previous = gpu->rig->Sample(state.previous, state.previousClock);
                for (size_t i = 0; i < local.size(); ++i)
                    local[i] = Blend(previous[i], local[i], state.fade);
            }
            // Source pack has no attack/hit clips. Layer additive poses over the imported
            // locomotion.
            auto rotate = [&](const char* node, V3 axis, float angle)
            {
                const int index = gpu->rig->FindNode(node);
                if (index >= 0)
                    local[index].rotation = Product(local[index].rotation, Axis(axis, angle));
            };
            const float swing = request.attack >= 0
                                    ? std::sin(std::max(0.f, std::min(1.f, request.attack)) * Pi)
                                    : 0;
            rotate("upper_arm_L", {1, 0, 0}, -1.4f * swing - request.interact * .8f);
            rotate("forearm_L", {1, 0, 0}, -.7f * swing);
            rotate("upper_arm_R", {1, 0, 0}, -.65f * swing);
            rotate("chest", {0, 0, 1}, draw.instance.effects[2] * .16f);
            if (gpu->rig->FindNode("front_L_upper") >= 0)
            {
                rotate("neck", {1, 0, 0}, -.35f * swing);
                rotate("jaw", {1, 0, 0}, .6f * swing);
                rotate("front_L_upper", {1, 0, 0}, -.35f * swing);
                rotate("front_R_upper", {1, 0, 0}, -.35f * swing);
            }
            rotate("neck", {1, 0, 0}, draw.instance.effects[2] * .12f);
            draw.bones = gpu->rig->Palette(local);
            draw.instance.origin[3] = request.clip.empty() ? state.yaw : target;
            return draw;
        }

        void Divisor(GLint attr, unsigned n)
        {
            if (GLEW_VERSION_3_3)
                glVertexAttribDivisor(attr, n);
            else
                glVertexAttribDivisorARB(attr, n);
        }

        void Bind(const GPU& gpu)
        {
            glBindBuffer(GL_ARRAY_BUFFER, gpu.vertices);
            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, gpu.indices);
            const size_t offset[] = {offsetof(Vertex, position),
                                     offsetof(Vertex, normal),
                                     offsetof(Vertex, joints),
                                     offsetof(Vertex, weights),
                                     offsetof(Vertex, color),
                                     offsetof(Vertex, emissive)};
            const int widths[] = {3, 3, 4, 4, 4, 3};
            for (int i = 0; i < 6; ++i)
            {
                glEnableVertexAttribArray(attributes[i]);
                glVertexAttribPointer(attributes[i],
                                      widths[i],
                                      GL_FLOAT,
                                      GL_FALSE,
                                      sizeof(Vertex),
                                      reinterpret_cast<const void*>(offset[i]));
            }
        }

        void Indexed(const GPU& gpu, size_t instancesCount)
        {
            if (instancesCount)
            {
                if (GLEW_VERSION_3_3)
                    glDrawElementsInstanced(
                        GL_TRIANGLES, gpu.count, GL_UNSIGNED_INT, nullptr, GLsizei(instancesCount));
                else
                    glDrawElementsInstancedARB(
                        GL_TRIANGLES, gpu.count, GL_UNSIGNED_INT, nullptr, GLsizei(instancesCount));
            }
            else
                glDrawElements(GL_TRIANGLES, gpu.count, GL_UNSIGNED_INT, nullptr);
            ++stats.calls;
            stats.triangles += std::uint64_t(gpu.count / 3) * std::max<size_t>(1, instancesCount);
        }
    };

    ArtLibrary::ArtLibrary(unsigned program,
                           bool instancing,
                           std::function<void(const std::string&)> logger)
        : impl_(new Impl)
    {
        impl_->program = program;
        impl_->instancing = instancing;
        impl_->log = std::move(logger);
        if (!program)
        {
            impl_->Note("shader unavailable; using procedural fallback");
            return;
        }
        try
        {
            impl_->Initialize();
        }
        catch (const std::exception& error)
        {
            impl_->Note(std::string("INITIALIZATION FAILED: ") + error.what());
        }
    }

    ArtLibrary::~ArtLibrary() = default;

    bool ArtLibrary::Ready() const
    {
        return impl_->ready;
    }

    void ArtLibrary::BeginFrame()
    {
        ++impl_->frame;
        impl_->pending.clear();
        if (impl_->frame % 300 == 0)
            for (auto it = impl_->poses.begin(); it != impl_->poses.end();)
                if (impl_->frame - it->second.seen > 600)
                    it = impl_->poses.erase(it);
                else
                    ++it;
    }

    bool ArtLibrary::Submit(const Request& request)
    {
        if (!Ready())
            return false;
        try
        {
            auto gpu = impl_->Resolve(request);
            if (!gpu)
                return false;
            impl_->pending.push_back(impl_->MakeSubmission(request, gpu));
            return true;
        }
        catch (const std::exception& error)
        {
            impl_->Note(std::string("DRAW FAILED: ") + error.what());
            return false;
        }
    }

    DrawStats ArtLibrary::Flush(int width, int height, bool hdr)
    {
        auto& p = *impl_;
        if (!p.ready || p.pending.empty())
        {
            const auto result = p.stats;
            p.stats = {};
            return result;
        }
        glUseProgram(p.program);
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_LEQUAL);
        glDepthMask(GL_TRUE);
        glDisable(GL_CULL_FACE);
        glUniform2f(p.viewportUniform, float(width), float(height));
        glUniform1i(p.hdrUniform, hdr ? 1 : 0);
        glUniform1f(p.boostUniform, float(p.config["emissive_boost"].Num(3)));
        std::map<GPU*, std::vector<const Submission*>> statics;
        for (const auto& draw : p.pending)
        {
            if (draw.bones.empty())
            {
                statics[draw.gpu.get()].push_back(&draw);
                continue;
            }
            p.Bind(*draw.gpu);
            glUniform1i(p.instancesUniform, 0);
            glUniform1i(p.skinUniform, 1);
            glUniform4fv(p.originUniform, 1, draw.instance.origin);
            glUniform4fv(p.effectsUniform, 1, draw.instance.effects);
            glUniformMatrix4fv(
                p.bonesUniform, GLsizei(draw.bones.size()), GL_FALSE, draw.bones[0].v.data());
            p.stats.bytes += draw.bones.size() * sizeof(M4);
            p.Indexed(*draw.gpu, 0);
        }
        glUniform1i(p.skinUniform, 0);
        for (const auto& group : statics)
        {
            p.Bind(*group.first);
            if (p.instancing && group.second.size() > 1)
            {
                p.instanceData.clear();
                for (const auto* draw : group.second)
                    p.instanceData.push_back(draw->instance);
                glBindBuffer(GL_ARRAY_BUFFER, p.instances);
                glBufferData(GL_ARRAY_BUFFER,
                             p.instanceData.size() * sizeof(Instance),
                             p.instanceData.data(),
                             GL_STREAM_DRAW);
                p.stats.bytes += p.instanceData.size() * sizeof(Instance);
                for (int i = 6; i < 8; ++i)
                {
                    glEnableVertexAttribArray(p.attributes[i]);
                    glVertexAttribPointer(
                        p.attributes[i],
                        4,
                        GL_FLOAT,
                        GL_FALSE,
                        sizeof(Instance),
                        reinterpret_cast<const void*>(i == 6 ? offsetof(Instance, origin)
                                                             : offsetof(Instance, effects)));
                    p.Divisor(p.attributes[i], 1);
                }
                glUniform1i(p.instancesUniform, 1);
                p.Indexed(*group.first, group.second.size());
                for (int i = 6; i < 8; ++i)
                {
                    p.Divisor(p.attributes[i], 0);
                    glDisableVertexAttribArray(p.attributes[i]);
                }
            }
            else
            {
                glUniform1i(p.instancesUniform, 0);
                for (const auto* draw : group.second)
                {
                    glUniform4fv(p.originUniform, 1, draw->instance.origin);
                    glUniform4fv(p.effectsUniform, 1, draw->instance.effects);
                    p.Indexed(*group.first, 0);
                }
            }
        }
        for (int i = 0; i < 8; ++i)
            glDisableVertexAttribArray(p.attributes[i]);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
        glDisable(GL_DEPTH_TEST);
        glUseProgram(0);
        p.pending.clear();
        const auto result = p.stats;
        p.stats = {};
        return result;
    }
} // namespace art
