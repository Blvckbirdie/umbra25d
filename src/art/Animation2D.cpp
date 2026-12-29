#include "umbra/art/Animation2D.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>

namespace umbra::art {
namespace {

constexpr float kTwoPi = 6.28318530717958647692f;
constexpr float kDegToRad = 0.01745329251994329577f;

// ============================================================================
// Lightweight self-contained JSON DOM parser (zero external dependencies)
// ============================================================================

struct JsonVal {
    enum class Kind : uint8_t { Null, Bool, Num, Str, Arr, Obj };
    Kind kind = Kind::Null;
    bool b = false;
    double n = 0.0;
    std::string s{};
    std::vector<JsonVal> arr{};
    std::vector<std::pair<std::string, JsonVal>> obj{};

    [[nodiscard]] const JsonVal* find(std::string_view key) const noexcept {
        if (kind != Kind::Obj) return nullptr;
        for (const auto& [k, v] : obj) {
            if (k == key) return &v;
        }
        return nullptr;
    }

    [[nodiscard]] double num_or(double def) const noexcept {
        return kind == Kind::Num ? n : def;
    }
    [[nodiscard]] std::string_view str_or(std::string_view def) const noexcept {
        return kind == Kind::Str ? std::string_view{s} : def;
    }
    [[nodiscard]] bool bool_or(bool def) const noexcept {
        return kind == Kind::Bool ? b : def;
    }
};

class JsonParser {
public:
    explicit JsonParser(std::string_view text) : src_(text) {}

    [[nodiscard]] std::expected<JsonVal, std::string> parse() {
        skip_ws();
        auto v = parse_val();
        if (!v) return v;
        skip_ws();
        return v;
    }

private:
    void skip_ws() noexcept {
        while (pos_ < src_.size() && std::isspace(static_cast<unsigned char>(src_[pos_]))) {
            ++pos_;
        }
    }

    bool consume(char c) noexcept {
        skip_ws();
        if (pos_ < src_.size() && src_[pos_] == c) {
            ++pos_;
            return true;
        }
        return false;
    }

    std::expected<std::string, std::string> parse_string() {
        skip_ws();
        if (pos_ >= src_.size() || src_[pos_] != '"') {
            return std::unexpected(std::string{"expected string quote"});
        }
        ++pos_;
        std::string out;
        while (pos_ < src_.size()) {
            const char c = src_[pos_++];
            if (c == '"') return out;
            if (c == '\\' && pos_ < src_.size()) {
                const char e = src_[pos_++];
                switch (e) {
                    case '"': out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/': out.push_back('/'); break;
                    case 'n': out.push_back('\n'); break;
                    case 'r': out.push_back('\r'); break;
                    case 't': out.push_back('\t'); break;
                    default: out.push_back(e); break;
                }
            } else {
                out.push_back(c);
            }
        }
        return std::unexpected(std::string{"unterminated string"});
    }

    std::expected<JsonVal, std::string> parse_val() {
        skip_ws();
        if (pos_ >= src_.size()) return std::unexpected(std::string{"unexpected EOF"});
        const char c = src_[pos_];
        if (c == '"') {
            auto s = parse_string();
            if (!s) return std::unexpected(s.error());
            JsonVal v; v.kind = JsonVal::Kind::Str; v.s = std::move(*s); return v;
        }
        if (c == '{') {
            ++pos_;
            JsonVal v; v.kind = JsonVal::Kind::Obj;
            if (consume('}')) return v;
            while (true) {
                auto k = parse_string();
                if (!k) return std::unexpected(k.error());
                if (!consume(':')) return std::unexpected(std::string{"expected ':'"});
                auto val = parse_val();
                if (!val) return std::unexpected(val.error());
                v.obj.emplace_back(std::move(*k), std::move(*val));
                if (consume('}')) break;
                if (!consume(',')) return std::unexpected(std::string{"expected ',' or '}'"});
            }
            return v;
        }
        if (c == '[') {
            ++pos_;
            JsonVal v; v.kind = JsonVal::Kind::Arr;
            if (consume(']')) return v;
            while (true) {
                auto val = parse_val();
                if (!val) return std::unexpected(val.error());
                v.arr.push_back(std::move(*val));
                if (consume(']')) break;
                if (!consume(',')) return std::unexpected(std::string{"expected ',' or ']'"});
            }
            return v;
        }
        if (src_.substr(pos_).starts_with("true")) {
            pos_ += 4; JsonVal v; v.kind = JsonVal::Kind::Bool; v.b = true; return v;
        }
        if (src_.substr(pos_).starts_with("false")) {
            pos_ += 5; JsonVal v; v.kind = JsonVal::Kind::Bool; v.b = false; return v;
        }
        if (src_.substr(pos_).starts_with("null")) {
            pos_ += 4; return JsonVal{};
        }
        const std::size_t start = pos_;
        while (pos_ < src_.size() &&
               (std::isdigit(static_cast<unsigned char>(src_[pos_])) ||
                src_[pos_] == '-' || src_[pos_] == '+' || src_[pos_] == '.' ||
                src_[pos_] == 'e' || src_[pos_] == 'E')) {
            ++pos_;
        }
        if (pos_ == start) return std::unexpected(std::string{"unexpected token in JSON"});
        const std::string num_str{src_.substr(start, pos_ - start)};
        char* end_ptr = nullptr;
        const double num = std::strtod(num_str.c_str(), &end_ptr);
        if (end_ptr == num_str.c_str()) return std::unexpected(std::string{"invalid number"});
        JsonVal v; v.kind = JsonVal::Kind::Num; v.n = num; return v;
    }

