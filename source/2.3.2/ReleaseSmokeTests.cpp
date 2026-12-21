#include "PCH.h"
#include "Profiles.h"
#include "NativeOptics.h"
#include <cmath>
#include <iostream>

int main(int argc, char** argv) {
    try {
        if (argc < 2 || argc > 3) return 2;
        const std::filesystem::path root = argv[1];
        const auto settings = nuka::LoadSettings(root);
        const auto drinks = nuka::LoadDrinks(root, settings, nuka::LoadTuning(root));
        for (const auto* name : {"DynamicBottleLiquids:molotovcocktail",
                                 "DynamicBottleLiquids:molotovcocktailprojectile"}) {
            const auto* bottle = nuka::FindProfile(drinks, name, 444, 1908);
            if (!bottle || bottle->empty || std::abs(bottle->settings.fill - .68f) > .00001f) {
                throw std::runtime_error(std::string("Missing or incorrect Molotov profile ") + name);
            }
        }
        if (argc == 3) {
            Microsoft::WRL::ComPtr<ID3D11Device> device;
            if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0,
                    D3D11_SDK_VERSION, &device, nullptr, nullptr))) {
                throw std::runtime_error("Could not initialize the Direct3D test device");
            }
            nuka::Native().Initialize(device.Get(), argv[2]);
        }
        std::cout << "PASS " << drinks.size() << " profiles including both Molotov meshes";
        if (argc == 3) std::cout << " and Direct3D initialized with the packaged shaders";
        std::cout << '\n';
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
