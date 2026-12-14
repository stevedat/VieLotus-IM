// SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial
// Copyright (c) 2026 Trần Phát Đạt (Steve Dat)
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif

#include "WinUpdater.h"
#include "TsfGameGuardLogic.h"

#include <windows.h>
#include <winhttp.h>
#include <bcrypt.h>
#include <shellapi.h>
#include <cstdio>
#include <cstring>
#include <vector>

#ifndef WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY
#define WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY 4
#endif
#ifndef WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2
#define WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 0x00000800
#endif
#ifndef WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3
#define WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3 0x00002000
#endif
#ifndef BCRYPT_SHA256_ALGORITHM
#define BCRYPT_SHA256_ALGORITHM L"SHA256"
#endif
#ifndef BCRYPT_OBJECT_LENGTH
#define BCRYPT_OBJECT_LENGTH L"ObjectLength"
#endif
#ifndef BCRYPT_HASH_LENGTH
#define BCRYPT_HASH_LENGTH L"HashDigestLength"
#endif

namespace vielotus_win_updater {

std::wstring Utf8ToWideString(const std::string &utf8) {
    if (utf8.empty()) return L"";
    int needed = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (needed <= 0) return L"";
    std::wstring out(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), &out[0], needed);
    return out;
}

namespace {

constexpr const char *kPrimaryManifestUrl = "https://senboard.app/api/updates/latest.json";
constexpr const char *kFallbackGitHubApiUrl = "https://api.github.com/repos/stevedat/VieLotus-IM/releases/latest";
constexpr const char *kDefaultReleasePageUrl = "https://senboard.app/support#windows";
constexpr size_t kMaxManifestBytes = 256u * 1024u;
constexpr uint64_t kMaxInstallerBytes = 64ULL * 1024ULL * 1024ULL;

std::string SanitizeReleaseNotesForSenBoard(const std::string &raw) {
    if (raw.empty()) return "";
    const size_t cap = raw.size() + 1024u;
    std::string out(cap, '\0');
    const size_t written = vielotus_tsf_guard::SanitizeReleaseNotesBuffer(
        raw.data(),
        raw.size(),
        &out[0],
        out.size(),
        kDefaultReleasePageUrl
    );
    out.resize(written);
    return out;
}

bool IsHostArm64() {
    SYSTEM_INFO si{};
    GetNativeSystemInfo(&si);
    return si.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_ARM64;
}

std::string WideToUtf8String(const std::wstring &wstr) {
    if (wstr.empty()) return "";
    int needed = WideCharToMultiByte(CP_UTF8, 0, wstr.data(), static_cast<int>(wstr.size()), nullptr, 0, nullptr, nullptr);
    if (needed <= 0) return "";
    std::string out(static_cast<size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wstr.data(), static_cast<int>(wstr.size()), &out[0], needed, nullptr, nullptr);
    return out;
}

HINTERNET OpenUpdaterSession() {
    HINTERNET hSession = WinHttpOpen(
        L"SenBoard/2.1.5 (Windows; OnDemandUpdater)",
        WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME,
        WINHTTP_NO_PROXY_BYPASS,
        0
    );
    if (!hSession) {
        hSession = WinHttpOpen(
            L"SenBoard/2.1.5 (Windows; OnDemandUpdater)",
            WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
            WINHTTP_NO_PROXY_NAME,
            WINHTTP_NO_PROXY_BYPASS,
            0
        );
    }
    if (hSession) {
        DWORD protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 | WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3;
        if (!WinHttpSetOption(hSession, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof(protocols))) {
            protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
            WinHttpSetOption(hSession, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof(protocols));
        }
        WinHttpSetTimeouts(hSession, 8000, 10000, 10000, 20000);
    }
    return hSession;
}

bool CrackHttpsUrl(const std::string &urlUtf8, std::wstring &outHost, INTERNET_PORT &outPort, std::wstring &outPath) {
    if (!vielotus_tsf_guard::IsAllowedUpdateHttpsUrl(urlUtf8.c_str())) {
        return false;
    }
    std::wstring wUrl = Utf8ToWideString(urlUtf8);
    if (wUrl.empty()) return false;

    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    uc.dwHostNameLength = static_cast<DWORD>(-1);
    uc.dwUrlPathLength = static_cast<DWORD>(-1);
    uc.dwExtraInfoLength = static_cast<DWORD>(-1);
    if (!WinHttpCrackUrl(wUrl.c_str(), static_cast<DWORD>(wUrl.size()), 0, &uc)) {
        return false;
    }
    if (uc.nScheme != INTERNET_SCHEME_HTTPS || !uc.lpszHostName || uc.dwHostNameLength == 0) {
        return false;
    }
    outHost.assign(uc.lpszHostName, uc.dwHostNameLength);
    outPort = uc.nPort ? uc.nPort : INTERNET_DEFAULT_HTTPS_PORT;
    outPath.clear();
    if (uc.lpszUrlPath && uc.dwUrlPathLength > 0) {
        outPath.assign(uc.lpszUrlPath, uc.dwUrlPathLength);
    } else {
        outPath = L"/";
    }
    if (uc.lpszExtraInfo && uc.dwExtraInfoLength > 0) {
        outPath.append(uc.lpszExtraInfo, uc.dwExtraInfoLength);
    }
    return true;
}

bool VerifyFinalRequestHostAllowed(HINTERNET hRequest) {
    DWORD urlLen = 0;
    WinHttpQueryOption(hRequest, WINHTTP_OPTION_URL, nullptr, &urlLen);
    if (urlLen < sizeof(WCHAR) || urlLen > 4096u * sizeof(WCHAR)) {
        return false;
    }
    std::vector<WCHAR> buf(urlLen / sizeof(WCHAR) + 1u, L'\0');
    if (!WinHttpQueryOption(hRequest, WINHTTP_OPTION_URL, buf.data(), &urlLen)) {
        return false;
    }
    std::string finalUrl = WideToUtf8String(std::wstring(buf.data()));
    return vielotus_tsf_guard::IsAllowedUpdateHttpsUrl(finalUrl.c_str());
}

bool HttpGetBoundedText(const std::string &urlUtf8, const wchar_t *extraHeaders, size_t maxBytes, std::string &outBody) {
    outBody.clear();
    std::wstring host, path;
    INTERNET_PORT port = INTERNET_DEFAULT_HTTPS_PORT;
    if (!CrackHttpsUrl(urlUtf8, host, port, path)) {
        return false;
    }

    HINTERNET hSession = OpenUpdaterSession();
    if (!hSession) return false;
    HINTERNET hConnect = WinHttpConnect(hSession, host.c_str(), port, 0);
    if (!hConnect) {
        WinHttpCloseHandle(hSession);
        return false;
    }
    HINTERNET hRequest = WinHttpOpenRequest(
        hConnect,
        L"GET",
        path.c_str(),
        nullptr,
        WINHTTP_NO_REFERER,
        WINHTTP_DEFAULT_ACCEPT_TYPES,
        WINHTTP_FLAG_SECURE
    );
    if (!hRequest) {
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return false;
    }

    DWORD redirPolicy = WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
    WinHttpSetOption(hRequest, WINHTTP_OPTION_REDIRECT_POLICY, &redirPolicy, sizeof(redirPolicy));

    bool ok = false;
    if (WinHttpSendRequest(
            hRequest,
            extraHeaders ? extraHeaders : WINHTTP_NO_ADDITIONAL_HEADERS,
            extraHeaders ? static_cast<DWORD>(-1L) : 0,
            WINHTTP_NO_REQUEST_DATA,
            0,
            0,
            0) &&
        WinHttpReceiveResponse(hRequest, nullptr)) {
        DWORD statusCode = 0;
        DWORD statusLen = sizeof(statusCode);
        if (WinHttpQueryHeaders(
                hRequest,
                WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                WINHTTP_HEADER_NAME_BY_INDEX,
                &statusCode,
                &statusLen,
                WINHTTP_NO_HEADER_INDEX) &&
            statusCode >= 200u && statusCode <= 299u &&
            VerifyFinalRequestHostAllowed(hRequest)) {
            char chunk[8192];
            while (outBody.size() < maxBytes) {
                DWORD avail = 0;
                if (!WinHttpQueryDataAvailable(hRequest, &avail) || avail == 0) {
                    ok = true;
                    break;
                }
                DWORD toRead = (avail < sizeof(chunk)) ? avail : static_cast<DWORD>(sizeof(chunk));
                if (outBody.size() + toRead > maxBytes) {
                    toRead = static_cast<DWORD>(maxBytes - outBody.size());
                }
                DWORD readBytes = 0;
                if (!WinHttpReadData(hRequest, chunk, toRead, &readBytes) || readBytes == 0) {
                    ok = true;
                    break;
                }
                outBody.append(chunk, readBytes);
            }
        }
    }

    WinHttpCloseHandle(hRequest);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);
    return ok && !outBody.empty();
}

