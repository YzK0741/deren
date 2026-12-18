module;

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

module deren.engine.animation;
import deren.utility.shared;

import deren.vstd;
import deren.utility;

namespace deren::engine::animation {
    // clip_duration / display_name are module-private helpers declared in the interface unit
    // (controller.cppm); the non-template members below use them from here.

    // ---- sampling (format-neutral keyframe evaluation; glTF rules) ----

    channel_sample sample_channel(sampler const& sampler, channel_path const path, float const t) {
        channel_sample out = {};
        std::size_t const keys = sampler.times.size();
        if (keys == 0) {
            return out; // no keyframes: nothing to sample
        }
        // values per keyframe: the sampler records it (morph-weights channels vary per mesh);
        // fall back to the path rule when a sampler carries no per_key shape
        std::size_t const default_comps = path == channel_path::rotation ? 4 : 3;
        std::size_t const comps = sampler.per_key != 0 ? sampler.per_key : default_comps;
        bool const cubic = sampler.interp == interpolation::cubic_spline;
        std::size_t const stored_per_key = comps * (cubic ? 3 : 1);
        if (sampler.values.size() < keys * stored_per_key) {
            return out; // value count does not match the key count: broken sampler
        }
        out.valid = true;

        // read one component straight out of the flat keyframe values (no temporary blocks):
        // 'key' selects the keyframe, 'comp' the component, 'offset' the triplet inside a
        // cubic block (0 = in tangent, comps = middle value, 2 * comps = out tangent)
        auto const read = [&](std::size_t const key, std::size_t const comp, std::size_t const offset) -> float {
            return sampler.values[key * stored_per_key + offset + comp];
        };
        // assign a keyframe's value block to the output (rotation -> quat, weights -> scalars)
        auto const set_value = [&](std::size_t const key, std::size_t const offset) {
            if (path == channel_path::rotation) {
                out.quat = glm::quat(read(key, 3, offset), read(key, 0, offset), read(key, 1, offset),
                                     read(key, 2, offset)); // glm ctor order (w, x, y, z)
            } else if (path == channel_path::weights) {
                out.scalars.resize(comps); // one value per morph target (the only result that needs a heap block)
                for (std::size_t c = 0; c < comps; ++c) {
                    out.scalars[c] = read(key, c, offset);
                }
            } else {
                out.vec3 = glm::vec3(read(key, 0, offset), read(key, 1, offset), read(key, 2, offset));
            }
        };

        // clamp t into the keyframe range, then find the left key: times[key] <= t < times[key + 1]
        float const time = std::clamp(t, sampler.times.front(), sampler.times.back());
        std::size_t key = 0;
        while (key + 1 < keys && sampler.times[key + 1] <= time) {
            ++key;
        }
        // STEP interpolation and the range end hold the left key's value (its middle triplet)
        auto const write_key = [&] { set_value(key, cubic ? comps : 0); };
        if (sampler.interp == interpolation::step || key + 1 >= keys) {
            write_key();
            return out;
        }

        float const dt = sampler.times[key + 1] - sampler.times[key];
        if (dt <= 0.0f) { // duplicate timestamps (invalid per the spec): write the key's value
            write_key();
            return out;
        }
        float const u = (time - sampler.times[key]) / dt;

        if (cubic) {
            // Hermite spline over the segment; tangents are scaled by the segment duration
            float const h00 = 2.0f * u * u * u - 3.0f * u * u + 1.0f;
            float const h10 = u * u * u - 2.0f * u * u + u;
            float const h01 = -2.0f * u * u * u + 3.0f * u * u;
            float const h11 = u * u * u - u * u;
            auto const eval = [&](std::size_t const c) {
                float const a = read(key, c, comps);         // this key's middle value
                float const out_t = read(key, c, 2 * comps); // this key's out tangent
                float const b = read(key + 1, c, comps);     // next key's middle value
                float const in_t = read(key + 1, c, 0);      // next key's in tangent
                return h00 * a + h10 * dt * out_t + h01 * b + h11 * dt * in_t;
            };
            if (path == channel_path::rotation) {
                // component-wise spline over the quaternion, then normalize (per the spec)
                glm::quat const q(eval(3), eval(0), eval(1), eval(2));
                float const norm = q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w;
                out.quat = norm > 0.0f ? glm::normalize(q) : glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
            } else if (path == channel_path::weights) {
                out.scalars.resize(comps);
                for (std::size_t c = 0; c < comps; ++c) {
                    out.scalars[c] = eval(c);
                }
            } else {
                out.vec3 = glm::vec3(eval(0), eval(1), eval(2));
            }
            return out;
        }

        // LINEAR
        if (path == channel_path::rotation) {
            glm::quat const q0(read(key, 3, 0), read(key, 0, 0), read(key, 1, 0), read(key, 2, 0));
            glm::quat q1(read(key + 1, 3, 0), read(key + 1, 0, 0), read(key + 1, 1, 0), read(key + 1, 2, 0));
            if (glm::dot(q0, q1) < 0.0f) {
                q1 = glm::quat(-q1.w, -q1.x, -q1.y, -q1.z); // shortest arc: flip one endpoint
            }
            out.quat = glm::normalize(glm::slerp(q0, q1, u));
        } else if (path == channel_path::weights) {
            out.scalars.resize(comps);
            for (std::size_t c = 0; c < comps; ++c) {
                float const a = read(key, c, 0);
                out.scalars[c] = a + (read(key + 1, c, 0) - a) * u;
            }
        } else {
            glm::vec3 const a(read(key, 0, 0), read(key, 1, 0), read(key, 2, 0));
            glm::vec3 const b(read(key + 1, 0, 0), read(key + 1, 1, 0), read(key + 1, 2, 0));
            out.vec3 = a + (b - a) * u;
        }
        return out;
    }