    std::string_view src_;
    std::size_t pos_ = 0u;
};

[[nodiscard]] float lerp_angle(float a, float b, float t) noexcept {
    float diff = std::fmod(b - a, kTwoPi);
    if (diff > kTwoPi * 0.5f) diff -= kTwoPi;
    if (diff < -kTwoPi * 0.5f) diff += kTwoPi;
    return a + diff * t;
}

[[nodiscard]] float sample_track(
    const std::vector<Keyframe2D>& keys,
    float t,
    float fallback,
    bool is_angle = false) noexcept {
    if (keys.empty() || !std::isfinite(t)) return fallback;
    if (keys.size() == 1u || t <= keys.front().time_sec) return keys.front().value;
    if (t >= keys.back().time_sec) return keys.back().value;
    for (std::size_t i = 0u; i + 1u < keys.size(); ++i) {
        const auto& a = keys[i];
        const auto& b = keys[i + 1u];
        if (t >= a.time_sec && t <= b.time_sec) {
            if (a.interp == InterpMode::Step) return a.value;
            const float span = std::max(1e-6f, b.time_sec - a.time_sec);
            float u = std::clamp((t - a.time_sec) / span, 0.0f, 1.0f);
            if (a.interp == InterpMode::CubicEase) {
                u = u * u * (3.0f - 2.0f * u);
            }
            return is_angle ? lerp_angle(a.value, b.value, u) : (a.value + (b.value - a.value) * u);
        }
    }
    return keys.back().value;
}

void compute_world_transforms(const Skeleton2D& skel, Pose2D& pose) noexcept {
    const std::size_t n = skel.bones.size();
    pose.world.resize(n);
    std::vector<uint8_t> state(n, 0u); // 0=unvisited, 1=visiting(cycle guard), 2=done

    auto resolve = [&](auto&& self, std::size_t i) noexcept -> void {
        if (state[i] == 2u) return;
        if (state[i] == 1u) {
            pose.world[i] = pose.local[i];
            state[i] = 2u;
            return;
        }
        state[i] = 1u;
        const int32_t p = skel.bones[i].parent_index;
        const Transform2D& loc = pose.local[i];
        if (p < 0 || static_cast<std::size_t>(p) >= n || static_cast<std::size_t>(p) == i) {
            pose.world[i] = loc;
        } else {
            const auto pi = static_cast<std::size_t>(p);
            self(self, pi);
            const Transform2D& pw = pose.world[pi];
            const float c = std::cos(pw.rotation_rad);
            const float s = std::sin(pw.rotation_rad);
            const float lx = loc.pos.x * pw.scale.x;
            const float ly = loc.pos.y * pw.scale.y;
            pose.world[i].pos = {
                pw.pos.x + lx * c - ly * s,
                pw.pos.y + lx * s + ly * c
            };
            pose.world[i].rotation_rad = pw.rotation_rad + loc.rotation_rad;
            pose.world[i].scale = {pw.scale.x * loc.scale.x, pw.scale.y * loc.scale.y};
        }
        state[i] = 2u;
    };

    for (std::size_t i = 0u; i < n; ++i) {
        resolve(resolve, i);
    }
}

[[nodiscard]] const char* op_to_str(AnimCondOp op) noexcept {
    switch (op) {
        case AnimCondOp::FloatGreater: return "float_gt";
        case AnimCondOp::FloatLess: return "float_lt";
        case AnimCondOp::BoolTrue: return "bool_true";
        case AnimCondOp::BoolFalse: return "bool_false";
        case AnimCondOp::Trigger: return "trigger";
        case AnimCondOp::ClipFinished: return "clip_finished";
    }
    return "trigger";
}

[[nodiscard]] AnimCondOp str_to_op(std::string_view s) noexcept {
    if (s == "float_gt") return AnimCondOp::FloatGreater;
    if (s == "float_lt") return AnimCondOp::FloatLess;
    if (s == "bool_true") return AnimCondOp::BoolTrue;
    if (s == "bool_false") return AnimCondOp::BoolFalse;
    if (s == "clip_finished") return AnimCondOp::ClipFinished;
    return AnimCondOp::Trigger;
}

[[nodiscard]] std::string escape_json(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) {
        if (c == '"' || c == '\\') out.push_back('\\');
        out.push_back(c);
    }
    return out;
}

} // namespace

