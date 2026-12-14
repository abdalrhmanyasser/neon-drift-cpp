#include <SDL.h>

namespace neon_drift {
const char* version_string() noexcept;
}

int main(int argc, char* argv[]) {
    (void)argc;
    (void)argv;
    (void)neon_drift::version_string();
    if (SDL_Init(0) != 0) {
        return 1;
    }
    SDL_Quit();
    return 0;
}