    node_pose sample_node(clip const& clip, std::size_t const target_node, node_pose const& base, float const t) {
        node_pose pose = base;
        for (channel const& channel : clip.channels) {
            if (channel.target_node != target_node || channel.sampler >= clip.samplers.size()) {
                continue;
            }
            channel_sample const sample = sample_channel(clip.samplers[channel.sampler], channel.path, t);
            if (!sample.valid) {
                continue;
            }
            switch (channel.path) {
            case channel_path::translation:
                pose.translation = sample.vec3;
                pose.any_transform = true;
                break;
            case channel_path::rotation:
                pose.rotation = sample.quat;
                pose.any_transform = true;
                break;
            case channel_path::scale:
                pose.scale = sample.vec3;
                pose.any_transform = true;
                break;
            case channel_path::weights:
                pose.weights = sample.scalars; // active morph weights for the node's mesh
                break;
            }
            pose.any_channel = true;
        }
        return pose;
    }

    // ---- init is a template member defined in the interface unit (controller.cppm)
    //      so any importer can instantiate it with its concrete animation source ----

    // ---- playback table / gui binding ----

    std::size_t controller::skin_rig_count() const noexcept {
        return this->skin_readers.size();
    }

    std::uint32_t controller::skin_block_count() const noexcept {
        return this->skin_blocks_used;
    }

    std::size_t controller::morph_float_count() const noexcept {
        return this->morph_floats_used;
    }

    void controller::detach_buffers() noexcept {
        for (skin_rig const& rig : this->skin_rigs) {
            if (rig.mesh_node == nullptr || rig.mesh_node->primitive_leaf == nullptr) {
                continue;
            }
            auto* const leaf = static_cast<deren::engine::primitive*>(rig.mesh_node->primitive_leaf.get());
            leaf->push.skin_base = 0;
            leaf->skin_joint_count = 0;
        }
        for (morph_rig const& rig : this->morph_rigs) {
            if (rig.prim == nullptr) {
                continue;
            }
            rig.prim->push.morph_base = 0;
            rig.prim->push.morph_targets = 0;
            rig.prim->push.morph_vertices = 0;
        }
        this->skin_rigs.clear();
        this->morph_rigs.clear();
    }