// Minimal, bounded, exception-safe JSON reader helpers
struct JsonCursor {
    const std::string &src;
    size_t pos{0};

    void skipWs() {
        while (pos < src.size() &&
               (src[pos] == ' ' || src[pos] == '\t' || src[pos] == '\r' || src[pos] == '\n')) {
            ++pos;
        }
    }

    static void appendUtf8(std::string &out, uint32_t cp) {
        if (cp < 0x80u) {
            out.push_back(static_cast<char>(cp));
        } else if (cp < 0x800u) {
            out.push_back(static_cast<char>(0xC0u | (cp >> 6)));
            out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
        } else if (cp < 0x10000u) {
            out.push_back(static_cast<char>(0xE0u | (cp >> 12)));
            out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
            out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
        } else if (cp <= 0x10FFFFu) {
            out.push_back(static_cast<char>(0xF0u | (cp >> 18)));
            out.push_back(static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu)));
            out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
            out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
        }
    }

    bool parseHex4(uint32_t &outVal) {
        if (pos + 4u > src.size()) return false;
        outVal = 0;
        for (int i = 0; i < 4; ++i) {
            char c = src[pos++];
            outVal <<= 4;
            if (c >= '0' && c <= '9') outVal |= static_cast<uint32_t>(c - '0');
            else if (c >= 'a' && c <= 'f') outVal |= static_cast<uint32_t>(10 + c - 'a');
            else if (c >= 'A' && c <= 'F') outVal |= static_cast<uint32_t>(10 + c - 'A');
            else return false;
        }
        return true;
    }

    bool parseString(std::string &out, size_t maxLen = 16384u) {
        out.clear();
        skipWs();
        if (pos >= src.size() || src[pos] != '"') return false;
        ++pos;
        while (pos < src.size()) {
            unsigned char c = static_cast<unsigned char>(src[pos++]);
            if (c == '"') return true;
            if (c < 0x20u) return false;
            if (c == '\\') {
                if (pos >= src.size()) return false;
                char esc = src[pos++];
                if (out.size() < maxLen) {
                    switch (esc) {
                    case '"':  out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/':  out.push_back('/'); break;
                    case 'b':  out.push_back('\b'); break;
                    case 'f':  out.push_back('\f'); break;
                    case 'n':  out.push_back('\n'); break;
                    case 'r':  out.push_back('\r'); break;
                    case 't':  out.push_back('\t'); break;
                    case 'u': {
                        uint32_t u1 = 0;
                        if (!parseHex4(u1)) return false;
                        if (u1 >= 0xD800u && u1 <= 0xDBFFu) {
                            if (pos + 2u > src.size() || src[pos] != '\\' || src[pos + 1] != 'u') return false;
                            pos += 2u;
                            uint32_t u2 = 0;
                            if (!parseHex4(u2) || u2 < 0xDC00u || u2 > 0xDFFFu) return false;
                            appendUtf8(out, 0x10000u + (((u1 - 0xD800u) << 10) | (u2 - 0xDC00u)));
                        } else {
                            appendUtf8(out, u1);
                        }
                        break;
                    }
                    default:
                        return false;
                    }
                } else if (esc == 'u') {
                    uint32_t dummy = 0;
                    if (!parseHex4(dummy)) return false;
                }
            } else if (out.size() < maxLen) {
                out.push_back(static_cast<char>(c));
            }
        }
        return false;
    }

    bool skipValue(int depth = 0) {
        if (depth > 20) return false;
        skipWs();
        if (pos >= src.size()) return false;
        char c = src[pos];
        if (c == '"') {
            std::string dummy;
            return parseString(dummy);
        }
        if (c == '{' || c == '[') {
            const char closeCh = (c == '{') ? '}' : ']';
            ++pos;
            skipWs();
            if (pos < src.size() && src[pos] == closeCh) {
                ++pos;
                return true;
            }
            while (pos < src.size()) {
                if (c == '{') {
                    std::string k;
                    if (!parseString(k)) return false;
                    skipWs();
                    if (pos >= src.size() || src[pos] != ':') return false;
                    ++pos;
                }
                if (!skipValue(depth + 1)) return false;
                skipWs();
                if (pos >= src.size()) return false;
                if (src[pos] == ',') { ++pos; continue; }
                if (src[pos] == closeCh) { ++pos; return true; }
                return false;
            }
            return false;
        }
        if (pos + 4u <= src.size() && std::strncmp(&src[pos], "true", 4) == 0) { pos += 4u; return true; }
        if (pos + 5u <= src.size() && std::strncmp(&src[pos], "false", 5) == 0) { pos += 5u; return true; }
        if (pos + 4u <= src.size() && std::strncmp(&src[pos], "null", 4) == 0) { pos += 4u; return true; }
        if (c == '-' || (c >= '0' && c <= '9')) {
            if (src[pos] == '-') ++pos;
            while (pos < src.size() &&
                   ((src[pos] >= '0' && src[pos] <= '9') || src[pos] == '.' ||
                    src[pos] == 'e' || src[pos] == 'E' || src[pos] == '+' || src[pos] == '-')) {
                ++pos;
            }
            return true;
        }
        return false;
    }
};

