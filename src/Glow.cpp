#include "Glow.hpp"

#include <algorithm>
#include <thread>
#include <chrono>
#include <iostream>
#include <exception>

std::vector<uintptr_t> Glow::GetEntityPawns() {
    std::vector<uintptr_t> pawns;
    uintptr_t entity_list_base = static_cast<uintptr_t>(
        hijacking::read(clientBase + offsets::dwEntityList, sizeof(uintptr_t))
    );
    
    for (int i = 1; i < 64; ++i) {
        uintptr_t list_entry = static_cast<uintptr_t>(
            hijacking::read(entity_list_base + ((8 * (i & 0x7FFF) >> 9) + 16), sizeof(uintptr_t))
        );
        if (!list_entry) continue;

        uintptr_t entity_controller = static_cast<uintptr_t>(
            hijacking::read(list_entry + 112 * (i & 0x1FF), sizeof(uintptr_t))
        );
        if (!entity_controller) continue;

        int controller_pawn_handle = static_cast<int>(
            hijacking::read(entity_controller + offsets::m_hPlayerPawn, sizeof(int))
        );
        if (!controller_pawn_handle) continue;

        uintptr_t pawn_entry = static_cast<uintptr_t>(
            hijacking::read(entity_list_base + (0x8 * ((controller_pawn_handle & 0x7FFF) >> 9) + 16), sizeof(uintptr_t))
        );
        if (!pawn_entry) continue;

        uintptr_t entity_pawn = static_cast<uintptr_t>(
            hijacking::read(pawn_entry + 112 * (controller_pawn_handle & 0x1FF), sizeof(uintptr_t))
        );
        if (entity_pawn) {
            pawns.push_back(entity_pawn);
        }
    }
    return pawns;
}

uint32_t Glow::GetHealthColor(int health) {
    health = std::max(0, std::min(health, 100));
    int r = static_cast<int>(255 * (1.0f - health / 100.0f));
    int g = static_cast<int>(255 * (health / 100.0f));
    int b = 0;
    int a = 180;
    return (static_cast<uint32_t>(a) << 24) |
           (static_cast<uint32_t>(b) << 16) |
           (static_cast<uint32_t>(g) << 8)  |
           static_cast<uint32_t>(r);
}

Glow::Glow(uintptr_t client_dll_base, bool& enabled) : clientBase(client_dll_base) {
    while (enabled) {
        try {
            uintptr_t local_player = static_cast<uintptr_t>(
                hijacking::read(clientBase + offsets::dwLocalPlayerPawn, sizeof(uintptr_t))
            );
            if (!local_player) {
                continue;
            }

            int local_team = static_cast<int>(
                hijacking::read(local_player + offsets::m_iTeamNum, sizeof(int))
            );
            auto pawns = GetEntityPawns();

            for (uintptr_t entity_pawn : pawns) {
                if (!entity_pawn) continue;

                int life_state = static_cast<int>(
                    hijacking::read(entity_pawn + offsets::m_lifeState, sizeof(int))
                );
                if (life_state != 256) continue;

                int entity_team = static_cast<int>(
                    hijacking::read(entity_pawn + offsets::m_iTeamNum, sizeof(int))
                );
                if (entity_team == local_team) continue;

                int health = static_cast<int>(
                    hijacking::read(entity_pawn + offsets::m_iHealth, sizeof(int))
                );
                uint32_t color_argb = GetHealthColor(health);

                uintptr_t glow_ptr = entity_pawn + offsets::glow::m_Glow;
                hijacking::write(glow_ptr + offsets::glow::m_glowColorOverride, static_cast<uintptr_t>(color_argb), sizeof(uint32_t));
                hijacking::write(glow_ptr + offsets::glow::m_bGlowing, static_cast<uintptr_t>(true), sizeof(bool));
                hijacking::write(glow_ptr + offsets::glow::m_iGlowType, static_cast<uintptr_t>(4), sizeof(int));
            }
        } catch (const std::exception& e) {
            std::cerr << "ESP error: " << e.what() << std::endl;
        }

    }
}