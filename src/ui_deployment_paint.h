#pragma once

#include "ui_foundation.h"

#include <filesystem>
#include <memory>
#include <string_view>

// All coordinates are in the shared 1280 x 720 UI space. Reset before
// destroying the renderer. Text is already localized by the caller.
class UiDeploymentPaint {
  public:
    UiDeploymentPaint();
    ~UiDeploymentPaint();
    UiDeploymentPaint(const UiDeploymentPaint &) = delete;
    UiDeploymentPaint &operator=(const UiDeploymentPaint &) = delete;

    [[nodiscard]] bool init(SDL_Renderer *renderer, const std::filesystem::path &assetsRoot);
    void reset();
    void text(SDL_FRect box, std::string_view value, int size, SDL_Color color,
              UiTextAlign align = UiTextAlign::Left);
    void fill(SDL_FRect box, SDL_Color color);
    void edge(SDL_FRect box, SDL_Color color, int width = 1);
    void glyph(std::string_view kind, int cx, int cy, int size, SDL_Color color);
    void landmark(int index, int cx, int cy, SDL_Color color);
    void document(int index, int cx, int cy);
    void button(SDL_FRect box, std::string_view value, bool highlighted, bool enabled = true);
    void back(int x, int y, SDL_Color color);
    void tick(int cx, int cy, bool yes, bool hover);
    void slash(int x, int y, int count);

  private:
    struct State;
    std::unique_ptr<State> state_;
};