bool ParseSenBoardManifestJson(const std::string &body, bool isArm64, WinUpdateManifest &out) {
    out = WinUpdateManifest{};
    const char *targetAssetKey = isArm64 ? "windows_arm64" : "windows_x64";

    JsonCursor cur{body, 0};
    cur.skipWs();
    if (cur.pos >= body.size() || body[cur.pos] != '{') return false;
    ++cur.pos;
    cur.skipWs();
    if (cur.pos < body.size() && body[cur.pos] == '}') return false;

    while (cur.pos < body.size()) {
        std::string key;
        if (!cur.parseString(key)) return false;
        cur.skipWs();
        if (cur.pos >= body.size() || body[cur.pos] != ':') return false;
        ++cur.pos;
        cur.skipWs();

        if (key == "version" && cur.pos < body.size() && body[cur.pos] == '"') {
            if (!cur.parseString(out.version, 64u)) return false;
        } else if (key == "releasePageUrl" && cur.pos < body.size() && body[cur.pos] == '"') {
            if (!cur.parseString(out.releasePageUrl, 512u)) return false;
        } else if (key == "checksumsUrl" && cur.pos < body.size() && body[cur.pos] == '"') {
            if (!cur.parseString(out.checksumsUrl, 512u)) return false;
        } else if (key == "releaseNotes" && cur.pos < body.size() && body[cur.pos] == '"') {
            if (!cur.parseString(out.releaseNotes, 8192u)) return false;
        } else if (key == "assets" && cur.pos < body.size() && body[cur.pos] == '{') {
            ++cur.pos;
            cur.skipWs();
            if (cur.pos < body.size() && body[cur.pos] == '}') {
                ++cur.pos;
            } else {
                while (cur.pos < body.size()) {
                    std::string ak;
                    if (!cur.parseString(ak)) return false;
                    cur.skipWs();
                    if (cur.pos >= body.size() || body[cur.pos] != ':') return false;
                    ++cur.pos;
                    cur.skipWs();
                    if (ak == targetAssetKey && cur.pos < body.size() && body[cur.pos] == '{') {
                        ++cur.pos;
                        cur.skipWs();
                        while (cur.pos < body.size() && body[cur.pos] != '}') {
                            std::string fk;
                            if (!cur.parseString(fk)) return false;
                            cur.skipWs();
                            if (cur.pos >= body.size() || body[cur.pos] != ':') return false;
                            ++cur.pos;
                            cur.skipWs();
                            if (fk == "name" && cur.pos < body.size() && body[cur.pos] == '"') {
                                if (!cur.parseString(out.assetName, 128u)) return false;
                            } else if (fk == "url" && cur.pos < body.size() && body[cur.pos] == '"') {
                                if (!cur.parseString(out.downloadUrl, 1024u)) return false;
                            } else if (fk == "sha256" && cur.pos < body.size() && body[cur.pos] == '"') {
                                if (!cur.parseString(out.sha256, 128u)) return false;
                            } else {
                                if (!cur.skipValue(3)) return false;
                            }
                            cur.skipWs();
                            if (cur.pos < body.size() && body[cur.pos] == ',') { ++cur.pos; continue; }
                            if (cur.pos < body.size() && body[cur.pos] == '}') break;
                            return false;
                        }
                        if (cur.pos < body.size() && body[cur.pos] == '}') ++cur.pos;
                    } else {
                        if (!cur.skipValue(2)) return false;
                    }
                    cur.skipWs();
                    if (cur.pos < body.size() && body[cur.pos] == ',') { ++cur.pos; continue; }
                    if (cur.pos < body.size() && body[cur.pos] == '}') { ++cur.pos; break; }
                    return false;
                }
            }
        } else {
            if (!cur.skipValue(1)) return false;
        }

        cur.skipWs();
        if (cur.pos < body.size() && body[cur.pos] == ',') { ++cur.pos; continue; }
        if (cur.pos < body.size() && body[cur.pos] == '}') break;
        return false;
    }

    return !out.version.empty() &&
           vielotus_tsf_guard::IsAllowedUpdateHttpsUrl(out.downloadUrl.c_str());
}

