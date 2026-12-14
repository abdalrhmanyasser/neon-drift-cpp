#include "input/PromptAtlas.hpp"

#include "core/Config.hpp"
#include "input/InputManager.hpp"

#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <utility>

namespace nd {

namespace {

std::string lower_trimmed(std::string_view sv) {
    size_t start = 0;
    while (start < sv.size() && std::isspace(static_cast<unsigned char>(sv[start]))) {
        ++start;
    }
    size_t end = sv.size();
    while (end > start && std::isspace(static_cast<unsigned char>(sv[end - 1]))) {
        --end;
    }
    std::string out(sv.substr(start, end - start));
    for (char& c : out) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return out;
}

struct TokenMapping {
    std::string_view token;
    std::string_view filename;
};

constexpr std::array<TokenMapping, 34> kXboxMap = {{
    {"a", "a.png"}, {"confirm", "a.png"}, {"south", "a.png"}, {"cross", "a.png"},
    {"b", "b.png"}, {"back", "b.png"}, {"east", "b.png"}, {"circle", "b.png"},
    {"x", "x.png"}, {"west", "x.png"}, {"square", "x.png"},
    {"y", "y.png"}, {"north", "y.png"}, {"triangle", "y.png"},
    {"lb", "lb.png"}, {"l1", "lb.png"},
    {"rb", "rb.png"}, {"r1", "rb.png"},
    {"lt", "lt.png"}, {"l2", "lt.png"},
    {"rt", "rt.png"}, {"r2", "rt.png"},
    {"select", "back.png"}, {"view", "back.png"}, {"share", "back.png"},
    {"start", "start.png"}, {"menu", "start.png"}, {"options", "start.png"},
    {"ls", "ls.png"}, {"l3", "ls.png"},
    {"rs", "rs.png"}, {"r3", "rs.png"},
    {"dpad", "dpad.png"},
    {"back_btn", "back.png"},
}};

constexpr std::array<TokenMapping, 34> kPlayStationMap = {{
    {"a", "cross.png"}, {"confirm", "cross.png"}, {"south", "cross.png"}, {"cross", "cross.png"},
    {"b", "circle.png"}, {"back", "circle.png"}, {"east", "circle.png"}, {"circle", "circle.png"},
    {"x", "square.png"}, {"west", "square.png"}, {"square", "square.png"},
    {"y", "triangle.png"}, {"north", "triangle.png"}, {"triangle", "triangle.png"},
    {"lb", "l1.png"}, {"l1", "l1.png"},
    {"rb", "r1.png"}, {"r1", "r1.png"},
    {"lt", "l2.png"}, {"l2", "l2.png"},
    {"rt", "r2.png"}, {"r2", "r2.png"},
    {"select", "share.png"}, {"view", "share.png"}, {"share", "share.png"},
    {"start", "options.png"}, {"menu", "options.png"}, {"options", "options.png"},
    {"ls", "l3.png"}, {"l3", "l3.png"},
    {"rs", "r3.png"}, {"r3", "r3.png"},
    {"dpad", "dpad.png"},
    {"back_btn", "share.png"},
}};

constexpr std::array<TokenMapping, 20> kKeyboardMap = {{
    {"1", "1.png"},
    {"2", "2.png"},
    {"3", "3.png"},
    {"f", "f.png"},
    {"e", "e.png"},
    {"m", "m.png"},
    {"p", "p.png"},
    {"esc", "esc.png"},
    {"back", "esc.png"},
    {"tab", "tab.png"},
    {"shift", "shift.png"},
    {"enter", "enter.png"},
    {"confirm", "enter.png"},
    {"space", "space.png"},
    {"f11", "f11.png"},
    {"wasd", "wasd.png"},
    {"arrows", "arrows.png"},
    {"mouse", "mouse.png"},
    {"lmb", "lmb.png"},
    {"rmb", "rmb.png"},
}};

constexpr std::array<std::pair<std::string_view, std::string_view>, 44> kAllFiles = {{
    {"xbox", "a.png"}, {"xbox", "b.png"}, {"xbox", "back.png"}, {"xbox", "dpad.png"},
    {"xbox", "lb.png"}, {"xbox", "ls.png"}, {"xbox", "lt.png"}, {"xbox", "rb.png"},
    {"xbox", "rs.png"}, {"xbox", "rt.png"}, {"xbox", "start.png"}, {"xbox", "x.png"},
    {"xbox", "y.png"},
    {"playstation", "circle.png"}, {"playstation", "cross.png"}, {"playstation", "dpad.png"},
    {"playstation", "l1.png"}, {"playstation", "l2.png"}, {"playstation", "l3.png"},
    {"playstation", "options.png"}, {"playstation", "r1.png"}, {"playstation", "r2.png"},
    {"playstation", "r3.png"}, {"playstation", "share.png"}, {"playstation", "square.png"},
    {"playstation", "triangle.png"},
    {"keyboard", "1.png"}, {"keyboard", "2.png"}, {"keyboard", "3.png"}, {"keyboard", "arrows.png"},
    {"keyboard", "e.png"}, {"keyboard", "enter.png"}, {"keyboard", "esc.png"}, {"keyboard", "f.png"},
    {"keyboard", "f11.png"}, {"keyboard", "lmb.png"}, {"keyboard", "m.png"}, {"keyboard", "mouse.png"},
    {"keyboard", "p.png"}, {"keyboard", "rmb.png"}, {"keyboard", "shift.png"}, {"keyboard", "space.png"},
    {"keyboard", "tab.png"}, {"keyboard", "wasd.png"},
}};

}  // namespace

PromptAtlas::~PromptAtlas() {
    unload();
}

std::optional<std::string_view> PromptAtlas::resolve_token_filename(
    std::string_view family,
    std::string_view token
) {
    const std::string fam = normalize_prompt_family(family);
    const std::string tok = lower_trimmed(token);

    if (fam == "xbox") {
        for (const auto& m : kXboxMap) {
            if (m.token == tok) return m.filename;
        }
    } else if (fam == "playstation") {
        for (const auto& m : kPlayStationMap) {
            if (m.token == tok) return m.filename;
        }
    } else if (fam == "keyboard") {
        for (const auto& m : kKeyboardMap) {
            if (m.token == tok) return m.filename;
        }
    }
    return std::nullopt;
}

bool PromptAtlas::load_all(const std::filesystem::path& prompts_dir, bool create_gl_textures) {
    unload();

    const std::filesystem::path root = prompts_dir.empty() ? get_asset_path("prompts") : prompts_dir;
    has_gl_ = create_gl_textures;

    bool all_ok = true;
    for (const auto& [fam, fname] : kAllFiles) {
        const std::filesystem::path full_path = root / fam / fname;
        int w = 0;
        int h = 0;
        int channels = 0;
        stbi_uc* pixels = stbi_load(full_path.string().c_str(), &w, &h, &channels, 4);
        if (!pixels || w <= 0 || h <= 0) {
            if (pixels) stbi_image_free(pixels);
            all_ok = false;
            continue;
        }

        PromptIcon icon;
        icon.width = w;
        icon.height = h;
        icon.uv_min = {0.0f, 0.0f};
        icon.uv_max = {1.0f, 1.0f};

        if (create_gl_textures) {
            GLuint tex = 0;
            glGenTextures(1, &tex);
            glBindTexture(GL_TEXTURE_2D, tex);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
            icon.texture_id = tex;
        }

        stbi_image_free(pixels);

        std::string key;
        key.reserve(fam.size() + 1 + fname.size());
        key.append(fam);
        key.push_back('/');
        key.append(fname);
        files_.emplace(std::move(key), icon);
    }

    if (create_gl_textures) {
        glBindTexture(GL_TEXTURE_2D, 0);
    }

    return all_ok && files_.size() == kAllFiles.size();
}

void PromptAtlas::unload() {
    if (has_gl_) {
        for (auto& [key, icon] : files_) {
            if (icon.texture_id != 0) {
                glDeleteTextures(1, &icon.texture_id);
                icon.texture_id = 0;
            }
        }
    }
    files_.clear();
    has_gl_ = false;
}

std::optional<PromptIcon> PromptAtlas::get_icon(std::string_view family, std::string_view token) const {
    const std::string fam = normalize_prompt_family(family);
    const auto fname = resolve_token_filename(fam, token);
    if (!fname.has_value()) {
        return std::nullopt;
    }
    std::string key;
    key.reserve(fam.size() + 1 + fname->size());
    key.append(fam);
    key.push_back('/');
    key.append(*fname);

    auto it = files_.find(key);
    if (it == files_.end()) {
        return std::nullopt;
    }
    return it->second;
}

bool PromptAtlas::has_icon(std::string_view family, std::string_view token) const {
    return get_icon(family, token).has_value();
}

}  // namespace nd
