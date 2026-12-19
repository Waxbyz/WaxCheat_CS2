#include "Glow.hpp"

#include <algorithm>
#include <iostream>
#include <exception>

std::vector<uintptr_t> Glow::GetEntityPawns() {
    std::vector<uintptr_t> pawns;
    uintptr_t local_player = static_cast<uintptr_t>(
        hijacking::read(clientBase + offsets::dwLocalPlayerPawn, sizeof(uintptr_t))
    );
    if (local_player < 0x10000 || local_player > 0x7FFFFFFFFFFF) return pawns;

    uintptr_t ident = static_cast<uintptr_t>(
        hijacking::read(local_player + 0x10, sizeof(uintptr_t))
    );
    if (ident < 0x10000 || ident > 0x7FFFFFFFFFFF) return pawns;

    uint32_t local_handle = static_cast<uint32_t>(
        hijacking::read(ident + 0x10, sizeof(uint32_t))
    );
    uint32_t local_idx = local_handle & 0x7FFFu;
    if (local_idx >= 512) return pawns;

    uintptr_t chunk0 = ident - 112ULL * local_idx;

    for (int i = 1; i < 64; ++i) {
        uintptr_t entity_controller = static_cast<uintptr_t>(
            hijacking::read(chunk0 + 112ULL * static_cast<uintptr_t>(i), sizeof(uintptr_t))
        );
        if (entity_controller < 0x10000 || entity_controller > 0x7FFFFFFFFFFF) continue;

        uint32_t controller_pawn_handle = static_cast<uint32_t>(
            hijacking::read(entity_controller + offsets::m_hPlayerPawn, sizeof(uint32_t))
        );
        if (!controller_pawn_handle || controller_pawn_handle == 0xFFFFFFFFu) continue;

        uint32_t pawn_idx = controller_pawn_handle & 0x7FFFu;
        if (pawn_idx >= 512) continue;

        uintptr_t entity_pawn = static_cast<uintptr_t>(
            hijacking::read(chunk0 + 112ULL * pawn_idx, sizeof(uintptr_t))
        );
        if (entity_pawn >= 0x10000 && entity_pawn <= 0x7FFFFFFFFFFF) {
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

Glow::Glow(uintptr_t client_dll_base) : clientBase(client_dll_base) {}

void Glow::Update() {
    try {
        uintptr_t local_player = static_cast<uintptr_t>(
            hijacking::read(clientBase + offsets::dwLocalPlayerPawn, sizeof(uintptr_t))
        );
        if (!local_player) {
            return;
        }

        int local_team = static_cast<int>(
            hijacking::read(local_player + offsets::m_iTeamNum, sizeof(int))
        );
        auto pawns = GetEntityPawns();

        for (uintptr_t entity_pawn : pawns) {
            if (!entity_pawn) continue;

            uint8_t life_state = static_cast<uint8_t>(
                hijacking::read(entity_pawn + offsets::m_lifeState, sizeof(uint8_t))
            );
            if (life_state != 0) continue;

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
            hijacking::write(glow_ptr + offsets::glow::m_bGlowing, static_cast<uintptr_t>(1), sizeof(bool));
            hijacking::write(glow_ptr + offsets::glow::m_iGlowType, static_cast<uintptr_t>(3), sizeof(int));
        }
    } catch (const std::exception& e) {
        std::cerr << "ESP error: " << e.what() << std::endl;
    }
}