int32_t Skeleton2D::find_bone(std::string_view bone_name) const noexcept {
    for (std::size_t i = 0u; i < bones.size(); ++i) {
        if (bones[i].name == bone_name) return static_cast<int32_t>(i);
    }
    return -1;
}

void Pose2D::resize(std::size_t bone_count) {
    local.resize(bone_count);
    world.resize(bone_count);
}

void evaluate_skeleton_clip_2d(
    const Skeleton2D& skel,
    const AnimationClip2D& clip,
    float time_sec,
    Pose2D& out_pose) {
    const std::size_t n = skel.bones.size();
    out_pose.resize(n);
    for (std::size_t i = 0u; i < n; ++i) {
        out_pose.local[i] = skel.bones[i].bind_pose;
    }

    const float dur = std::max(1e-5f, clip.duration_sec);
    const float safe_time = std::isfinite(time_sec) ? time_sec : 0.0f;
    float t = clip.loop ? std::fmod(safe_time, dur) : std::clamp(safe_time, 0.0f, dur);
    if (t < 0.0f) t += dur;

    for (const auto& tr : clip.tracks) {
        if (tr.bone_index < 0 || static_cast<std::size_t>(tr.bone_index) >= n) continue;
        Transform2D& loc = out_pose.local[static_cast<std::size_t>(tr.bone_index)];
        loc.pos.x = sample_track(tr.pos_x, t, loc.pos.x);
        loc.pos.y = sample_track(tr.pos_y, t, loc.pos.y);
        loc.rotation_rad = sample_track(tr.rotation_rad, t, loc.rotation_rad, true);
        loc.scale.x = sample_track(tr.scale_x, t, loc.scale.x);
        loc.scale.y = sample_track(tr.scale_y, t, loc.scale.y);
    }
    compute_world_transforms(skel, out_pose);
}

void blend_poses_2d(
    const Skeleton2D& skel,
    const Pose2D& pose_a,
    const Pose2D& pose_b,
    float weight_b,
    Pose2D& out_pose) {
    const std::size_t n = skel.bones.size();
    const float w = std::clamp(weight_b, 0.0f, 1.0f);
    out_pose.resize(n);
    for (std::size_t i = 0u; i < n; ++i) {
        const Transform2D& a = (i < pose_a.local.size()) ? pose_a.local[i] : skel.bones[i].bind_pose;
        const Transform2D& b = (i < pose_b.local.size()) ? pose_b.local[i] : skel.bones[i].bind_pose;
        out_pose.local[i].pos = {
            a.pos.x + (b.pos.x - a.pos.x) * w,
            a.pos.y + (b.pos.y - a.pos.y) * w
        };
        out_pose.local[i].rotation_rad = lerp_angle(a.rotation_rad, b.rotation_rad, w);
        out_pose.local[i].scale = {
            a.scale.x + (b.scale.x - a.scale.x) * w,
            a.scale.y + (b.scale.y - a.scale.y) * w
        };
    }
    compute_world_transforms(skel, out_pose);
}

