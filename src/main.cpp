// CARD dithering demo — C++ port of the old TurboC CARD512.C
//
// The CARD algorithm quantizes a grayscale image (Nf input levels) down to
// Ng output levels, working on 8x8 blocks. For each block it computes a
// target "cardinality" (scaled sum of the block) and then recursively splits
// the block in halves, distributing the cardinality proportionally to each
// half's mass, until reaching single pixels whose value is the remaining
// cardinality (0..Ng-1). This preserves the local average of the image.

#include <cstdint>
#include <cstdio>
#include <cmath>
#include <algorithm>
#include <string>
#include <vector>

#include <SDL3/SDL.h>
#include "imgui.h"
#include "imgui_impl_sdl3.h"
#include "imgui_impl_sdlrenderer3.h"

#ifndef ASSETS_DIR
#define ASSETS_DIR "assets"
#endif

namespace {

constexpr int kBlock = 8;   // BLOQUE in the original code

struct Dom {                //          Hx
    int Xi, Yi, Hx, Vy;     // (Xi,Yi) ____________
};                          //         |           |
                            //         |           | Vy
                            //         |___________|

struct QueueItem {
    Dom domain;
    int card;
};

// Card2: sum of pixel values inside the domain
int card2(const std::vector<uint8_t>& f, int w, const Dom& D)
{
    int sum = 0;
    for (int x = D.Xi; x < D.Xi + D.Hx; ++x)
        for (int y = D.Yi; y < D.Yi + D.Vy; ++y)
            sum += f[y * w + x];
    return sum;
}

// Card5: initial cardinality of a block, rescaled from Nf to Ng levels
int card5(const std::vector<uint8_t>& f, int w, const Dom& D, double p, int Ng, int Nf)
{
    int numElemD = D.Hx * D.Vy;
    double alfa = double(numElemD * (Ng - 1) + 1) / double(numElemD * (Nf - 1) + 1);
    int partEnt = int(std::floor(alfa * double(card2(f, w, D)) + p));
    int maxCardg = numElemD * (Ng - 1);
    return std::min(maxCardg, partEnt);
}

// Card6: share of CardD that belongs to sub-domain D1, proportional to its mass
int card6(const std::vector<uint8_t>& f, int w, const Dom& D, const Dom& D1,
          double p, int Ng, int cardD)
{
    int sumD = card2(f, w, D);
    if (sumD == 0)
        return 0;
    double partEntReal = std::floor(double(card2(f, w, D1)) * double(cardD) / double(sumD) + p);
    int maxCardg = D1.Hx * D1.Vy * (Ng - 1);
    return std::min(int(partEntReal), maxCardg);
}

// Particion: split a domain in two halves (vertically if square, else horizontally)
void particion(const Dom& D, Dom& D1, Dom& D2)
{
    if (D.Hx == D.Vy) {
        D1 = { D.Xi, D.Yi,            D.Hx, D.Vy / 2 };
        D2 = { D.Xi, D.Yi + D.Vy / 2, D.Hx, D.Vy / 2 };
    } else {
        D1 = { D.Xi,            D.Yi, D.Hx / 2, D.Vy };
        D2 = { D.Xi + D.Hx / 2, D.Yi, D.Hx / 2, D.Vy };
    }
}

// Full-image CARD dithering. Returns per-pixel levels expanded to 0..255.
std::vector<uint8_t> cardDither(const std::vector<uint8_t>& f, int w, int h,
                                int Nf, int Ng, double p)
{
    std::vector<uint8_t> g(size_t(w) * h, 0);
    std::vector<QueueItem> stack;
    stack.reserve(64);

    for (int by = 0; by < h; by += kBlock) {
        for (int bx = 0; bx < w; bx += kBlock) {
            Dom D = { bx, by, kBlock, kBlock };
            stack.push_back({ D, card5(f, w, D, p, Ng, Nf) });
            while (!stack.empty()) {
                QueueItem q = stack.back();
                stack.pop_back();
                if (q.domain.Hx * q.domain.Vy == 1) {
                    g[size_t(q.domain.Yi) * w + q.domain.Xi] = uint8_t(q.card);
                } else {
                    Dom S1, S2;
                    particion(q.domain, S1, S2);
                    int cardS1 = card6(f, w, q.domain, S1, p, Ng, q.card);
                    int cardS2 = q.card - cardS1;
                    int maxS2 = S2.Hx * S2.Vy * (Ng - 1);
                    if (cardS2 > maxS2) {
                        cardS2 = maxS2;
                        cardS1 = q.card - cardS2;
                    }
                    stack.push_back({ S1, cardS1 });
                    stack.push_back({ S2, cardS2 });
                }
            }
        }
    }

    // Expand levels 0..Ng-1 to the full 0..255 range for display
    // (the original wrote level*48 to the output .PIC file)
    for (uint8_t& v : g)
        v = uint8_t(std::lround(v * 255.0 / (Ng - 1)));
    return g;
}

// Load a BMP and return it as 8-bit grayscale
bool loadGrayscaleBMP(const char* path, std::vector<uint8_t>& gray, int& w, int& h)
{
    SDL_Surface* bmp = SDL_LoadBMP(path);
    if (!bmp)
        return false;
    SDL_Surface* rgba = SDL_ConvertSurface(bmp, SDL_PIXELFORMAT_RGBA32);
    SDL_DestroySurface(bmp);
    if (!rgba)
        return false;

    w = rgba->w;
    h = rgba->h;
    gray.resize(size_t(w) * h);
    for (int y = 0; y < h; ++y) {
        const uint8_t* row = static_cast<const uint8_t*>(rgba->pixels) + size_t(y) * rgba->pitch;
        for (int x = 0; x < w; ++x) {
            const uint8_t* px = row + size_t(x) * 4;
            gray[size_t(y) * w + x] =
                uint8_t(std::lround(0.299 * px[0] + 0.587 * px[1] + 0.114 * px[2]));
        }
    }
    SDL_DestroySurface(rgba);
    return true;
}

SDL_Texture* makeTexture(SDL_Renderer* ren, int w, int h)
{
    SDL_Texture* tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGBA32,
                                         SDL_TEXTUREACCESS_STATIC, w, h);
    if (tex)
        SDL_SetTextureScaleMode(tex, SDL_SCALEMODE_NEAREST);
    return tex;
}

