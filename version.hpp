#pragma once

namespace au {

inline constexpr const wchar_t* kModName = L"stale";
inline constexpr const wchar_t* kModVersion = L"v1.3.1";
inline constexpr int kModVersionMajor = 1;
inline constexpr int kModVersionMinor = 3;
inline constexpr int kModVersionPatch = 1;

// Update manifest: plain text, first line "vX.Y.Z".
// FILL: point at a hosted version.txt to enable live checks. Empty = not configured.
inline constexpr const wchar_t* kUpdateUrl = L"";

} // namespace au