    std::optional<glm::mat4> controller::joint_world(std::size_t const rig_index,
                                                     std::size_t const joint_index) const noexcept {
        if (rig_index >= this->skin_readers.size() ||
            this->skin_readers[rig_index] == deren::engine::scene_tree::no_source_index) {
            return std::nullopt;
        }
        skin_rig const& rig = this->skin_rigs[this->skin_readers[rig_index]];
        if (joint_index >= rig.s.joints.size()) {
            return std::nullopt;
        }
        // THE JOINT IS AN ASSET NODE INDEX HERE, and `skin_world_index` is keyed by exactly that: the cache is
        // built over "every wanted node", joints and mesh nodes together (see skin_sources), so a joint this
        // controller collected is a lookup and a joint it did not is a miss rather than a wrong matrix.
        auto const found = this->skin_world_index.find(rig.s.joints[joint_index]);
        if (found == this->skin_world_index.end() || found->second >= this->skin_world_cache.size()) {
            return std::nullopt;
        }
        return this->skin_world_cache[found->second];
    }

    std::size_t controller::playable_count() const noexcept {
        return this->playable_clips.size();
    }

    std::string_view controller::playable_name(std::size_t const index) const noexcept {
        if (index >= this->playable_clips.size()) {
            return {};
        }
        return display_name(this->playable_clips[index].name);
    }

    float controller::playable_max_duration() const noexcept {
        return this->max_duration;
    }

    bool controller::has_active() const noexcept {
        return this->active != nullptr;
    }

    std::size_t controller::current() const noexcept {
        return this->current_index;
    }

    void controller::select(std::size_t const index) {
        if (index >= this->playable_clips.size()) {
            return;
        }
        this->fade_source = nullptr;
        // reset every animated node to its base pose first, so nodes the PREVIOUS clip moved
        // but the new one does not sample return to rest (same compose rule as update())
        for (auto const& [source, targets] : this->source_nodes) {
            auto const base_it = this->base_poses.find(source);
            node_pose const base = base_it == this->base_poses.end() ? node_pose{} : base_it->second;
            glm::mat4 const trs = glm::translate(glm::mat4(1.0f), base.translation) * glm::mat4_cast(base.rotation) *
                                  glm::scale(glm::mat4(1.0f), base.scale);
            for (node_target const& target : targets) {
                if (target.node == nullptr) {
                    continue; // the node disappeared after a structural edit; rebind() will retry
                }
                glm::mat4 const local = target.scene_root ? glm::translate(glm::mat4(1.0f), this->import_shift) * trs : trs;
                (void)target.node->set_local_matrix(local);
            }
        }
        this->host.scene_changed();
        this->active = &this->playable_clips[index];
        this->current_index = index;
        this->time = 0.0f;
        this->duration = clip_duration(*this->active);
        this->debug_source = this->pick_debug_source(*this->active);
        this->refresh_debug_name();
    }

    void controller::cross_fade(std::size_t const index, float const seconds) {
        if (index >= this->playable_clips.size()) {
            return;
        }
        clip const* const source = this->active;
        float const source_time = this->time;
        this->select(index);
        if (source != nullptr && std::isfinite(seconds) && seconds > 0.0f) {
            this->fade_source = source;
            this->fade_source_time = source_time;
            this->fade_duration = seconds;
            this->fade_elapsed = 0.0f;
        }
    }

    void controller::set_playing(bool const playing) noexcept {
        this->playing_flag = playing;
    }

    void controller::set_speed(float const speed) noexcept {
        this->playback_speed = std::clamp(speed, 0.0f, 16.0f);
    }

    float controller::speed() const noexcept {
        return this->playback_speed;
    }

    bool controller::is_playing() const noexcept {
        return this->playing_flag;
    }

    void controller::set_time(float const t) {
        // scrub: clamp and pause so the clock does not fight the drag (gui slider semantics)
        this->fade_source = nullptr;
        this->time = std::clamp(t, 0.0f, this->duration);
        this->playing_flag = false;
    }

    float controller::current_time() const noexcept {
        return this->time;
    }

    float controller::loop_duration() const noexcept {
        return this->duration;
    }

    // ---- per-frame drive (after pace_and_acquire(), before begin_recording()) ----

