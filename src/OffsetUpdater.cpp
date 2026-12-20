#include "OffsetUpdater.hpp"
#include "Offsets.hpp"
#include "Memory.hpp"

#include <Windows.h>
#include <winhttp.h>

#include <charconv>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace {
    constexpr const wchar_t* kGithubRawHost = L"raw.githubusercontent.com";
    constexpr const wchar_t* kOffsetsHppPath = L"/a2x/cs2-dumper/main/output/offsets.hpp";
    constexpr const wchar_t* kClientDllHppPath = L"/a2x/cs2-dumper/main/output/client_dll.hpp";

    bool isValidUserPtr(uintptr_t p) {
        return p >= 0x10000ULL && p <= 0x7FFFFFFFFFFFULL && (p & 0x3ULL) == 0;
    }

    bool httpGetHttps(const wchar_t* host, const wchar_t* path, std::string& outBody) {
        outBody.clear();
        HINTERNET hSession = WinHttpOpen(
            L"WaxCheat/2.0",
            WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
            WINHTTP_NO_PROXY_NAME,
            WINHTTP_NO_PROXY_BYPASS,
            0
        );
        if (!hSession) return false;

        WinHttpSetTimeouts(hSession, 4000, 4000, 4000, 5000);

        HINTERNET hConnect = WinHttpConnect(hSession, host, INTERNET_DEFAULT_HTTPS_PORT, 0);
        if (!hConnect) {
            WinHttpCloseHandle(hSession);
            return false;
        }

        HINTERNET hRequest = WinHttpOpenRequest(
            hConnect, L"GET", path, nullptr, WINHTTP_NO_REFERER,
            WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE
        );
        if (!hRequest) {
            WinHttpCloseHandle(hConnect);
            WinHttpCloseHandle(hSession);
            return false;
        }

        bool ok = false;
        if (WinHttpSendRequest(hRequest, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
            WinHttpReceiveResponse(hRequest, nullptr)) {
            DWORD statusCode = 0;
            DWORD statusSize = sizeof(statusCode);
            if (WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                    WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &statusSize, WINHTTP_NO_HEADER_INDEX) &&
                statusCode == 200) {
                DWORD avail = 0;
                while (WinHttpQueryDataAvailable(hRequest, &avail) && avail > 0) {
                    std::string chunk(avail, '\0');
                    DWORD read = 0;
                    if (!WinHttpReadData(hRequest, chunk.data(), avail, &read) || read == 0) break;
                    chunk.resize(read);
                    outBody.append(chunk);
                }
                ok = !outBody.empty();
            }
        }

        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return ok;
    }

    std::string_view trim(std::string_view sv) {
        while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\r' || sv.front() == '\n')) {
            sv.remove_prefix(1);
        }
        while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t' || sv.back() == '\r' || sv.back() == '\n')) {
            sv.remove_suffix(1);
        }
        return sv;
    }

    bool parseOffsetLiteral(std::string_view sv, std::ptrdiff_t& outVal) {
        sv = trim(sv);
        int base = 10;
        if (sv.size() > 2 && sv[0] == '0' && (sv[1] == 'x' || sv[1] == 'X')) {
            sv.remove_prefix(2);
            base = 16;
        }
        if (sv.empty()) return false;
        long long val = 0;
        auto [ptr, ec] = std::from_chars(sv.data(), sv.data() + sv.size(), val, base);
        if (ec != std::errc{} || ptr != sv.data() + sv.size()) return false;
        outVal = static_cast<std::ptrdiff_t>(val);
        return true;
    }

    std::string extractTimestamp(const std::string& text) {
        size_t nl1 = text.find('\n');
        if (nl1 == std::string::npos) return {};
        size_t nl2 = text.find('\n', nl1 + 1);
        std::string_view line2 = (nl2 == std::string::npos)
            ? std::string_view(text).substr(nl1 + 1)
            : std::string_view(text).substr(nl1 + 1, nl2 - nl1 - 1);
        line2 = trim(line2);
        if (line2.starts_with("//")) line2 = trim(line2.substr(2));
        return std::string(line2);
    }

    int parseNamespaceOffsets(
        const std::string& text,
        const std::unordered_map<std::string, std::ptrdiff_t*>& targets,
        std::string_view requiredParentNamespace
    ) {
        int updated = 0;
        std::vector<std::string> nsStack;
        size_t pos = 0;

        while (pos < text.size()) {
            size_t end = text.find('\n', pos);
            std::string_view line = (end == std::string::npos)
                ? std::string_view(text).substr(pos)
                : std::string_view(text).substr(pos, end - pos);
            pos = (end == std::string::npos) ? text.size() : (end + 1);

            line = trim(line);
            if (line.empty() || line.starts_with("//")) continue;

            if (line.starts_with("namespace ")) {
                std::string_view rest = trim(line.substr(10));
                size_t brace = rest.find('{');
                if (brace != std::string_view::npos) {
                    nsStack.emplace_back(trim(rest.substr(0, brace)));
                }
                continue;
            }

            if (line == "}") {
                if (!nsStack.empty()) nsStack.pop_back();
                continue;
            }

            constexpr std::string_view kPrefix = "constexpr std::ptrdiff_t ";
            if (!line.starts_with(kPrefix) || nsStack.empty()) continue;

            if (!requiredParentNamespace.empty()) {
                if (nsStack.size() < 2 || nsStack[nsStack.size() - 2] != requiredParentNamespace) {
                    continue;
                }
            }

            std::string_view rest = line.substr(kPrefix.size());
            size_t eq = rest.find('=');
            size_t semi = rest.find(';', eq == std::string_view::npos ? 0 : eq);
            if (eq == std::string_view::npos || semi == std::string_view::npos) continue;

            std::string_view fieldName = trim(rest.substr(0, eq));
            std::string_view valueText = trim(rest.substr(eq + 1, semi - eq - 1));

            std::ptrdiff_t parsed = 0;
            if (!parseOffsetLiteral(valueText, parsed)) continue;

            std::string key = nsStack.back() + "::" + std::string(fieldName);
            auto it = targets.find(key);
            if (it != targets.end() && it->second != nullptr) {
                *(it->second) = parsed;
                ++updated;
            }
        }

        return updated;
    }

    bool sigScanGlobals() {
        const uintptr_t clientBase = hijacking::getClientBase();
        const size_t clientSize = hijacking::getClientSize();
        if (!clientBase) return false;

        auto isLikelyHeapPtrGlobal = [&](std::ptrdiff_t rva) {
            uintptr_t val = hijacking::readScalar<uintptr_t>(clientBase + rva);
            if (val == 0) return true; // menu / not initialized yet
            if (val >= clientBase && clientSize > 0 && val < clientBase + clientSize) return false;
            return isValidUserPtr(val);
        };

        auto scanRip = [&](const char* pattern, int dispOffset, int len, std::ptrdiff_t& outOffset) {
            for (uintptr_t hit : hijacking::scanAll(pattern, 8)) {
                uintptr_t target = hijacking::resolveRip(hit, dispOffset, len);
                if (!target || target <= clientBase) continue;
                if (clientSize > 0 && target >= clientBase + clientSize) continue;
                std::ptrdiff_t rva = static_cast<std::ptrdiff_t>(target - clientBase);
                if (!isLikelyHeapPtrGlobal(rva)) continue;
                outOffset = rva;
                return true;
            }
            return false;
        };

        bool any = false;
        if (scanRip("48 89 0D ? ? ? ? E9 ? ? ? ? CC", 3, 7, offsets::dwEntityList) ||
            scanRip("48 8B 0D ? ? ? ? 48 89 7C 24 ? 8B FA C1 EB", 3, 7, offsets::dwEntityList) ||
            scanRip("48 8B 0D ? ? ? ? 8B D3 E8 ? ? ? ? 48 8B F0", 3, 7, offsets::dwEntityList)) {
            any = true;
        }
        if (scanRip("48 8B 05 ? ? ? ? 48 85 C0 74 ? 8B 88", 3, 7, offsets::dwLocalPlayerController) ||
            scanRip("48 8B 05 ? ? ? ? 48 8B C8 E8 ? ? ? ? 48 8B", 3, 7, offsets::dwLocalPlayerController)) {
            any = true;
        }
        hijacking::releaseScanCache();
        return any;
    }
}