bool ParseGitHubReleaseJson(const std::string &body, bool isArm64, WinUpdateManifest &out) {
    out = WinUpdateManifest{};
    const char *wantAsset = isArm64 ? "VieLotus-Setup-arm64.exe" : "VieLotus-Setup-x64.exe";

    JsonCursor cur{body, 0};
    cur.skipWs();
    if (cur.pos >= body.size() || body[cur.pos] != '{') return false;
    ++cur.pos;
    cur.skipWs();

    while (cur.pos < body.size() && body[cur.pos] != '}') {
        std::string key;
        if (!cur.parseString(key)) return false;
        cur.skipWs();
        if (cur.pos >= body.size() || body[cur.pos] != ':') return false;
        ++cur.pos;
        cur.skipWs();

        if (key == "tag_name" && cur.pos < body.size() && body[cur.pos] == '"') {
            if (!cur.parseString(out.version, 64u)) return false;
            if (!out.version.empty() && (out.version[0] == 'v' || out.version[0] == 'V')) {
                out.version.erase(0, 1);
            }
        } else if (key == "html_url" && cur.pos < body.size() && body[cur.pos] == '"') {
            if (!cur.parseString(out.releasePageUrl, 512u)) return false;
        } else if (key == "body" && cur.pos < body.size() && body[cur.pos] == '"') {
            if (!cur.parseString(out.releaseNotes, 8192u)) return false;
        } else if (key == "assets" && cur.pos < body.size() && body[cur.pos] == '[') {
            ++cur.pos;
            cur.skipWs();
            while (cur.pos < body.size() && body[cur.pos] != ']') {
                if (body[cur.pos] != '{') {
                    if (!cur.skipValue(2)) return false;
                } else {
                    ++cur.pos;
                    cur.skipWs();
                    std::string aName, aUrl, aDigest;
                    while (cur.pos < body.size() && body[cur.pos] != '}') {
                        std::string fk;
                        if (!cur.parseString(fk)) return false;
                        cur.skipWs();
                        if (cur.pos >= body.size() || body[cur.pos] != ':') return false;
                        ++cur.pos;
                        cur.skipWs();
                        if (fk == "name" && cur.pos < body.size() && body[cur.pos] == '"') {
                            if (!cur.parseString(aName, 128u)) return false;
                        } else if (fk == "browser_download_url" && cur.pos < body.size() && body[cur.pos] == '"') {
                            if (!cur.parseString(aUrl, 1024u)) return false;
                        } else if (fk == "digest" && cur.pos < body.size() && body[cur.pos] == '"') {
                            if (!cur.parseString(aDigest, 128u)) return false;
                        } else {
                            if (!cur.skipValue(3)) return false;
                        }
                        cur.skipWs();
                        if (cur.pos < body.size() && body[cur.pos] == ',') { ++cur.pos; continue; }
                        if (cur.pos < body.size() && body[cur.pos] == '}') break;
                        return false;
                    }
                    if (cur.pos < body.size() && body[cur.pos] == '}') ++cur.pos;
                    if (aName == wantAsset) {
                        out.assetName = aName;
                        out.downloadUrl = aUrl;
                        char hexBuf[65]{};
                        if (vielotus_tsf_guard::ExtractHexSha256(aDigest.c_str(), hexBuf)) {
                            out.sha256 = hexBuf;
                        }
                    } else if (aName == "checksums.sha256") {
                        out.checksumsUrl = aUrl;
                    }
                }
                cur.skipWs();
                if (cur.pos < body.size() && body[cur.pos] == ',') { ++cur.pos; continue; }
                if (cur.pos < body.size() && body[cur.pos] == ']') break;
                return false;
            }
            if (cur.pos < body.size() && body[cur.pos] == ']') ++cur.pos;
        } else {
            if (!cur.skipValue(1)) return false;
        }

        cur.skipWs();
        if (cur.pos < body.size() && body[cur.pos] == ',') { ++cur.pos; continue; }
        if (cur.pos < body.size() && body[cur.pos] == '}') break;
        return false;
    }

    return !out.version.empty() &&
           vielotus_tsf_guard::IsAllowedUpdateHttpsUrl(out.downloadUrl.c_str());
}

} // namespace