    // sample one loader source into its runtime nodes + the active slot's morph weights;
    // returns whether any node local moved (morph-only writes are not "changed": they do not
    // invalidate the culling BVH)
    bool controller::sample_source(std::size_t const source, deren::utility::vessel::vector<node_target> const& targets) {
        auto const base_it = this->base_poses.find(source);
        node_pose const base = base_it == this->base_poses.end() ? node_pose{} : base_it->second;
        node_pose pose = sample_node(*this->active, source, base, this->time);
        node_pose previous;
        float fade_weight = 1.0f;
        if (this->fade_source != nullptr) {
            previous = sample_node(*this->fade_source, source, base, this->fade_source_time);
            fade_weight = std::min(this->fade_elapsed / this->fade_duration, 1.0f);
            pose.translation = glm::mix(previous.translation, pose.translation, fade_weight);
            pose.rotation = glm::slerp(previous.rotation, pose.rotation, fade_weight);
            pose.scale = glm::mix(previous.scale, pose.scale, fade_weight);
            pose.any_transform = pose.any_transform || previous.any_transform;
        }
        // Morph weights of every rig of this source: the active clip's sampled weights when it
        // animates this source (pose.weights matches the rig's target count), otherwise the
        // baked DEFAULT weights. Writing the defaults whenever the clip does not drive the
        // source is what clears a previous clip's weights after a clip switch - without it the
        // mesh would keep the last animated pose (morph residue) on any clip that has no
        // weights channel for it.
        float* const active_scratch = this->host.morph_scratch_active();
        if (active_scratch != nullptr && !this->morph_rigs.empty()) {
            for (morph_rig& rig : this->morph_rigs) {
                if (rig.source != source) {
                    continue;
                }
                // The weights are the FIRST region of a sparse morph block (see the layout note on the bake
                // in controller.cppm): the block offset IS the weight offset. The dense form had to step over
                // vertex_count * target_count * 6 floats of deltas to reach them, which is what made the
                // weight write depend on the geometry's size.
                std::size_t const weight_offset = static_cast<std::size_t>(rig.morph_base);
                std::span<float const> const weights = pose.weights.size() == rig.target_count
                                                           ? std::span<float const>(pose.weights)
                                                           : std::span<float const>(rig.default_weights);
                // Publish the weights this primitive had ONE FRAME AGO into the block's second weight
                // region BEFORE overwriting the current one: that copy is the whole of the morph half of a
                // morphing vertex's motion vector (see the layout note in source/shaders/scene/pbr.slang, and
                // docs/deformation_motion_vectors.md for why the previous weights are stored here rather
                // than in A separate buffer). Both regions are `rig.target_count` floats, so this is
                // the ONLY place that has to keep them in step.
                float* const weight_dst = active_scratch + weight_offset;
                std::memcpy(weight_dst + rig.target_count, rig.last_weights.data(),
                            static_cast<std::size_t>(rig.target_count) * sizeof(float));
                if (this->fade_source != nullptr) {
                    std::span<float const> const previous_weights = previous.weights.size() == rig.target_count
                                                                        ? std::span<float const>(previous.weights)
                                                                        : std::span<float const>(rig.default_weights);
                    for (std::size_t i = 0; i < weights.size(); ++i) {
                        weight_dst[i] = glm::mix(previous_weights[i], weights[i], fade_weight);
                    }
                    std::ranges::copy_n(weight_dst, weights.size(), rig.last_weights.begin());
                } else {
                    std::memcpy(weight_dst, weights.data(), weights.size_bytes());
                    std::ranges::copy(weights, rig.last_weights.begin());
                }
            }
        }
        if (!pose.any_transform) {
            return false; // weights-only channels don't move the node's local transform
        }
        glm::mat4 const trs = glm::translate(glm::mat4(1.0f), pose.translation) * glm::mat4_cast(pose.rotation) *
                              glm::scale(glm::mat4(1.0f), pose.scale);
        bool changed = false;
        for (node_target const& target : targets) {
            if (target.node == nullptr) {
                continue; // the node disappeared after a structural edit; rebind() will retry
            }
            glm::mat4 const local = target.scene_root ? glm::translate(glm::mat4(1.0f), this->import_shift) * trs : trs;
            // Sampling a paused/constant channel still publishes morph and skin state each frame.
            // Only an actual local change invalidates scene bounds; compare every target so an
            // external edit is observed even when the sample time and other targets are unchanged.
            if (target.node->set_local_matrix(local)) {
                changed = true;
            }
        }
        if (source == this->debug_source) {
            this->debug_translation = pose.translation;
        }
        return changed;
    }

