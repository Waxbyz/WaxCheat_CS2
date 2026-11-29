#pragma once
#include "../offsets/client_dll.hpp"
#include "../offsets/offsets.hpp"

namespace offsets {
    inline std::ptrdiff_t dwLocalPlayerPawn = cs2_dumper::offsets::client_dll::dwLocalPlayerPawn;
    inline std::ptrdiff_t dwEntityList = cs2_dumper::offsets::client_dll::dwEntityList;

    inline std::ptrdiff_t m_iTeamNum = cs2_dumper::schemas::client_dll::C_BaseEntity::m_iTeamNum;
    inline std::ptrdiff_t m_iHealth = cs2_dumper::schemas::client_dll::C_BaseEntity::m_iHealth;
    inline std::ptrdiff_t m_hPlayerPawn = cs2_dumper::schemas::client_dll::CCSPlayerController::m_hPlayerPawn;
    inline std::ptrdiff_t m_lifeState = cs2_dumper::schemas::client_dll::C_BaseEntity::m_lifeState;

    namespace glow {
        inline std::ptrdiff_t m_Glow = cs2_dumper::schemas::client_dll::C_BaseModelEntity::m_Glow;
        inline std::ptrdiff_t m_bGlowing = cs2_dumper::schemas::client_dll::CGlowProperty::m_bGlowing;
        inline std::ptrdiff_t m_glowColorOverride = cs2_dumper::schemas::client_dll::CGlowProperty::m_glowColorOverride;
        inline std::ptrdiff_t m_iGlowType = cs2_dumper::schemas::client_dll::CGlowProperty::m_iGlowType;
    }

    namespace antiflash {
        inline std::ptrdiff_t m_flFlashDuration = cs2_dumper::schemas::client_dll::C_CSPlayerPawnBase::m_flFlashDuration;
    }
}