void collect_clip_events_2d(
    const AnimationClip2D& clip,
    float prev_time_sec,
    float curr_time_sec,
    std::vector<AnimationEvent2D>& out_events) {
    if (clip.events.empty() || clip.duration_sec <= 1e-6f) return;
    if (!std::isfinite(prev_time_sec) || !std::isfinite(curr_time_sec)) return;
    const bool wrapped = clip.loop && curr_time_sec < prev_time_sec;
    for (const auto& ev : clip.events) {
        const bool fire_at_start = (!wrapped && prev_time_sec <= 0.0f && curr_time_sec > 0.0f && ev.time_sec == 0.0f);
        const bool fire = wrapped
            ? (ev.time_sec > prev_time_sec || ev.time_sec <= curr_time_sec)
            : (fire_at_start || (ev.time_sec > prev_time_sec && ev.time_sec <= curr_time_sec));
        if (fire) {
            out_events.push_back(ev);
        }
    }
}

TwoBoneIkResult solve_two_bone_ik_2d(
    math::Vec2 root_pos,
    float len1,
    float len2,
    math::Vec2 target_pos,
    bool bend_positive) noexcept {
    TwoBoneIkResult res{};
    const float l1 = std::max(1e-4f, len1);
    const float l2 = std::max(1e-4f, len2);
    const float dx = target_pos.x - root_pos.x;
    const float dy = target_pos.y - root_pos.y;
    const float dist_raw = std::sqrt(dx * dx + dy * dy);
    const float min_reach = std::fabs(l1 - l2) + 1e-4f;
    const float max_reach = (l1 + l2) - 1e-4f;
    res.reached = (dist_raw >= min_reach && dist_raw <= max_reach);
    const float dist = std::clamp(dist_raw, min_reach, max_reach);
    const float base_ang = std::atan2(dy, dx);
    const float cos_mid = std::clamp((dist * dist - l1 * l1 - l2 * l2) / (2.0f * l1 * l2), -1.0f, 1.0f);
    const float sin_sign = bend_positive ? 1.0f : -1.0f;
    const float angle_mid = sin_sign * std::acos(cos_mid);
    const float cos_root = std::clamp((l1 * l1 + dist * dist - l2 * l2) / (2.0f * l1 * dist), -1.0f, 1.0f);
    const float angle_root = base_ang - sin_sign * std::acos(cos_root);
    res.angle_root_rad = angle_root;
    res.angle_mid_rad = angle_mid;
    return res;
}

// ============================================================================
// AnimStateMachine2D
// ============================================================================

void AnimStateMachine2D::add_state(AnimStateNode2D state) {
    if (current_state_.empty()) {
        current_state_ = state.name;
    }
    states_.push_back(std::move(state));
}

void AnimStateMachine2D::add_transition(AnimTransition2D transition) {
    transitions_.push_back(std::move(transition));
}

void AnimStateMachine2D::set_float(std::string_view name, float value) {
    for (auto& p : floats_) {
        if (p.name == name) { p.value = value; return; }
    }
    floats_.push_back({std::string{name}, value});
}

void AnimStateMachine2D::set_bool(std::string_view name, bool value) {
    for (auto& p : bools_) {
        if (p.name == name) { p.value = value; return; }
    }
    bools_.push_back({std::string{name}, value});
}

void AnimStateMachine2D::fire_trigger(std::string_view name) {
    for (const auto& t : triggers_) {
        if (t == name) return;
    }
    triggers_.emplace_back(name);
}

float AnimStateMachine2D::get_float(std::string_view name) const noexcept {
    for (const auto& p : floats_) {
        if (p.name == name) return p.value;
    }
    return 0.0f;
}

bool AnimStateMachine2D::get_bool(std::string_view name) const noexcept {
    for (const auto& p : bools_) {
        if (p.name == name) return p.value;
    }
    return false;
}

const AnimStateNode2D* AnimStateMachine2D::find_state(std::string_view name) const noexcept {
    for (const auto& s : states_) {
        if (s.name == name) return &s;
    }
    return nullptr;
}

const AnimationClip2D* AnimStateMachine2D::find_clip(
    std::string_view name,
    std::span<const AnimationClip2D> clips) const noexcept {
    for (const auto& c : clips) {
        if (c.name == name) return &c;
    }
    return nullptr;
}

