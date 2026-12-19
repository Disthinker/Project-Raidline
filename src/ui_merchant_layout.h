#pragma once

#include "ui_merchant_projection.h"
#include <SDL3/SDL.h>
#include <memory>

// Locally painted fallback for definitions without a published inventory image.
class UiMerchantIcons {
  public:
    UiMerchantIcons();
    ~UiMerchantIcons();
    UiMerchantIcons(const UiMerchantIcons &) = delete;
    UiMerchantIcons &operator=(const UiMerchantIcons &) = delete;
    bool init(SDL_Renderer *);
    void reset();
    void item(const UiMerchantItem &, SDL_FRect bounds);

  private:
    struct State;
    std::unique_ptr<State> state_;
};