bool offset_updater::UpdateAll() {
    const std::unordered_map<std::string, std::ptrdiff_t*> globalTargets = {
        {"client_dll::dwLocalPlayerPawn", &offsets::dwLocalPlayerPawn},
        {"client_dll::dwLocalPlayerController", &offsets::dwLocalPlayerController},
        {"client_dll::dwEntityList", &offsets::dwEntityList}
    };

    const std::unordered_map<std::string, std::ptrdiff_t*> schemaTargets = {
        {"C_BaseEntity::m_iTeamNum", &offsets::m_iTeamNum},
        {"C_BaseEntity::m_iHealth", &offsets::m_iHealth},
        {"C_BaseEntity::m_lifeState", &offsets::m_lifeState},
        {"C_BaseEntity::m_pGameSceneNode", &offsets::skinchanger::m_pGameSceneNode},
        {"CGameSceneNode::m_pChild", &offsets::skinchanger::m_pChildSceneNode},
        {"CGameSceneNode::m_pNextSibling", &offsets::skinchanger::m_pNextSiblingSceneNode},
        {"C_BaseEntity::m_nSubclassID", &offsets::skinchanger::m_nSubclassID},
        {"CCSPlayerController::m_hPlayerPawn", &offsets::m_hPlayerPawn},
        {"CBasePlayerController::m_hPawn", &offsets::skinchanger::m_hPawn},

        {"C_BaseModelEntity::m_Glow", &offsets::glow::m_Glow},
        {"CGlowProperty::m_bGlowing", &offsets::glow::m_bGlowing},
        {"CGlowProperty::m_glowColorOverride", &offsets::glow::m_glowColorOverride},
        {"CGlowProperty::m_iGlowType", &offsets::glow::m_iGlowType},

        {"C_CSPlayerPawnBase::m_flFlashDuration", &offsets::antiflash::m_flFlashDuration},

        {"C_BasePlayerPawn::m_pWeaponServices", &offsets::skinchanger::m_pWeaponServices},
        {"CPlayer_WeaponServices::m_hMyWeapons", &offsets::skinchanger::m_hMyWeapons},
        {"CPlayer_WeaponServices::m_hActiveWeapon", &offsets::skinchanger::m_hActiveWeapon},

        {"CSkeletonInstance::m_modelState", &offsets::skinchanger::m_modelState},
        {"CModelState::m_MeshGroupMask", &offsets::skinchanger::m_MeshGroupMask},
        {"CModelState::m_nBodyGroupChoices", &offsets::skinchanger::m_nBodyGroupChoices},

        {"C_EconEntity::m_AttributeManager", &offsets::skinchanger::m_AttributeManager},
        {"C_EconEntity::m_bAttributesInitialized", &offsets::skinchanger::m_bAttributesInitialized},
        {"C_EconEntity::m_OriginalOwnerXuidLow", &offsets::skinchanger::m_OriginalOwnerXuidLow},
        {"C_EconEntity::m_nFallbackPaintKit", &offsets::skinchanger::m_nFallbackPaintKit},
        {"C_EconEntity::m_nFallbackSeed", &offsets::skinchanger::m_nFallbackSeed},
        {"C_EconEntity::m_flFallbackWear", &offsets::skinchanger::m_flFallbackWear},
        {"C_EconEntity::m_nFallbackStatTrak", &offsets::skinchanger::m_nFallbackStatTrak},
        {"C_EconEntity::m_hViewmodelAttachment", &offsets::skinchanger::m_hViewmodelAttachment},
        {"C_EconEntity::m_bAttachmentDirty", &offsets::skinchanger::m_bAttachmentDirty},

        {"C_AttributeContainer::m_Item", &offsets::skinchanger::m_Item},
        {"C_EconItemView::m_AttributeList", &offsets::skinchanger::m_AttributeList},
        {"C_EconItemView::m_NetworkedDynamicAttributes", &offsets::skinchanger::m_NetworkedDynamicAttributes},
        {"C_EconItemView::m_bRestoreCustomMaterialAfterPrecache", &offsets::skinchanger::m_bRestoreCustomMaterialAfterPrecache},
        {"C_EconItemView::m_iItemDefinitionIndex", &offsets::skinchanger::m_iItemDefinitionIndex},
        {"C_EconItemView::m_iEntityQuality", &offsets::skinchanger::m_iEntityQuality},
        {"C_EconItemView::m_iItemID", &offsets::skinchanger::m_iItemID},
        {"C_EconItemView::m_iItemIDHigh", &offsets::skinchanger::m_iItemIDHigh},
        {"C_EconItemView::m_iItemIDLow", &offsets::skinchanger::m_iItemIDLow},
        {"C_EconItemView::m_iAccountID", &offsets::skinchanger::m_iAccountID},
        {"C_EconItemView::m_bInitialized", &offsets::skinchanger::m_bInitialized},
        {"C_EconItemView::m_bDisallowSOC", &offsets::skinchanger::m_bDisallowSOC},
        {"CAttributeList::m_Attributes", &offsets::skinchanger::m_Attributes},

        {"C_CSPlayerPawn::m_EconGloves", &offsets::skinchanger::m_EconGloves},
        {"C_CSPlayerPawn::m_bNeedToReApplyGloves", &offsets::skinchanger::m_bNeedToReApplyGloves},
        {"C_CSPlayerPawn::m_nEconGlovesChanged", &offsets::skinchanger::m_nEconGlovesChanged},
        {"C_CSPlayerPawn::m_hHudModelArms", &offsets::skinchanger::m_hHudModelArms}
    };

    std::string offsetsHpp;
    std::string clientDllHpp;
    int globalsUpdated = 0;
    int schemasUpdated = 0;

    if (httpGetHttps(kGithubRawHost, kOffsetsHppPath, offsetsHpp)) {
        globalsUpdated = parseNamespaceOffsets(offsetsHpp, globalTargets, "offsets");
        std::cout << "[+] [Offsets] offsets.hpp fetched (" << extractTimestamp(offsetsHpp)
                  << "), updated " << globalsUpdated << "/" << globalTargets.size() << ".\n";
    }
    if (httpGetHttps(kGithubRawHost, kClientDllHppPath, clientDllHpp)) {
        schemasUpdated = parseNamespaceOffsets(clientDllHpp, schemaTargets, "client_dll");
        std::cout << "[+] [Offsets] client_dll.hpp fetched (" << extractTimestamp(clientDllHpp)
                  << "), updated " << schemasUpdated << "/" << schemaTargets.size() << ".\n";
    }

    const bool sigOk = sigScanGlobals();
    if (sigOk) {
        std::cout << "[+] [Offsets] Live sig-scan: dwEntityList=0x" << std::hex
                  << offsets::dwEntityList << " dwLocalPlayerController=0x"
                  << offsets::dwLocalPlayerController << std::dec << "\n";
    }

    return globalsUpdated > 0 || schemasUpdated > 0 || sigOk;
}
