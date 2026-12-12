#include "ui_field_canvas.h"
#include "ui_field_ledger.h"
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

float fieldKitFoldProgress(float current, bool opening, float dt) noexcept
{
    constexpr float speed = .6f;
    const float delta = std::max(dt, 0.f) * speed / (opening ? .22f : -.16f);
    const float p = current + delta;
    // Snap accumulated rounding errors at exact frame boundaries.
    return p < .00001f ? 0.f : p > .99999f ? 1.f : p;
}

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
    "location", "tray", "stats", "detail", "equip", "slot-helmet", "slot-armor", "slot-rig", "slot-bag",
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
    Rml::Element* warehouse{};
    bool showingWarehouse{true};
    bool showingRaid{};
    FieldLootKind material{};
    Texture loot;
    Texture sheet, scene, overlay, ledger, folio;
    SDL_Texture *output{};
    bool capturing{}, replayable{};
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

    state->warehouse = document->GetElementById("warehouse");
    if (!state->warehouse) return {};
    constexpr std::array labelIds{"title", "gear-heading", "carry-heading"};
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

void UiFieldCanvas::drawLoot(FieldLootKind kind)
{
    auto &s=*state_;
    const auto tray=bounds("tray");
    if (!s.loot.valid() || s.material!=kind) {
        const SDL_Rect rect{int(tray.x),int(tray.y),int(tray.w),int(tray.h)};
        s.loot=field_ledger::Artwork(rect).render(s.renderer,false,kind);
        s.material=kind;
    }
    if (s.loot.valid()) SDL_RenderTexture(s.renderer,s.loot.get(),nullptr,&tray);
    else {
        SDL_SetRenderDrawColor(s.renderer,44,43,39,255);
        SDL_RenderFillRect(s.renderer,&tray);
    }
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

bool UiFieldCanvas::draw(bool chinese, bool weapon, bool warehouse, bool raid)
{
    auto& s = *state_;
    if (s.backend.textureError || (chinese && !s.runtime->chineseFont)) return false;
    if (weapon != s.showingWeapon) {
        if (!s.weapon) return false;
        (weapon ? s.storage : s.weapon)->Hide();
        (weapon ? s.weapon : s.storage)->Show();
        s.showingWeapon = weapon;
    }
    if (!weapon && s.showingWarehouse != warehouse) {
        s.warehouse->SetProperty("display", warehouse ? "block" : "none");
        s.showingWarehouse = warehouse;
    }
    if (s.language != chinese || s.showingRaid != raid) {
        for (auto* label : s.labels)
            label->SetInnerRML(label->GetAttribute<Rml::String>(chinese ? "data-zh" : "data-en", ""));
        if (raid) s.labels.front()->SetInnerRML(chinese ? "随身背包" : "FIELD PACK");
        s.showingRaid = raid;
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
    if (drawn && !weapon) {
        if (!s.folio.valid()) s.folio=field_ledger::makeFolio(s.renderer);
        const SDL_FRect cloth{0,85,811,580};
        if (s.folio.valid()) SDL_RenderTexture(s.renderer,s.folio.get(),nullptr,&cloth);
    }
    if (drawn && !weapon && warehouse) {
        if (!s.ledger.valid()) s.ledger=field_ledger::makeBacking(s.renderer);
        const auto board=bounds("tray");
        if (s.ledger.valid()) SDL_RenderTexture(s.renderer,s.ledger.get(),nullptr,&board);
        else {
            SDL_SetRenderDrawColor(s.renderer,48,46,41,255);
            SDL_RenderFillRect(s.renderer,&board);
        }
    }
    const bool restoredClip = SDL_SetRenderClipRect(s.renderer, clipped ? &oldClip : nullptr);
    const bool restoredBlend = SDL_SetRenderDrawBlendMode(s.renderer, oldBlend);
    return drawn && restoredClip && restoredBlend && !s.backend.textureError;
}

namespace {
// The edge rolls away above the sheet. Its shadows and seams move on the
// logical pixel grid, while the contents below it remain at their final size.
void drawCanvasRoll(SDL_Renderer *renderer, float y, float width)
{
    auto band = [&](float x, float dy, float w, float h, SDL_Color c) {
        const SDL_FRect r{x, y + dy, w, h};
        SDL_SetRenderDrawColor(renderer,c.r,c.g,c.b,c.a);
        SDL_RenderFillRect(renderer,&r);
    };
    SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_BLEND);
    band(0,24,width,16,{7,8,10,84});
    band(0,24,width,10,{7,8,10,128});
    band(0,0,width,30,{16,16,18,255});
    band(0,2,width-2,22,{56,49,46,255});
    band(0,4,width-4,14,{87,74,64,255});
    band(0,6,width-4,4,{119,100,80,255});
    band(0,12,width-4,4,{77,68,60,255});
    band(0,22,width-2,4,{35,32,32,255});
    // The stitch line winds around the cylinder as it turns.
    const float seam=4.f + std::fmod(y+64.f, 72.f)/4.f;
    band(0,seam,width-4,2,{28,26,26,175});
    for (int x=4;x<width-10;x+=12)
        band(float(x),seam,6,1,{193,164,125,218});
    // A faded red pull and two reinforced webbing loops with brass snaps.
    band(94,12,46,26,{34,23,22,255});
    band(96,12,42,24,{131,55,50,255});
    band(96,12,42,5,{170,76,65,255});
    band(102,30,30,2,{202,128,100,255});
    for (float x : {46.f, width-78.f}) {
        band(x-3,0,36,32,{24,24,24,255});
        band(x,0,30,30,{65,66,59,255});
        band(x,4,30,8,{105,104,87,255});
        band(x+3,1,2,27,{44,44,39,255});
        band(x+25,1,2,27,{44,44,39,255});
        band(x+9,9,12,12,{28,26,23,255});
        band(x+11,10,8,8,{164,136,86,255});
        band(x+11,10,6,3,{215,183,122,255});
    }
}
} // namespace

namespace {
// Render at output resolution so grid lines and glyphs never rescale in flight.
bool prepareLayer(SDL_Renderer *renderer, Texture &layer, int w, int h) {
    if (layer.valid() && layer.get()->w==w && layer.get()->h==h) return true;
    Texture next{SDL_CreateTexture(renderer,SDL_PIXELFORMAT_RGBA8888,SDL_TEXTUREACCESS_TARGET,w,h)};
    if (!next.valid() || !SDL_SetTextureScaleMode(next.get(),SDL_SCALEMODE_NEAREST) ||
        !SDL_SetTextureBlendMode(next.get(),SDL_BLENDMODE_BLEND_PREMULTIPLIED)) return false;
    layer=std::move(next);
    return true;
}

bool startLayer(SDL_Renderer *r, Texture &layer) {
    return SDL_SetRenderTarget(r,layer.get()) &&
        SDL_SetRenderLogicalPresentation(r,1280,720,SDL_LOGICAL_PRESENTATION_STRETCH) &&
        SDL_SetRenderDrawColor(r,0,0,0,0) && SDL_RenderClear(r);
}

bool compositeSheet(SDL_Renderer *r, SDL_Texture *page, float progress, float edge) {
    if (progress<=0.f) return true;
    const SDL_FRect full{0,0,1280,720};
    if (progress>=1.f) return SDL_RenderTexture(r,page,nullptr,&full);
    const float ease=progress*progress*(3.f-2.f*progress);
    const float sx=page->w/1280.f, sy=page->h/720.f;
    const float y=std::round((720.f-760.f*ease)*sy)/sy;
    const float cut=std::clamp(y+16.f,0.f,720.f);
    const auto section=[&](float x1,float y1,float x2,float y2,float alpha) {
        if (y1>=y2 || alpha<=0) return true;
        const float l=std::round(x1*sx), t=std::round(y1*sy);
        const SDL_FRect src{l,t,std::round(x2*sx)-l,std::round(y2*sy)-t};
        const SDL_FRect dst{l/sx,t/sy,src.w/sx,src.h/sy};
        const auto a=static_cast<Uint8>(std::round(255.f*std::min(alpha,1.f)));
        // The sheet uses premultiplied alpha, including the shaded seams.
        SDL_SetTextureColorMod(page,a,a,a);
        SDL_SetTextureAlphaMod(page,a);
        return SDL_RenderTexture(r,page,&src,&dst);
    };
    // The rigid ledger stays flat. Only the canvas winds around the roller.
    const bool drawn=section(0,cut,edge,720,1) &&
        section(edge,cut,1280,85,1) &&
        section(edge,85,1280,665,std::min(1.f,ease*1.85f)) &&
        section(edge,std::max(cut,665.f),1280,720,1);
    SDL_SetTextureColorMod(page,255,255,255);
    SDL_SetTextureAlphaMod(page,255);
    drawCanvasRoll(r,y,edge);
    SDL_SetRenderDrawBlendMode(r,SDL_BLENDMODE_NONE);
    return drawn;
}
} // namespace

bool UiFieldCanvas::beginFoldFrame()
{
    auto &s=*state_;
    s.replayable=false;
    SDL_FRect output{};
    if (!SDL_GetRenderLogicalPresentationRect(s.renderer,&output)) return false;
    const int w=int(std::round(output.w)), h=int(std::round(output.h));
    if (w<=0 || h<=0 || !prepareLayer(s.renderer,s.scene,w,h) ||
        !prepareLayer(s.renderer,s.overlay,w,h)) return false;
    s.output=SDL_GetRenderTarget(s.renderer);
    s.capturing=startLayer(s.renderer,s.scene);
    if (!s.capturing) SDL_SetRenderTarget(s.renderer,s.output);
    return s.capturing;
}

bool UiFieldCanvas::endFoldFrame(float progress)
{
    auto &s=*state_;
    s.capturing=false;
    if (!SDL_SetRenderTarget(s.renderer,s.output)) return false;
    if (!s.replayable) {
        // No field page this tick (e.g. a save barrier replaced it).
        SDL_RenderTexture(s.renderer,s.scene.get(),nullptr,nullptr);
        return false;
    }
    return replayFold(progress);
}

bool UiFieldCanvas::replayFold(float progress)
{
    auto &s=*state_;
    if (!s.replayable || SDL_GetRenderTarget(s.renderer)!=s.output) return false;
    SDL_SetRenderDrawColor(s.renderer,0,0,0,255);
    const SDL_FRect full{0,0,1280,720};
    return SDL_RenderClear(s.renderer) &&
           SDL_RenderTexture(s.renderer,s.scene.get(),nullptr,&full) &&
           compositeSheet(s.renderer,s.sheet.get(),progress,bounds("tray").x) &&
           SDL_RenderTexture(s.renderer,s.overlay.get(),nullptr,&full);
}

bool UiFieldCanvas::drawSheet(bool chinese, bool warehouse, float progress,
                              const std::function<void()> &paintContents, bool raid)
{
    auto &s=*state_;
    auto *r=s.renderer;
    const auto paint=[&] {
        if (!draw(chinese,false,warehouse,raid)) return false;
        paintContents();
        return true;
    };
    if (progress>=1.f) return paint();
    if (progress<=0.f) return true;
    SDL_FRect output{};
    if (!SDL_GetRenderLogicalPresentationRect(r,&output)) return paint();
    const int w=int(std::round(output.w)), h=int(std::round(output.h));
    if (w<=0 || h<=0 || !prepareLayer(r,s.sheet,w,h)) return paint();
    auto *previous=SDL_GetRenderTarget(r);
    const bool ready=startLayer(r,s.sheet);
    const bool drawn=ready && paint();
    if (!SDL_SetRenderTarget(r,previous)) return false;
    if (!ready) return paint();
    if (!drawn) return false;
    if (s.capturing && previous==s.scene.get()) {
        // Capture any subsequent notifications above the sheet exactly once.
        s.replayable=startLayer(r,s.overlay);
        if (s.replayable) return true;
        if (!SDL_SetRenderTarget(r,previous)) return false;
    }
    return compositeSheet(r,s.sheet.get(),progress,bounds("tray").x) || paint();
}