bool AnimStateMachine2D::set_current_state(std::string_view name) {
    if (!find_state(name)) return false;
    prev_state_ = current_state_;
    prev_time_ = current_time_;
    current_state_ = std::string{name};
    current_time_ = 0.0f;
    blend_alpha_ = 1.0f;
    blend_duration_ = 0.0f;
    blend_elapsed_ = 0.0f;
    return true;
}

void AnimStateMachine2D::step(float dt, std::span<const AnimationClip2D> clips) {
    const AnimStateNode2D* cur = find_state(current_state_);
    if (!cur) return;

    const float safe_dt = std::max(0.0f, dt);
    current_time_ += safe_dt * cur->speed;
    prev_time_ += safe_dt;

    const AnimationClip2D* cur_clip = find_clip(cur->clip_name, clips);
    const float cur_dur = cur_clip ? std::max(1e-4f, cur_clip->duration_sec) : 1.0f;
    const bool clip_finished = (!cur->loop) && (current_time_ >= cur_dur);
    if (cur->loop && current_time_ >= cur_dur) {
        current_time_ = std::fmod(current_time_, cur_dur);
    }

    if (blend_alpha_ < 1.0f) {
        blend_elapsed_ += safe_dt;
        blend_alpha_ = (blend_duration_ > 1e-5f) ? std::clamp(blend_elapsed_ / blend_duration_, 0.0f, 1.0f) : 1.0f;
    }

    const AnimTransition2D* chosen = nullptr;
    for (const auto& tr : transitions_) {
        if (tr.from_state != "*" && tr.from_state != current_state_) continue;
        if (tr.to_state == current_state_ || !find_state(tr.to_state)) continue;
        bool ok = false;
        switch (tr.op) {
            case AnimCondOp::FloatGreater: ok = get_float(tr.param_name) > tr.threshold; break;
            case AnimCondOp::FloatLess: ok = get_float(tr.param_name) < tr.threshold; break;
            case AnimCondOp::BoolTrue: ok = get_bool(tr.param_name); break;
            case AnimCondOp::BoolFalse: ok = !get_bool(tr.param_name); break;
            case AnimCondOp::ClipFinished: ok = clip_finished; break;
            case AnimCondOp::Trigger:
                ok = std::find(triggers_.begin(), triggers_.end(), tr.param_name) != triggers_.end();
                break;
        }
        if (ok && (!chosen || tr.priority > chosen->priority)) {
            chosen = &tr;
        }
    }

    if (chosen) {
        if (chosen->op == AnimCondOp::Trigger) {
            std::erase(triggers_, chosen->param_name);
        }
        prev_state_ = current_state_;
        prev_time_ = current_time_;
        current_state_ = chosen->to_state;
        current_time_ = 0.0f;
        blend_duration_ = std::max(0.0f, chosen->blend_duration_sec);
        blend_elapsed_ = 0.0f;
        blend_alpha_ = (blend_duration_ > 1e-5f) ? 0.0f : 1.0f;
    }
}

std::string AnimStateMachine2D::to_json() const {
    std::ostringstream os;
    os << "{\n  \"initial\": \"" << escape_json(current_state_) << "\",\n  \"states\": [\n";
    for (std::size_t i = 0u; i < states_.size(); ++i) {
        const auto& s = states_[i];
        os << "    {\"name\":\"" << escape_json(s.name) << "\",\"clip\":\"" << escape_json(s.clip_name)
           << "\",\"speed\":" << s.speed << ",\"loop\":" << (s.loop ? "true" : "false") << "}"
           << (i + 1u < states_.size() ? "," : "") << "\n";
    }
    os << "  ],\n  \"transitions\": [\n";
    for (std::size_t i = 0u; i < transitions_.size(); ++i) {
        const auto& t = transitions_[i];
        os << "    {\"from\":\"" << escape_json(t.from_state) << "\",\"to\":\"" << escape_json(t.to_state)
           << "\",\"param\":\"" << escape_json(t.param_name) << "\",\"op\":\"" << op_to_str(t.op)
           << "\",\"threshold\":" << t.threshold << ",\"blend\":" << t.blend_duration_sec
           << ",\"priority\":" << t.priority << "}"
           << (i + 1u < transitions_.size() ? "," : "") << "\n";
    }
    os << "  ]\n}\n";
    return os.str();
}

