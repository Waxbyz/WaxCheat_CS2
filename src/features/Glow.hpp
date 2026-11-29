#pragma once
#include "Memory.hpp"
#include "../Offsets.hpp"
#include <cstdint>
#include <vector>

class Glow {
private:
    uintptr_t clientBase;

    std::vector<uintptr_t> GetEntityPawns();
    uint32_t GetHealthColor(int health);

public:
    explicit Glow(uintptr_t client_dll_base);
    void Update();
};