#include "AntiFlash.hpp"
#include <cstdint>
#include <cstring>
#include <iostream>

AntiFlash::AntiFlash(uintptr_t client_dll_base)
    : clientBase(client_dll_base) {}

void AntiFlash::Update() {
    try {
        uintptr_t local_player = static_cast<uintptr_t>(
            hijacking::read(clientBase + offsets::dwLocalPlayerPawn, sizeof(uintptr_t))
        );

        if (local_player < 0x10000 || local_player > 0x7FFFFFFFFFFF) {
            return;
        }

        uint32_t raw_flash = static_cast<uint32_t>(
            hijacking::read(local_player + offsets::antiflash::m_flFlashDuration, sizeof(float))
        );

        float flash_duration = 0.0f;
        std::memcpy(&flash_duration, &raw_flash, sizeof(float));

        if (flash_duration > 0.0f && flash_duration <= 10.0f) {
            float target_flash = 0.0f;
            uint32_t raw_target = 0;
            std::memcpy(&raw_target, &target_flash, sizeof(float));

            hijacking::write(
                local_player + offsets::antiflash::m_flFlashDuration,
                static_cast<uintptr_t>(raw_target),
                sizeof(float)
            );
        }
    } catch (const std::exception& e) {
        std::cerr << "AntiFlash error: " << e.what() << std::endl;
    }
}