    void controller::collect_skin_poses() {
        std::ranges::fill(this->skin_world_cache, glm::mat4(1.0f));
        std::ranges::fill(this->skin_relative_cache, glm::mat4(1.0f));
        auto const collect = [this](auto&& self, deren::engine::scene_tree::scene_node const& node,
                                    glm::mat4 const& parent_world, glm::mat4 const& parent_relative) -> void {
            auto const& local = node.local_matrix();
            glm::mat4 const world = parent_world * local;
            glm::mat4 relative(1.0f);
            // Reset the relative transform outside the import. Primitive model matrices
            // already include the gameplay placement above the imported skeleton.
            if (node.import_instance == this->import_id) {
                relative = parent_relative * local;
                if (auto const it = this->skin_world_index.find(node.source_index); it != this->skin_world_index.end()) {
                    this->skin_world_cache[it->second] = world;
                    this->skin_relative_cache[it->second] = relative;
                }
            }
            for (deren::engine::scene_tree::scene_node const& child : node.children) {
                self(self, child, world, relative);
            }
        };
        for (deren::engine::scene_tree::scene_node const& root : this->host.scene->roots) {
            collect(collect, root, glm::mat4(1.0f), glm::mat4(1.0f));
        }
    }

    void controller::capture_bind_pose() {
        this->bind_captured = true;
        this->bind_inverse.clear();
        if (this->skin_rigs.empty()) {
            return;
        }
        this->collect_skin_poses();
        this->bind_inverse.reserve(this->skin_sources.size());
        for (skin_rig const& rig : this->skin_rigs) {
            for (std::size_t j = 0; j < rig.s.joints.size(); ++j) {
                glm::mat4 const& ib = j < rig.s.inverse_bind.size() ? rig.s.inverse_bind[j] : glm::mat4(1.0f);
                auto const it = this->skin_world_index.find(rig.s.joints[j]);
                glm::mat4 const joint_pose =
                    it == this->skin_world_index.end() ? glm::mat4(1.0f) : this->skin_relative_cache[it->second];
                // inverse of the joint's BIND product (pose_at_bind * inverse_bind), i.e.
                // `inverse(ib) * inverse(pose)`: it is deliberately NOT assumed to be the mesh
                // world - a converted asset whose joints do not invert onto its mesh world would
                // otherwise snap by that constant the moment a player takes the skin over.
                this->bind_inverse.push_back(glm::inverse(ib) * glm::inverse(joint_pose));
            }
        }
        deren::utility::log("skinning: bind pose captured for {} joint matrix(es) ({} rig(s))", this->bind_inverse.size(),
                            this->skin_rigs.size());
    }

    void controller::rebind() {
        // A structural edit elsewhere in the tree (a live import, for example) can move the
        // scene_node containers this controller addresses, which invalidates every cached pointer.
        // Re-walk the tree in the SAME order init() walked it and re-address each target: a target
        // whose node disappeared is left null and skipped until the placement that owns it goes away.
        if (this->host.scene == nullptr) {
            return;
        }
        for (auto& [source, targets] : this->source_nodes) {
            (void)source;
            for (node_target& target : targets) {
                target.node = nullptr;
                target.scene_root = false;
            }
        }
        deren::utility::vessel::unordered_map<std::size_t, std::size_t> cursors;
        auto const collect = [this, &cursors](auto&& self, deren::engine::scene_tree::scene_node& node,
                                              bool parent_outside_import) -> void {
            if (node.import_instance == this->import_id && node.source_index != deren::engine::scene_tree::no_source_index) {
                auto const it = this->source_nodes.find(node.source_index);
                if (it != this->source_nodes.end()) {
                    std::size_t& cursor = cursors[node.source_index];
                    if (cursor < it->second.size()) {
                        node_target& target = it->second[cursor];
                        target.node = &node;
                        target.scene_root = parent_outside_import;
                        ++cursor;
                    }
                }
            }
            for (deren::engine::scene_tree::scene_node& child : node.children) {
                self(self, child, node.import_instance != this->import_id);
            }
        };
        for (deren::engine::scene_tree::scene_node& root : this->host.scene->roots) {
            collect(collect, root, true);
        }
        this->refresh_debug_name();
    }

