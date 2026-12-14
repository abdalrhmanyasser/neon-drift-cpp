#pragma once

#include "core/Math.hpp"

#include <SDL_opengl.h>

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

namespace nd {

struct PromptIcon {
    GLuint texture_id = 0;
    int width = 0;
    int height = 0;
    Vec2 uv_min{0.0f, 0.0f};
    Vec2 uv_max{1.0f, 1.0f};

    float aspect_ratio() const noexcept {
        return (height > 0) ? (static_cast<float>(width) / static_cast<float>(height)) : 1.0f;
    }

    int scaled_width(int target_height) const noexcept {
        if (height <= 0) return target_height;
        const float w = static_cast<float>(target_height) * aspect_ratio();
        const int iw = static_cast<int>(w + 0.5f);
        return (iw < 8) ? 8 : iw;
    }

    bool has_gl_texture() const noexcept { return texture_id != 0; }
    bool valid() const noexcept { return width > 0 && height > 0; }
};

class PromptAtlas {
public:
    PromptAtlas() = default;
    ~PromptAtlas();

    PromptAtlas(const PromptAtlas&) = delete;
    PromptAtlas& operator=(const PromptAtlas&) = delete;

    // Loads all 44 PNGs under prompts_dir (defaults to get_asset_path("prompts")).
    // Set create_gl_textures = false in headless unit tests without an OpenGL context.
    bool load_all(const std::filesystem::path& prompts_dir = {}, bool create_gl_textures = true);
    void unload();

    std::optional<PromptIcon> get_icon(std::string_view family, std::string_view token) const;
    bool has_icon(std::string_view family, std::string_view token) const;

    int loaded_file_count() const noexcept { return static_cast<int>(files_.size()); }
    bool is_loaded() const noexcept { return !files_.empty(); }

    static std::optional<std::string_view> resolve_token_filename(
        std::string_view family,
        std::string_view token
    );

private:
    // Keyed by "<family>/<filename>", e.g. "xbox/a.png"
    std::unordered_map<std::string, PromptIcon> files_;
    bool has_gl_ = false;
};

}  // namespace nd
