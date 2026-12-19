#pragma once
#include <cstdint>

struct PlayerSurvival;
struct SDL_Renderer;
struct SDL_Texture;

// One instance per town presentation. Call clear before renderer teardown.
class VfxTownSurvival final
{
  public:
    VfxTownSurvival() = default;
    ~VfxTownSurvival();
    VfxTownSurvival(const VfxTownSurvival &) = delete;
    VfxTownSurvival &operator=(const VfxTownSurvival &) = delete;

    // Once per active simulation step. Skip or supply zero while paused.
    void update(float dt, const PlayerSurvival &state) noexcept;
    // Once after the final world composite, before reticle, UI and menus.
    void draw(SDL_Renderer *renderer);
    void clear() noexcept;
    [[nodiscard]] std::uint8_t opacity() const noexcept;

  private:
    SDL_Texture *texture_{};
    SDL_Renderer *owner_{};
    float strain_{};
    float cycles_{};
};
