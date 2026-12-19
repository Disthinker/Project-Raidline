#include "vfx_town_survival.h"
#include "player_survival.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>

namespace {
constexpr int width = 640, height = 360;

float ease(float x) noexcept
{
    x = std::clamp(x, 0.F, 1.F);
    return x*x*(3.F-2.F*x);
}

// Same coefficients and sampling as the reviewed mask.a8. No asset I/O.
std::uint8_t coverage(int x, int y) noexcept
{
    const float u = (static_cast<float>(x)+.5F)/width;
    const float v = (static_cast<float>(y)+.5F)/height;
    const float a = ease((std::abs(2.F*u-1.F)-.72F)/.28F);
    const float b = ease((std::abs(2.F*v-1.F)-.66F)/.34F);
    return static_cast<std::uint8_t>(std::lround(255.F*(.86F*a+.68F*b-.54F*a*b)));
}

SDL_Texture *createEdge(SDL_Renderer *renderer)
{
    auto *surface = SDL_CreateSurface(width,height,SDL_PIXELFORMAT_RGBA32);
    if (!surface) return nullptr;
    for (int y=0; y<height; ++y) {
        auto *row = static_cast<std::uint8_t *>(surface->pixels)+y*surface->pitch;
        for (int x=0; x<width; ++x) {
            row[4*x]=12;
            row[4*x+1]=23;
            row[4*x+2]=29;
            row[4*x+3]=coverage(x,y);
        }
    }
    auto *result = SDL_CreateTextureFromSurface(renderer,surface);
    SDL_DestroySurface(surface);
    if (result && (!SDL_SetTextureBlendMode(result,SDL_BLENDMODE_BLEND) ||
                   !SDL_SetTextureScaleMode(result,SDL_SCALEMODE_NEAREST))) {
        SDL_DestroyTexture(result);
        return nullptr;
    }
    return result;
}
}

VfxTownSurvival::~VfxTownSurvival() { clear(); }

void VfxTownSurvival::clear() noexcept
{
    if (texture_) SDL_DestroyTexture(texture_);
    texture_=nullptr;
    owner_=nullptr;
    strain_=cycles_=0.F;
}

void VfxTownSurvival::update(float dt, const PlayerSurvival &state) noexcept
{
    if (!std::isfinite(dt) || dt<=0.F) return;
    const float stamina=static_cast<float>(state.stamina);
    const float target=std::isfinite(stamina) ? ease((30.F-stamina)/26.F) : 0.F;
    const float tau=target>strain_ ? .24F : .38F;
    strain_+=(target-strain_)*-std::expm1(-dt/tau);
    if (target==0.F && strain_<.008F) {
        strain_=cycles_=0.F;
        return;
    }
    cycles_+=dt*(.53F+.35F*strain_);
    cycles_-=std::floor(cycles_);
}

std::uint8_t VfxTownSurvival::opacity() const noexcept
{
    if (strain_==0.F) return 0;
    const float pulse=.5F-.5F*std::cos(6.283185307F*cycles_);
    return static_cast<std::uint8_t>(std::lround(strain_*(14.F+35.F*pulse)));
}

void VfxTownSurvival::draw(SDL_Renderer *renderer)
{
    const auto alpha=opacity();
    if (!renderer || !alpha || (owner_ && owner_!=renderer)) return;
    if (!texture_) {
        texture_=createEdge(renderer);
        if (!texture_) return;
        owner_=renderer;
    }
    constexpr SDL_FRect viewport{0.F,0.F,1280.F,720.F};
    if (SDL_SetTextureAlphaMod(texture_,alpha))
        SDL_RenderTexture(renderer,texture_,nullptr,&viewport);
}