std::expected<AnimStateMachine2D, std::string> AnimStateMachine2D::from_json(std::string_view json) {
    JsonParser parser{json};
    auto root = parser.parse();
    if (!root) return std::unexpected(root.error());
    if (root->kind != JsonVal::Kind::Obj) return std::unexpected(std::string{"expected JSON object"});

    AnimStateMachine2D sm;
    if (const auto* states = root->find("states"); states && states->kind == JsonVal::Kind::Arr) {
        for (const auto& s : states->arr) {
            AnimStateNode2D node;
            if (const auto* n = s.find("name")) node.name = std::string{n->str_or("")};
            if (const auto* c = s.find("clip")) node.clip_name = std::string{c->str_or("")};
            if (const auto* sp = s.find("speed")) node.speed = static_cast<float>(sp->num_or(1.0));
            if (const auto* lp = s.find("loop")) node.loop = lp->bool_or(true);
            if (!node.name.empty()) sm.add_state(std::move(node));
        }
    }
    if (const auto* trs = root->find("transitions"); trs && trs->kind == JsonVal::Kind::Arr) {
        for (const auto& t : trs->arr) {
            AnimTransition2D tr;
            if (const auto* f = t.find("from")) tr.from_state = std::string{f->str_or("*")};
            if (const auto* to = t.find("to")) tr.to_state = std::string{to->str_or("")};
            if (const auto* p = t.find("param")) tr.param_name = std::string{p->str_or("")};
            if (const auto* op = t.find("op")) tr.op = str_to_op(op->str_or("trigger"));
            if (const auto* th = t.find("threshold")) tr.threshold = static_cast<float>(th->num_or(0.0));
            if (const auto* bl = t.find("blend")) tr.blend_duration_sec = static_cast<float>(bl->num_or(0.12));
            if (const auto* pr = t.find("priority")) tr.priority = static_cast<int32_t>(pr->num_or(0.0));
            if (!tr.to_state.empty()) sm.add_transition(std::move(tr));
        }
    }
    if (const auto* init = root->find("initial")) {
        (void)sm.set_current_state(init->str_or(""));
    }
    return sm;
}

// ============================================================================
// Aseprite JSON Importer
// ============================================================================

std::expected<std::vector<AnimationClip2D>, std::string>
import_aseprite_json(std::string_view json_text) {
    JsonParser parser{json_text};
    auto root = parser.parse();
    if (!root) return std::unexpected(root.error());

    float sheet_w = 1.0f;
    float sheet_h = 1.0f;
    const JsonVal* meta = root->find("meta");
    if (meta) {
        if (const auto* sz = meta->find("size")) {
            if (const auto* w = sz->find("w")) sheet_w = std::max(1.0f, static_cast<float>(w->num_or(1.0)));
            if (const auto* h = sz->find("h")) sheet_h = std::max(1.0f, static_cast<float>(h->num_or(1.0)));
        }
    }

    const JsonVal* frames = root->find("frames");
    if (!frames) return std::unexpected(std::string{"missing 'frames' in Aseprite JSON"});

    std::vector<UvRect> rects;
    std::vector<float> durations;
    auto push_frame = [&](const JsonVal& f) {
        const auto* fr = f.find("frame");
        if (!fr) return;
        const float x = static_cast<float>(fr->find("x") ? fr->find("x")->num_or(0.0) : 0.0);
        const float y = static_cast<float>(fr->find("y") ? fr->find("y")->num_or(0.0) : 0.0);
        const float w = static_cast<float>(fr->find("w") ? fr->find("w")->num_or(1.0) : 1.0);
        const float h = static_cast<float>(fr->find("h") ? fr->find("h")->num_or(1.0) : 1.0);
        const float dur_ms = static_cast<float>(f.find("duration") ? f.find("duration")->num_or(100.0) : 100.0);
        rects.push_back({x / sheet_w, y / sheet_h, w / sheet_w, h / sheet_h});
        durations.push_back(std::max(0.001f, dur_ms * 0.001f));
    };

    if (frames->kind == JsonVal::Kind::Arr) {
        for (const auto& f : frames->arr) push_frame(f);
    } else if (frames->kind == JsonVal::Kind::Obj) {
        for (const auto& [k, f] : frames->obj) { (void)k; push_frame(f); }
    } else {
        return std::unexpected(std::string{"invalid 'frames' type in Aseprite JSON"});
    }

    std::vector<AnimationClip2D> clips;
    const JsonVal* tags = meta ? meta->find("frameTags") : nullptr;
    if (tags && tags->kind == JsonVal::Kind::Arr && !tags->arr.empty()) {
        for (const auto& t : tags->arr) {
            AnimationClip2D c;
            c.name = std::string{t.find("name") ? t.find("name")->str_or("clip") : "clip"};
            const std::size_t from = static_cast<std::size_t>(std::max(0.0, t.find("from") ? t.find("from")->num_or(0.0) : 0.0));
            const std::size_t to = static_cast<std::size_t>(std::max(0.0, t.find("to") ? t.find("to")->num_or(0.0) : 0.0));
            c.duration_sec = 0.0f;
            for (std::size_t i = from; i <= to && i < rects.size(); ++i) {
                c.sprite_frames.push_back(rects[i]);
                c.frame_durations_sec.push_back(durations[i]);
                c.duration_sec += durations[i];
            }
            if (c.duration_sec <= 0.0f) c.duration_sec = 0.1f;
            clips.push_back(std::move(c));
        }
    } else {
        AnimationClip2D c;
        c.name = "default";
        c.sprite_frames = std::move(rects);
        c.frame_durations_sec = std::move(durations);
        c.duration_sec = 0.0f;
        for (float d : c.frame_durations_sec) c.duration_sec += d;
        if (c.duration_sec <= 0.0f) c.duration_sec = 0.1f;
        clips.push_back(std::move(c));
    }
    return clips;
}

