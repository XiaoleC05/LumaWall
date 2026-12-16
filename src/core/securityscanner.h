#pragma once

#include "models.h"

#include <QString>

namespace lw {

class SecurityScanner {
public:
    // Deterministic local rules: risky file types, magic bytes, script indicators, network references.
    static ScanReport staticScan(const WallpaperItem &item);
    // Optional second layer. Runs Windows Defender custom scan without uploading content.
    static ScanReport defenderScan(const WallpaperItem &item);
    static QString defenderExecutable();
    static bool defenderAvailable();
};

} // namespace lw

