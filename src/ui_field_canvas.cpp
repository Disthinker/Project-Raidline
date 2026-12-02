#include "ui_field_canvas.h"

#include <RmlUi/Core.h>
#include <RmlUi_Renderer_SDL.h>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <optional>
#include <string>
#include <utility>

namespace {
std::string utf8Path(const std::filesystem::path& path)
{
    const auto text = path.generic_u8string();
    return {text.begin(), text.end()};
}

// RmlUi's default file interface on Windows uses the active ANSI code page.
class FieldFiles final : public Rml::FileInterface {
public:
    Rml::FileHandle Open(const Rml::String& path) override
    {
#ifdef _WIN32
        auto* file = _wfopen(std::filesystem::u8path(path).c_str(), L"rb");
#else
        auto* file = std::fopen(path.c_str(), "rb");
#endif
        return reinterpret_cast<Rml::FileHandle>(file);
    }
    void Close(Rml::FileHandle file) override { std::fclose(reinterpret_cast<FILE*>(file)); }
    size_t Read(void* buffer, size_t size, Rml::FileHandle file) override
    {
        return std::fread(buffer, 1, size, reinterpret_cast<FILE*>(file));
    }
    bool Seek(Rml::FileHandle file, long offset, int origin) override
    {
        return std::fseek(reinterpret_cast<FILE*>(file), offset, origin) == 0;
    }
    size_t Tell(Rml::FileHandle file) override
    {
        const long position = std::ftell(reinterpret_cast<FILE*>(file));
        return position >= 0 ? static_cast<size_t>(position) : 0;
    }
};

bool loadFace(const std::filesystem::path& path, Rml::Style::FontWeight weight, int index = 0)
{
    std::error_code error;
    return std::filesystem::is_regular_file(path, error) &&
           Rml::LoadFontFace(utf8Path(path), "Field", Rml::Style::FontStyle::Normal, weight, false, index);
}

struct Runtime {
    FieldFiles files;
    bool initialized{};
    bool chineseFont{};

    bool initialize()
    {
        Rml::SetFileInterface(&files);
        initialized = Rml::Initialise();
        if (!initialized) {
            Rml::SetFileInterface(nullptr);
            return false;
        }
#ifdef _WIN32
        const char* windowsDir = std::getenv("WINDIR");
        const auto fonts = std::filesystem::path(windowsDir ? windowsDir : "C:/Windows") / "Fonts";
        chineseFont = loadFace(fonts / "msyh.ttc", Rml::Style::FontWeight::Normal);
        if (chineseFont) {
            loadFace(fonts / "msyhbd.ttc", Rml::Style::FontWeight::Bold);
            return true;
        }
        chineseFont = loadFace(fonts / "simsun.ttc", Rml::Style::FontWeight::Normal);
        return chineseFont || loadFace(fonts / "segoeui.ttf", Rml::Style::FontWeight::Normal);
#else
        const std::filesystem::path noto("/usr/share/fonts/opentype/noto");
        chineseFont = loadFace(noto / "NotoSansCJK-Regular.ttc", Rml::Style::FontWeight::Normal, 2);
        if (chineseFont) {
            loadFace(noto / "NotoSansCJK-Bold.ttc", Rml::Style::FontWeight::Bold, 2);
            return true;
        }
        chineseFont = loadFace("/usr/share/fonts/truetype/wqy/wqy-zenhei.ttc", Rml::Style::FontWeight::Normal);
        return chineseFont || loadFace("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", Rml::Style::FontWeight::Normal);
#endif
    }
    ~Runtime()
    {
        if (initialized) Rml::Shutdown();
    }
};

// RmlUi is process-wide. Each canvas still owns its renderer adapter, document, and context.
// SDL and the page are created and used on the game's main thread.
std::shared_ptr<Runtime> acquireRuntime()
{
    static std::weak_ptr<Runtime> existing;
    if (auto runtime = existing.lock()) return runtime;
    auto runtime = std::make_shared<Runtime>();
    if (!runtime->initialize()) return {};
    existing = runtime;
    return runtime;
}

class FieldRenderer final : public RenderInterface_SDL {
public:
    using RenderInterface_SDL::RenderInterface_SDL;
    bool textureError{};

    Rml::TextureHandle LoadTexture(Rml::Vector2i& size, const Rml::String& path) override
    {
        auto texture = RenderInterface_SDL::LoadTexture(size, path);
        if (!texture || !SDL_SetTextureScaleMode(reinterpret_cast<SDL_Texture*>(texture), SDL_SCALEMODE_NEAREST))
            textureError = true;
        return texture;
    }
};

constexpr std::array anchors{
    "stats", "detail", "equip", "slot-helmet", "slot-armor", "slot-rig", "slot-bag",
    "slot-primary", "slot-secondary", "slot-sidearm", "slot-melee", "ground-drop",
    "carried-clip", "rig-label", "rig-grid", "rig-summary", "bag-label", "bag-grid", "bag-summary",
    "stash-title", "stash-count", "stash-grid", "tab-returns", "tab-legacy", "locate", "return-view",
    "pager", "page-prev", "page-next", "page-status", "footer"
};
} // namespace