    void controller::update(float const dt_seconds) {
        if (this->host.scene == nullptr) {
            return;
        }
        if (!this->bind_captured) {
            // The FIRST update() is the only moment that is guaranteed to show the imported bind
            // pose (init() may run before the importer publishes the tree's node locals).
            this->capture_bind_pose();
        }

        // 1. playback: advance the clock (when playing) and sample the active clip into the
        //    scene node locals + the active slot's morph weights. Each source samples
        //    independently (channels are keyed by target node; only that source's runtime
        //    nodes are written), so heavy animations fan the per-source sampling out over the
        //    runtime's shared task pool while light ones stay on this thread.
        if (this->active != nullptr) {
            if (this->playing_flag) {
                this->time += dt_seconds * this->playback_speed;
                if (this->fade_source != nullptr) {
                    this->fade_elapsed += dt_seconds;
                }
                if (this->time >= this->duration) {
                    this->time = std::fmod(this->time, this->duration);
                }
            }

            bool changed = false;
            if (this->parallel_sampling && !this->sample_keys.empty()) {
                // slice the stable source list over the runtime's shared task pool; each worker
                // holds a contiguous range and reports whether it moved any node. Different
                // sources touch different runtime nodes / morph offsets, so no shared state is
                // written concurrently (debug_translation has one writer: its source's slice).
                // The tasks capture only `this` (+ the slice bounds): self-contained, so the
                // list can be handed to the host's run_tasks and executed on the host pool.
                // sampling_tasks is MEMBER scratch, reused every frame (no per-frame allocation
                // on this hot path; only touched from this frame thread).
                std::size_t const total = this->sample_keys.size();
                std::uint32_t const workers = std::max(1, this->host.task_worker_count());
                // a single monotonic flag replaces per-slice flags: the main thread resets it
                // before spawning, workers only ever set it, and run_tasks is synchronous, so it
                // is only read back after every task finished
                this->sampling_changed.store(false);
                deren::utility::vessel::vector<std::function<void()>>& tasks = this->sampling_tasks;
                tasks.clear();
                tasks.reserve(workers);
                for (std::uint32_t w = 0; w < workers; ++w) {
                    std::size_t const begin = total * w / workers;
                    std::size_t const end = total * (w + 1) / workers;
                    if (begin >= end) {
                        continue;
                    }
                    tasks.emplace_back([this, begin, end] {
                        for (std::size_t i = begin; i < end; ++i) {
                            std::size_t const source = this->sample_keys[i];
                            auto const targets_it = this->source_nodes.find(source);
                            if (targets_it != this->source_nodes.end() && this->sample_source(source, targets_it->second)) {
                                this->sampling_changed.store(true);
                            }
                        }
                    });
                }
                // forward the task list to the host's pool and wait for this stage's
                // group: run_tasks is synchronous, so sampling finishes before update() returns
                this->host.run_tasks(tasks);
                changed = this->sampling_changed.load();
            } else {
                for (auto const& [source, targets] : this->source_nodes) {
                    changed = this->sample_source(source, targets) || changed;
                }
            }
            if (this->fade_source != nullptr && this->fade_elapsed >= this->fade_duration) {
                this->fade_source = nullptr;
            }
            if (changed) {
                this->host.scene_changed(); // node.locals edited -> culling BVH must track them
            }
        }

        // 2. skin matrices: the joint worlds follow the locals above, so rebuild every frame
        //    [identity block | per-rig joint blocks] into the active slot's skin buffer
        if (!this->skin_rigs.empty()) {
            this->collect_skin_poses();
            auto const relative_of = [this](std::size_t const source) -> glm::mat4 {
                auto const it = this->skin_world_index.find(source);
                return it == this->skin_world_index.end() ? glm::mat4(1.0f) : this->skin_relative_cache[it->second];
            };
            deren::utility::vessel::vector<glm::mat4>& matrices = this->skin_matrices_scratch;
            matrices.clear();
            // The shared identity block (indices 0-3) is written by the first controller only: a
            // later controller uploads its joint blocks at its region base, so it must not
            // prepend the identity block (that would overwrite the preceding region).
            bool const prepends_identity_block = this->skin_region_base == 4;
            std::size_t const prefix = prepends_identity_block ? 4 : 0;
            matrices.reserve(prefix + (this->skin_rigs.size() * 8));
            for (std::size_t i = 0; i < prefix; ++i) {
                matrices.push_back(glm::mat4(1.0f));
            }
            std::size_t bind_cursor = 0;
            for (skin_rig const& rig : this->skin_rigs) {
                for (std::size_t j = 0; j < rig.s.joints.size(); ++j) {
                    glm::mat4 const& ib = j < rig.s.inverse_bind.size() ? rig.s.inverse_bind[j] : glm::mat4(1.0f);
                    glm::mat4 const& bind_inverse =
                        bind_cursor < this->bind_inverse.size() ? this->bind_inverse[bind_cursor] : glm::mat4(1.0f);
                    ++bind_cursor;
                    matrices.push_back(bind_inverse * relative_of(rig.s.joints[j]) * ib);
                }
            }
            this->host.set_skin_matrices_active(matrices, prepends_identity_block ? 0u : this->skin_region_base);
            // per-second report data: first rig's LAST joint world x-axis (rotations change it,
            // unlike the joint's position which stays fixed under rotation-only animations)
            this->skin_debug_valid = false;
            if (!this->skin_rigs.front().s.joints.empty()) {
                std::size_t const last_joint = this->skin_rigs.front().s.joints.back();
                if (auto const it = this->skin_world_index.find(last_joint); it != this->skin_world_index.end()) {
                    this->skin_debug_valid = true;
                    this->skin_debug_translation = glm::vec3(this->skin_world_cache[it->second][0]); // world x axis
                }
            }
        }
    }

