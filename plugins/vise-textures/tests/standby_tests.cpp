#include "runtime.hpp"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>

#include <atomic>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace {
std::atomic<int> factory_calls{0};
HRESULT factory(const GUID*, void**)
{
    ++factory_calls;
    return E_FAIL;
}
}

int main(int argc, char** argv)
{
    namespace fs = std::filesystem;
    if (argc != 2)
        return 1;
    const fs::path root = fs::path(argv[1]) / std::to_string(GetCurrentProcessId());
    const fs::path runner = root / "runner";
    const fs::path textures = runner / "mods" / "textures";
    fs::create_directories(textures);
    fs::create_directories(root / "game" / "data" / "ttdb");

    // Only the import page is committed. A stray game-image scan faults, while
    // a stray DS worker can be observed through the factory and import slot.
    constexpr std::size_t image_size = 0x0B06D000u;
    constexpr std::size_t import_rva = 0x6793FB8u;
    auto* image = static_cast<unsigned char*>(VirtualAlloc(nullptr, image_size, MEM_RESERVE, PAGE_NOACCESS));
    if (!image || !VirtualAlloc(image + (import_rva & ~std::size_t{4095}), 4096u, MEM_COMMIT, PAGE_READWRITE))
        return 1;
    auto** slot = reinterpret_cast<void**>(image + import_rva);
    *slot = reinterpret_cast<void*>(&factory);
    vise_textures::TargetImage target{true, reinterpret_cast<std::uintptr_t>(image),
                                      image_size, 0x6AF783D4u, "1.0.2.1"};
    int failures = 0;
    // Scenarios 4 and 5 repeat 3 with a native-mode program (sections appended to the
    // stock image: accepted) and with a truncated image (refused before any game data).
    for (int scenario = 0; scenario < 6; ++scenario) {
        if (scenario >= 4)
            target.image_size = scenario == 4 ? image_size + 0x3000u : image_size - 0x1000u;
        if (scenario == 1) {
            std::ofstream invalid(textures / "broken.dgtex", std::ios::binary);
            invalid << "invalid texture";
        } else if (scenario == 2) {
            fs::remove(textures / "broken.dgtex");
            fs::remove(textures);
        }
        fs::path active_runner = runner;
        if (scenario >= 3) {
            // VODKA lives in LocalAppData with stock data on a separate path.
            active_runner = root / "Local" / "VODKA";
            fs::create_directories(active_runner / "mods" / "textures");
            std::ofstream(active_runner / "mods" / "textures" / "broken.dgtex") << "invalid";
            fs::create_directories(root / "app.skuza.vodka");
            std::ofstream config(root / "app.skuza.vodka" / "launcher-config.json");
            config << R"({"paths":{"gameDir":")" << (root / "game").generic_string() << R"("}})";
            config.close();
            if (!config || !SetEnvironmentVariableW(L"APPDATA", root.c_str())) return 1;
            SetEnvironmentVariableW(L"VISE_GAME_DIR", nullptr);
        }
        vise_textures::start(active_runner, target);
        vise_textures::tick();
        Sleep(30);
        vise_textures::stop();
        vise_textures::stop();
        std::vector<std::string> logs;
        vise_textures::drain_logs(logs);
        bool standby = false;
        bool game_data = false;
        for (const auto& line : logs) {
            standby = standby || line.find(scenario == 5 ? "only known for GTA VI 1.0.2.1" : (scenario == 1 || scenario >= 3) ? "no texture files" : "standby: no .dgtex") != std::string::npos;
            game_data = game_data || line.find("game folder:") != std::string::npos;
        }
        if (!standby || (game_data != (scenario == 1 || scenario == 3 || scenario == 4)) || factory_calls != 0 ||
            *slot != reinterpret_cast<void*>(&factory))
            ++failures;
    }
    VirtualFree(image, 0, MEM_RELEASE);
    fs::remove_all(root);
    if (failures != 0)
        std::fprintf(stderr, "texture standby: %d failures\n", failures);
    return failures == 0 ? 0 : 1;
}