struct UiFieldCanvas::State {
    State(SDL_Renderer* native, std::shared_ptr<Runtime> owner) :
        runtime(std::move(owner)), renderer(native), backend(native) {}
    ~State()
    {
        if (context) {
            const std::string name = context->GetName();
            Rml::RemoveContext(name);
        }
        Rml::ReleaseRenderManagers();
    }
    std::shared_ptr<Runtime> runtime;
    SDL_Renderer* renderer;
    FieldRenderer backend;
    Rml::Context* context{};
    std::array<Rml::Element*, 4> labels{};
    std::map<std::string, SDL_FRect, std::less<>> rectangles;
    std::optional<bool> language;
};

UiFieldCanvas::UiFieldCanvas(std::unique_ptr<State> state) : state_(std::move(state)) {}
UiFieldCanvas::~UiFieldCanvas() = default;

std::unique_ptr<UiFieldCanvas> UiFieldCanvas::create(SDL_Renderer* renderer, const std::filesystem::path& assetsRoot)
{
    if (!renderer) return {};
    const auto directory = assetsRoot / "ui" / "field_kit";
    std::error_code error;
    for (auto name : {"field.rml", "field.rcss", "field-cloth.png"})
        if (!std::filesystem::is_regular_file(directory / name, error)) return {};

    auto runtime = acquireRuntime();
    if (!runtime) return {};
    auto state = std::make_unique<State>(renderer, std::move(runtime));
    const auto name = "field-" + std::to_string(reinterpret_cast<std::uintptr_t>(state.get()));
    state->context = Rml::CreateContext(name, {1280, 720}, &state->backend);
    if (!state->context) return {};
    auto* document = state->context->LoadDocument(utf8Path(directory / "field.rml"));
    if (!document) return {};
    document->Show();
    if (!state->context->Update() || state->backend.textureError) return {};

    constexpr std::array labelIds{"title", "location", "gear-heading", "carry-heading"};
    for (size_t i = 0; i < labelIds.size(); ++i) {
        state->labels[i] = document->GetElementById(labelIds[i]);
        if (!state->labels[i]) return {};
    }
    for (auto id : anchors) {
        auto* element = document->GetElementById(id);
        if (!element) return {};
        const auto position = element->GetAbsoluteOffset(Rml::BoxArea::Border);
        const auto size = element->GetBox().GetSize(Rml::BoxArea::Border);
        if (size.x <= 0 || size.y <= 0) return {};
        state->rectangles.emplace(id, SDL_FRect{position.x, position.y, size.x, size.y});
    }
    return std::unique_ptr<UiFieldCanvas>(new UiFieldCanvas(std::move(state)));
}

SDL_FRect UiFieldCanvas::bounds(std::string_view id) const
{
    const auto it = state_->rectangles.find(id);
    return it != state_->rectangles.end() ? it->second : SDL_FRect{};
}

bool UiFieldCanvas::draw(bool chinese)
{
    auto& s = *state_;
    if (s.backend.textureError || (chinese && !s.runtime->chineseFont)) return false;
    if (s.language != chinese) {
        for (auto* label : s.labels)
            label->SetInnerRML(label->GetAttribute<Rml::String>(chinese ? "data-zh" : "data-en", ""));
        s.language = chinese;
    }
    if (!s.context->Update()) return false;
    // Keep the game's logical presentation and render target. The sample BeginFrame clears both
    // the scene and viewport state, so the game owns the pass boundary.
    SDL_BlendMode oldBlend{};
    SDL_Rect oldClip{};
    const bool clipped = SDL_RenderClipEnabled(s.renderer);
    if (!SDL_GetRenderDrawBlendMode(s.renderer, &oldBlend) || !SDL_GetRenderClipRect(s.renderer, &oldClip))
        return false;
    const bool drawn = SDL_SetRenderClipRect(s.renderer, nullptr) &&
                       SDL_SetRenderDrawBlendMode(s.renderer, SDL_BLENDMODE_BLEND_PREMULTIPLIED) &&
                       s.context->Render();
    const bool restoredClip = SDL_SetRenderClipRect(s.renderer, clipped ? &oldClip : nullptr);
    const bool restoredBlend = SDL_SetRenderDrawBlendMode(s.renderer, oldBlend);
    return drawn && restoredClip && restoredBlend && !s.backend.textureError;
}