    // ---- read-only bridge ----

    bool controller::has_runtime_node(std::size_t const source) const noexcept {
        return this->source_nodes.contains(source);
    }

    // ---- diagnostics ----

    std::string_view controller::active_name() const noexcept {
        return this->active == nullptr ? std::string_view{} : display_name(this->active->name);
    }

    std::string_view controller::get_debug_node_name() const noexcept {
        return this->debug_node_name;
    }

    glm::vec3 controller::get_debug_translation() const noexcept {
        return this->debug_translation;
    }

    bool controller::is_skin_debug_valid() const noexcept {
        return this->skin_debug_valid;
    }

    glm::vec3 controller::get_skin_debug_translation() const noexcept {
        return this->skin_debug_translation;
    }

    std::string_view controller::get_skin_debug_name() const noexcept {
        return this->skin_debug_name;
    }

    // ---- internal helpers ----

    // the node reported per second: prefer a translation channel target (its value is visible
    // in the log), fall back to the first channel target present in the tree
    std::size_t controller::pick_debug_source(clip const& clip) const {
        std::size_t fallback = std::numeric_limits<std::size_t>::max();
        for (channel const& channel : clip.channels) {
            if (!this->source_nodes.contains(channel.target_node)) {
                continue;
            }
            if (channel.path == channel_path::translation) {
                return channel.target_node;
            }
            if (fallback == std::numeric_limits<std::size_t>::max()) {
                fallback = channel.target_node;
            }
        }
        return fallback;
    }

    void controller::refresh_debug_name() {
        this->debug_node_name.clear();
        if (this->debug_source == std::numeric_limits<std::size_t>::max()) {
            return;
        }
        auto const it = this->source_nodes.find(this->debug_source);
        if (it != this->source_nodes.end() && !it->second.empty() && it->second.front().node != nullptr) {
            this->debug_node_name = it->second.front().node->node_name;
        }
    }
} // namespace deren::engine::animation