// ============================================================================
// Spine JSON Importer
// ============================================================================

std::expected<SpineImportResult, std::string>
import_spine_json(std::string_view json_text) {
    JsonParser parser{json_text};
    auto root = parser.parse();
    if (!root) return std::unexpected(root.error());

    SpineImportResult out;
    out.skeleton.name = "spine_skeleton";
    const auto* bones = root->find("bones");
    if (!bones || bones->kind != JsonVal::Kind::Arr) {
        return std::unexpected(std::string{"missing 'bones' array in Spine JSON"});
    }

    std::unordered_map<std::string, int32_t> name_to_idx;
    for (const auto& b : bones->arr) {
        Bone2D bone;
        bone.name = std::string{b.find("name") ? b.find("name")->str_or("bone") : "bone"};
        if (const auto* p = b.find("parent")) {
            const auto it = name_to_idx.find(std::string{p->str_or("")});
            if (it != name_to_idx.end()) bone.parent_index = it->second;
        }
        if (const auto* len = b.find("length")) bone.length = static_cast<float>(len->num_or(0.5));
        if (const auto* x = b.find("x")) bone.bind_pose.pos.x = static_cast<float>(x->num_or(0.0));
        if (const auto* y = b.find("y")) bone.bind_pose.pos.y = static_cast<float>(y->num_or(0.0));
        if (const auto* rot = b.find("rotation")) bone.bind_pose.rotation_rad = static_cast<float>(rot->num_or(0.0)) * kDegToRad;
        if (const auto* sx = b.find("scaleX")) bone.bind_pose.scale.x = static_cast<float>(sx->num_or(1.0));
        if (const auto* sy = b.find("scaleY")) bone.bind_pose.scale.y = static_cast<float>(sy->num_or(1.0));
        name_to_idx[bone.name] = static_cast<int32_t>(out.skeleton.bones.size());
        out.skeleton.bones.push_back(std::move(bone));
    }

    const auto* anims = root->find("animations");
    if (anims && anims->kind == JsonVal::Kind::Obj) {
        for (const auto& [anim_name, anim_val] : anims->obj) {
            AnimationClip2D clip;
            clip.name = anim_name;
            clip.duration_sec = 0.0f;
            const auto* anim_bones = anim_val.find("bones");
            if (anim_bones && anim_bones->kind == JsonVal::Kind::Obj) {
                for (const auto& [bname, btracks] : anim_bones->obj) {
                    const int32_t bidx = out.skeleton.find_bone(bname);
                    if (bidx < 0) continue;
                    BoneTrack2D tr;
                    tr.bone_index = bidx;
                    const Transform2D& bind = out.skeleton.bones[static_cast<std::size_t>(bidx)].bind_pose;
                    if (const auto* rots = btracks.find("rotate"); rots && rots->kind == JsonVal::Kind::Arr) {
                        for (const auto& k : rots->arr) {
                            const float t = static_cast<float>(k.find("time") ? k.find("time")->num_or(0.0) : 0.0);
                            const float ang = static_cast<float>(k.find("angle") ? k.find("angle")->num_or(
                                k.find("value") ? k.find("value")->num_or(0.0) : 0.0) : 0.0);
                            tr.rotation_rad.push_back({t, bind.rotation_rad + ang * kDegToRad, InterpMode::Linear});
                            clip.duration_sec = std::max(clip.duration_sec, t);
                        }
                    }
                    if (const auto* trans = btracks.find("translate"); trans && trans->kind == JsonVal::Kind::Arr) {
                        for (const auto& k : trans->arr) {
                            const float t = static_cast<float>(k.find("time") ? k.find("time")->num_or(0.0) : 0.0);
                            const float dx = static_cast<float>(k.find("x") ? k.find("x")->num_or(0.0) : 0.0);
                            const float dy = static_cast<float>(k.find("y") ? k.find("y")->num_or(0.0) : 0.0);
                            tr.pos_x.push_back({t, bind.pos.x + dx, InterpMode::Linear});
                            tr.pos_y.push_back({t, bind.pos.y + dy, InterpMode::Linear});
                            clip.duration_sec = std::max(clip.duration_sec, t);
                        }
                    }
                    if (const auto* scales = btracks.find("scale"); scales && scales->kind == JsonVal::Kind::Arr) {
                        for (const auto& k : scales->arr) {
                            const float t = static_cast<float>(k.find("time") ? k.find("time")->num_or(0.0) : 0.0);
                            const float sx = static_cast<float>(k.find("x") ? k.find("x")->num_or(1.0) : 1.0);
                            const float sy = static_cast<float>(k.find("y") ? k.find("y")->num_or(1.0) : 1.0);
                            tr.scale_x.push_back({t, bind.scale.x * sx, InterpMode::Linear});
                            tr.scale_y.push_back({t, bind.scale.y * sy, InterpMode::Linear});
                            clip.duration_sec = std::max(clip.duration_sec, t);
                        }
                    }
                    clip.tracks.push_back(std::move(tr));
                }
            }
            if (clip.duration_sec <= 0.0f) clip.duration_sec = 0.25f;
            out.clips.push_back(std::move(clip));
        }
    }
    return out;
}