bool CheckForWindowsUpdateSync(
    const char *currentVersion,
    WinUpdateManifest &outManifest,
    bool &outUpdateAvailable,
    std::string &outError
) {
    outManifest = WinUpdateManifest{};
    outUpdateAvailable = false;
    outError.clear();

    try {
        const bool isArm64 = IsHostArm64();
        std::string body;
        bool parsed = false;

        if (HttpGetBoundedText(kPrimaryManifestUrl, L"Accept: application/json\r\n", kMaxManifestBytes, body)) {
            parsed = ParseSenBoardManifestJson(body, isArm64, outManifest);
        }
        if (!parsed) {
            body.clear();
            if (HttpGetBoundedText(kFallbackGitHubApiUrl, L"Accept: application/vnd.github+json\r\n", kMaxManifestBytes, body)) {
                parsed = ParseGitHubReleaseJson(body, isArm64, outManifest);
            }
        }
        if (!parsed) {
            outError = "network";
            return false;
        }

        char normSha[65]{};
        if (!vielotus_tsf_guard::ExtractHexSha256(outManifest.sha256.c_str(), normSha)) {
            if (vielotus_tsf_guard::IsAllowedUpdateHttpsUrl(outManifest.checksumsUrl.c_str())) {
                std::string csBody;
                if (HttpGetBoundedText(outManifest.checksumsUrl, nullptr, 64u * 1024u, csBody)) {
                    const char *assetName = outManifest.assetName.empty()
                        ? (isArm64 ? "VieLotus-Setup-arm64.exe" : "VieLotus-Setup-x64.exe")
                        : outManifest.assetName.c_str();
                    if (vielotus_tsf_guard::ParseSha256ForAsset(csBody.c_str(), assetName, normSha)) {
                        outManifest.sha256 = normSha;
                    }
                }
            }
        } else {
            outManifest.sha256 = normSha;
        }

        outManifest.releaseNotes = SanitizeReleaseNotesForSenBoard(outManifest.releaseNotes);
        if (!vielotus_tsf_guard::IsSenBoardWebUrl(outManifest.releasePageUrl.c_str())) {
            outManifest.releasePageUrl = kDefaultReleasePageUrl;
        }
        outUpdateAvailable = (vielotus_tsf_guard::CompareSemVer(outManifest.version.c_str(), currentVersion) > 0);
        return true;
    } catch (...) {
        outError = "exception";
        return false;
    }
}

