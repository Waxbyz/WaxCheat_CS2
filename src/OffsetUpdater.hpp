#pragma once

namespace offset_updater {
    // Updates global and schema offsets from a2x/cs2-dumper (GitHub) with local sig-scan fallback.
    bool UpdateAll();
}
