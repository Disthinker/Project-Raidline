#pragma once

#include <SDL3/SDL.h>
#include <memory>

enum class UiMerchantGlyph { All, Medical, Tools, Ammo, Gear, Parts, Bag, Stash, Cash, Close };

// Cached decoration only. Inventory geometry and pointer ownership belong to the layout.
class UiMerchantPaint {
  public:
    UiMerchantPaint();
    ~UiMerchantPaint();
    UiMerchantPaint(const UiMerchantPaint &) = delete;
    UiMerchantPaint &operator=(const UiMerchantPaint &) = delete;
    bool init(SDL_Renderer *);
    void reset();
    bool background(bool stash, int cols, int rows);
    void portrait(bool blackMarket, int x, int y);
    void glyph(UiMerchantGlyph, int cx, int cy, SDL_Color color);

  private:
    struct State;
    std::unique_ptr<State> state_;
};
