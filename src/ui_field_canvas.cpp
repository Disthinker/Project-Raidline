#include "ui_field_canvas.h"
#include "ui_pixel_font.h"
#include "item_definition.h"
#include <algorithm>
#include <cmath>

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
#include <vector>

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

    bool initialize(const std::filesystem::path& assetsRoot)
    {
        Rml::SetFileInterface(&files);
        initialized = Rml::Initialise();
        if (!initialized) {
            Rml::SetFileInterface(nullptr);
            return false;
        }
        chineseFont = loadFace(assetsRoot / UiPixelFont::asset, Rml::Style::FontWeight::Normal);
        return chineseFont;
    }
    ~Runtime()
    {
        if (initialized) Rml::Shutdown();
    }
};

// RmlUi is process-wide. Each canvas still owns its renderer adapter, document, and context.
// SDL and the page are created and used on the game's main thread.
std::shared_ptr<Runtime> acquireRuntime(const std::filesystem::path& assetsRoot)
{
    static std::weak_ptr<Runtime> existing;
    if (auto runtime = existing.lock()) return runtime;
    auto runtime = std::make_shared<Runtime>();
    if (!runtime->initialize(assetsRoot)) return {};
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
    Texture slotGuides;
    Rml::Context* context{};
    std::vector<Rml::Element*> labels;
    Rml::ElementDocument *storage{}, *weapon{};
    bool showingWeapon{};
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

    auto runtime = acquireRuntime(assetsRoot);
    if (!runtime) return {};
    auto state = std::make_unique<State>(renderer, std::move(runtime));
    const auto name = "field-" + std::to_string(reinterpret_cast<std::uintptr_t>(state.get()));
    state->slotGuides = loadInventoryTexture(renderer,directory / "slot-guides.png");
    if (!state->slotGuides.valid()) return {};
    SDL_SetTextureScaleMode(state->slotGuides.get(),SDL_SCALEMODE_NEAREST);
    state->context = Rml::CreateContext(name, {1280, 720}, &state->backend);
    if (!state->context) return {};
    auto* document = state->context->LoadDocument(utf8Path(directory / "field.rml"));
    if (!document) return {};
    document->Show();
    if (!state->context->Update() || state->backend.textureError) return {};

    constexpr std::array labelIds{"title", "location", "gear-heading", "carry-heading"};
    state->storage = document;
    for (auto id : labelIds) {
        auto* label = document->GetElementById(id);
        if (!label) return {};
        state->labels.push_back(label);
    }
    const auto remember = [&](Rml::ElementDocument* page, const auto& ids) {
        for (auto id : ids) {
            auto* element = page->GetElementById(id);
            if (!element) return false;
            const auto pos = element->GetAbsoluteOffset(Rml::BoxArea::Border);
            const auto size = element->GetBox().GetSize(Rml::BoxArea::Border);
            if (size.x <= 0 || size.y <= 0) return false;
            state->rectangles.emplace(id, SDL_FRect{pos.x, pos.y, size.x, size.y});
        }
        return true;
    };
    if (!remember(document, anchors)) return {};
    if (auto* weapon = state->context->LoadDocument(utf8Path(directory / "weapon.rml"))) {
        constexpr std::array weaponAnchors{"w-back", "w-picture", "w-picture-powered", "w-title", "w-count", "w-top", "w-bottom", "w-left", "w-right", "w-top-open", "w-bottom-open", "w-left-open", "w-right-open", "w-power", "w-metrics", "w-drop", "w-remove", "w-cell", "w-prev", "w-next", "w-page", "w-feedback"};
        document->Hide();
        weapon->Show();
        auto* heading = weapon->GetElementById("weapon-heading");
        if (state->context->Update() && heading && remember(weapon, weaponAnchors)) {
            state->weapon = weapon;
            state->labels.push_back(heading);
        }
        weapon->Hide();
        document->Show();
    }
    return std::unique_ptr<UiFieldCanvas>(new UiFieldCanvas(std::move(state)));
}

SDL_FRect UiFieldCanvas::bounds(std::string_view id) const
{
    const auto it = state_->rectangles.find(id);
    return it != state_->rectangles.end() ? it->second : SDL_FRect{};
}

void UiFieldCanvas::drawSlotGuide(EquipmentSlotKind slot, SDL_FRect area, SDL_Color tint) const
{
    int column{};
    switch (slot) {
    case EquipmentSlotKind::Helmet: column=0; break;
    case EquipmentSlotKind::BodyArmor: column=1; break;
    case EquipmentSlotKind::ChestRig: column=2; break;
    case EquipmentSlotKind::Backpack: column=3; break;
    case EquipmentSlotKind::PrimaryWeapon:
    case EquipmentSlotKind::SecondaryWeapon: column=4; break;
    case EquipmentSlotKind::Sidearm: column=5; break;
    case EquipmentSlotKind::QuickMelee: column=6; break;
    }
    const SDL_FRect src{40.f*column,0,40,18};
    const float scale=std::max(1.f,std::floor(std::min(area.w/src.w,area.h/src.h)));
    const float w=src.w*scale, h=src.h*scale;
    const SDL_FRect dst{std::round(area.x+(area.w-w)/2),std::round(area.y+(area.h-h)/2),w,h};
    auto* atlas=state_->slotGuides.get();
    SDL_SetTextureColorMod(atlas,tint.r,tint.g,tint.b);
    SDL_RenderTexture(state_->renderer,atlas,&src,&dst);
}

bool UiFieldCanvas::hasWeaponPage() const { return state_->weapon != nullptr; }

bool UiFieldCanvas::draw(bool chinese, bool weapon)
{
    auto& s = *state_;
    if (s.backend.textureError || (chinese && !s.runtime->chineseFont)) return false;
    if (weapon != s.showingWeapon) {
        if (!s.weapon) return false;
        (weapon ? s.storage : s.weapon)->Hide();
        (weapon ? s.weapon : s.storage)->Show();
        s.showingWeapon = weapon;
    }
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