Skeleton2D make_humanoid_rig_2d() {
    Skeleton2D skel;
    skel.name = "humanoid_shadow_hunter_2d";
    skel.bones = {
        {"root",      -1, 0.0f,  {{0.0f, 0.0f},   0.0f, {1.0f, 1.0f}}},
        {"pelvis",     0, 0.15f, {{0.0f, 0.85f},  0.0f, {1.0f, 1.0f}}},
        {"torso",      1, 0.48f, {{0.0f, 0.15f},  0.0f, {1.0f, 1.0f}}},
        {"head",       2, 0.26f, {{0.0f, 0.48f},  0.0f, {1.0f, 1.0f}}},
        {"arm_l",      2, 0.32f, {{-0.16f, 0.42f}, -0.35f, {1.0f, 1.0f}}},
        {"forearm_l",  4, 0.28f, {{0.0f, -0.32f}, 0.25f, {1.0f, 1.0f}}},
        {"arm_r",      2, 0.32f, {{0.16f, 0.42f},  0.35f, {1.0f, 1.0f}}},
        {"forearm_r",  6, 0.28f, {{0.0f, -0.32f}, 0.40f, {1.0f, 1.0f}}},
        {"weapon",     7, 1.15f, {{0.0f, -0.26f}, -1.1f, {1.0f, 1.0f}}},
        {"thigh_l",    1, 0.42f, {{-0.10f, 0.0f}, -0.10f, {1.0f, 1.0f}}},
        {"shin_l",     9, 0.42f, {{0.0f, -0.42f}, 0.05f, {1.0f, 1.0f}}},
        {"thigh_r",    1, 0.42f, {{0.10f, 0.0f},   0.10f, {1.0f, 1.0f}}},
        {"shin_r",    11, 0.42f, {{0.0f, -0.42f}, -0.05f, {1.0f, 1.0f}}},
    };
    return skel;
}

} // namespace umbra::art