bool DownloadAndVerifyWindowsUpdate(
    const WinUpdateManifest &manifest,
    std::atomic<bool> *cancelFlag,
    const ProgressCallback &onProgress,
    std::wstring &outInstallerPath,
    std::string &outError
) {
    outInstallerPath.clear();
    outError.clear();

    try {
        char expectedSha[65]{};
        if (!vielotus_tsf_guard::IsAllowedUpdateHttpsUrl(manifest.downloadUrl.c_str())) {
            outError = "invalid_url";
            return false;
        }
        if (!vielotus_tsf_guard::ExtractHexSha256(manifest.sha256.c_str(), expectedSha)) {
            outError = "missing_sha256";
            return false;
        }

        std::wstring host, path;
        INTERNET_PORT port = INTERNET_DEFAULT_HTTPS_PORT;
        if (!CrackHttpsUrl(manifest.downloadUrl, host, port, path)) {
            outError = "invalid_url";
            return false;
        }

        WCHAR tempBase[MAX_PATH] = {};
        if (GetTempPathW(MAX_PATH, tempBase) == 0) {
            outError = "temp_dir";
            return false;
        }
        WCHAR subDir[MAX_PATH] = {};
        std::swprintf(
            subDir, MAX_PATH, L"%sSenBoard-Update-%lu-%llu",
            tempBase,
            static_cast<unsigned long>(GetCurrentProcessId()),
            static_cast<unsigned long long>(GetTickCount64())
        );
        CreateDirectoryW(subDir, nullptr);

        const std::wstring safeFileName = IsHostArm64()
            ? L"VieLotus-Setup-arm64.exe"
            : L"VieLotus-Setup-x64.exe";
        const std::wstring targetPath = std::wstring(subDir) + L"\\" + safeFileName;

        HINTERNET hSession = OpenUpdaterSession();
        if (!hSession) { outError = "network"; return false; }
        WinHttpSetTimeouts(hSession, 10000, 15000, 15000, 120000);

        HINTERNET hConnect = WinHttpConnect(hSession, host.c_str(), port, 0);
        if (!hConnect) {
            WinHttpCloseHandle(hSession);
            outError = "network";
            return false;
        }

        HINTERNET hRequest = WinHttpOpenRequest(
            hConnect,
            L"GET",
            path.c_str(),
            nullptr,
            WINHTTP_NO_REFERER,
            WINHTTP_DEFAULT_ACCEPT_TYPES,
            WINHTTP_FLAG_SECURE
        );
        if (!hRequest) {
            WinHttpCloseHandle(hConnect);
            WinHttpCloseHandle(hSession);
            outError = "network";
            return false;
        }

        DWORD redirPolicy = WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
        WinHttpSetOption(hRequest, WINHTTP_OPTION_REDIRECT_POLICY, &redirPolicy, sizeof(redirPolicy));

        bool success = false;
        BCRYPT_ALG_HANDLE hAlg = nullptr;
        BCRYPT_HASH_HANDLE hHash = nullptr;
        HANDLE hFile = INVALID_HANDLE_VALUE;

        do {
            if (!WinHttpSendRequest(hRequest, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
                !WinHttpReceiveResponse(hRequest, nullptr)) {
                outError = "network";
                break;
            }
            DWORD statusCode = 0;
            DWORD statusLen = sizeof(statusCode);
            if (!WinHttpQueryHeaders(
                    hRequest,
                    WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                    WINHTTP_HEADER_NAME_BY_INDEX,
                    &statusCode,
                    &statusLen,
                    WINHTTP_NO_HEADER_INDEX) ||
                statusCode < 200u || statusCode > 299u ||
                !VerifyFinalRequestHostAllowed(hRequest)) {
                outError = "http_status";
                break;
            }

            uint64_t totalBytes = 0;
            WCHAR lenBuf[32] = {};
            DWORD lenBufCb = sizeof(lenBuf);
            if (WinHttpQueryHeaders(
                    hRequest,
                    WINHTTP_QUERY_CONTENT_LENGTH,
                    WINHTTP_HEADER_NAME_BY_INDEX,
                    lenBuf,
                    &lenBufCb,
                    WINHTTP_NO_HEADER_INDEX)) {
                totalBytes = _wcstoui64(lenBuf, nullptr, 10);
                if (totalBytes > kMaxInstallerBytes) {
                    outError = "size_limit";
                    break;
                }
            }

            if (BCryptOpenAlgorithmProvider(&hAlg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0) {
                outError = "crypto";
                break;
            }
            DWORD hashObjLen = 0, cbRes = 0, hashLen = 0;
            if (BCryptGetProperty(hAlg, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&hashObjLen), sizeof(hashObjLen), &cbRes, 0) < 0 ||
                BCryptGetProperty(hAlg, BCRYPT_HASH_LENGTH, reinterpret_cast<PUCHAR>(&hashLen), sizeof(hashLen), &cbRes, 0) < 0 ||
                hashLen != 32u) {
                outError = "crypto";
                break;
            }
            std::vector<UCHAR> hashObj(hashObjLen, 0u);
            if (BCryptCreateHash(hAlg, &hHash, hashObj.data(), hashObjLen, nullptr, 0, 0) < 0) {
                outError = "crypto";
                break;
            }

            hFile = CreateFileW(targetPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (hFile == INVALID_HANDLE_VALUE) {
                outError = "file_io";
                break;
            }

            std::vector<BYTE> ioBuf(32768u);
            uint64_t downloaded = 0;
            int lastPct = -1;
            bool readFailed = false;
            bool cancelled = false;

            while (true) {
                if (cancelFlag && cancelFlag->load(std::memory_order_acquire)) {
                    cancelled = true;
                    break;
                }
                DWORD avail = 0;
                if (!WinHttpQueryDataAvailable(hRequest, &avail)) {
                    readFailed = true;
                    break;
                }
                if (avail == 0) break;

                DWORD toRead = (avail < ioBuf.size()) ? avail : static_cast<DWORD>(ioBuf.size());
                DWORD got = 0;
                if (!WinHttpReadData(hRequest, ioBuf.data(), toRead, &got)) {
                    readFailed = true;
                    break;
                }
                if (got == 0) break;

                if (downloaded + got > kMaxInstallerBytes) {
                    outError = "size_limit";
                    readFailed = true;
                    break;
                }
                DWORD written = 0;
                if (!WriteFile(hFile, ioBuf.data(), got, &written, nullptr) || written != got) {
                    outError = "file_io";
                    readFailed = true;
                    break;
                }
                if (BCryptHashData(hHash, ioBuf.data(), got, 0) < 0) {
                    outError = "crypto";
                    readFailed = true;
                    break;
                }
                downloaded += got;
                if (onProgress) {
                    int pct = (totalBytes > 0)
                        ? static_cast<int>((downloaded * 100ULL) / totalBytes)
                        : 50;
                    if (pct > 99) pct = 99;
                    if (pct != lastPct) {
                        lastPct = pct;
                        onProgress(pct, downloaded, totalBytes);
                    }
                }
            }

            FlushFileBuffers(hFile);
            CloseHandle(hFile);
            hFile = INVALID_HANDLE_VALUE;

            if (cancelled) {
                outError = "cancelled";
                break;
            }
            if (readFailed || downloaded == 0) {
                if (outError.empty()) outError = "network";
                break;
            }

            UCHAR digest[32]{};
            if (BCryptFinishHash(hHash, digest, 32u, 0) < 0) {
                outError = "crypto";
                break;
            }
            static constexpr char kHex[] = "0123456789abcdef";
            char actualHex[65]{};
            for (int i = 0; i < 32; ++i) {
                actualHex[i * 2]     = kHex[(digest[i] >> 4) & 0x0Fu];
                actualHex[i * 2 + 1] = kHex[digest[i] & 0x0Fu];
            }
            actualHex[64] = '\0';

            if (std::memcmp(actualHex, expectedSha, 64u) != 0) {
                outError = "sha256_mismatch";
                break;
            }

            if (onProgress) {
                onProgress(100, downloaded, totalBytes > 0 ? totalBytes : downloaded);
            }
            outInstallerPath = targetPath;
            success = true;
        } while (false);

        if (hFile != INVALID_HANDLE_VALUE) CloseHandle(hFile);
        if (hHash) BCryptDestroyHash(hHash);
        if (hAlg) BCryptCloseAlgorithmProvider(hAlg, 0);
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);

        if (!success) {
            DeleteFileW(targetPath.c_str());
            RemoveDirectoryW(subDir);
        }
        return success;
    } catch (...) {
        outError = "exception";
        return false;
    }
}

bool LaunchVerifiedWindowsInstaller(
    const std::wstring &installerPath,
    HWND hwndParent
) {
    if (installerPath.empty()) return false;
    DWORD attrs = GetFileAttributesW(installerPath.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0) {
        return false;
    }
    SHELLEXECUTEINFOW sei{};
    sei.cbSize = sizeof(sei);
    sei.hwnd = hwndParent;
    sei.lpVerb = L"open";
    sei.lpFile = installerPath.c_str();
    sei.lpParameters = L"/SP- /SILENT /NORESTART";
    sei.nShow = SW_SHOWNORMAL;
    return ShellExecuteExW(&sei) != FALSE;
}

} // namespace vielotus_win_updater