void uploadGray(SDL_Texture* tex, const std::vector<uint8_t>& gray, int w, int h)
{
    std::vector<uint8_t> rgba(size_t(w) * h * 4);
    for (size_t i = 0; i < gray.size(); ++i) {
        rgba[i * 4 + 0] = gray[i];
        rgba[i * 4 + 1] = gray[i];
        rgba[i * 4 + 2] = gray[i];
        rgba[i * 4 + 3] = 255;
    }
    SDL_UpdateTexture(tex, nullptr, rgba.data(), w * 4);
}

} // namespace

int main(int, char**)
{
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }

    std::string imagePath = std::string(ASSETS_DIR) + "/lena512.bmp";
    std::vector<uint8_t> original;
    int imgW = 0, imgH = 0;
    if (!loadGrayscaleBMP(imagePath.c_str(), original, imgW, imgH)) {
        std::fprintf(stderr, "Cannot load %s: %s\n", imagePath.c_str(), SDL_GetError());
        return 1;
    }

    // Same defaults as the original input()
    const int Nf = 256;
    int Ng = 6;
    float p = 0.45f;
    std::vector<uint8_t> dithered = cardDither(original, imgW, imgH, Nf, Ng, double(p));

    SDL_Window* window = SDL_CreateWindow("CARD dithering demo",
                                          imgW * 2 + 60, imgH + 120,
                                          SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    SDL_Renderer* renderer = SDL_CreateRenderer(window, nullptr);
    if (!window || !renderer) {
        std::fprintf(stderr, "SDL window/renderer failed: %s\n", SDL_GetError());
        return 1;
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui::StyleColorsDark();
    ImGui_ImplSDL3_InitForSDLRenderer(window, renderer);
    ImGui_ImplSDLRenderer3_Init(renderer);

    SDL_Texture* texOriginal = makeTexture(renderer, imgW, imgH);
    SDL_Texture* texDithered = makeTexture(renderer, imgW, imgH);
    uploadGray(texOriginal, original, imgW, imgH);
    uploadGray(texDithered, dithered, imgW, imgH);

    bool done = false;
    while (!done) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            ImGui_ImplSDL3_ProcessEvent(&event);
            if (event.type == SDL_EVENT_QUIT)
                done = true;
        }
        if (SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED) {
            SDL_Delay(10);
            continue;
        }

        ImGui_ImplSDLRenderer3_NewFrame();
        ImGui_ImplSDL3_NewFrame();
        ImGui::NewFrame();

        const ImGuiViewport* vp = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(vp->WorkPos);
        ImGui::SetNextWindowSize(vp->WorkSize);
        ImGui::Begin("CARD", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings);

        bool changed = false;
        ImGui::SetNextItemWidth(200.0f);
        changed |= ImGui::SliderInt("Ng (output gray levels)", &Ng, 2, 32);
        ImGui::SameLine(0.0f, 30.0f);
        ImGui::SetNextItemWidth(200.0f);
        changed |= ImGui::SliderFloat("p (rounding parameter)", &p, 0.0f, 1.0f, "%.2f");
        if (changed) {
            dithered = cardDither(original, imgW, imgH, Nf, Ng, double(p));
            uploadGray(texDithered, dithered, imgW, imgH);
        }

        ImGui::Separator();
        ImVec2 imgSize{float(imgW), float(imgH)};
        ImGui::BeginGroup();
        ImGui::Text("Original (%d levels)", Nf);
        ImGui::Image((ImTextureID)(intptr_t)texOriginal, imgSize);
        ImGui::EndGroup();
        ImGui::SameLine(0.0f, 20.0f);
        ImGui::BeginGroup();
        ImGui::Text("CARD dithered (%d levels)", Ng);
        ImGui::Image((ImTextureID)(intptr_t)texDithered, imgSize);
        ImGui::EndGroup();

        ImGui::End();

        ImGui::Render();
        SDL_SetRenderDrawColor(renderer, 25, 25, 25, 255);
        SDL_RenderClear(renderer);
        ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), renderer);
        SDL_RenderPresent(renderer);
    }

    ImGui_ImplSDLRenderer3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();
    SDL_DestroyTexture(texOriginal);
    SDL_DestroyTexture(texDithered);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
