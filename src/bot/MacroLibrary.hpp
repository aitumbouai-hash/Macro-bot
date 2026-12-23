#pragma once

namespace Bot {
    inline bool loadFromPath(fs::path const& p, std::vector<Action>& outMacro, std::string& outName, bool* outIsXdJson = nullptr) {
        importError.clear();
        if (outIsXdJson) *outIsXdJson = false;

        if (toLowerCopy(p.extension().string()) == ".macro") {
            std::ifstream f(p, std::ios::binary);
            if (!f) {
                importError = "Could not open macro file.";
                return false;
            }
            std::vector<Action> m;
            if (!readMacroStream(f, m)) {
                importError = formatUnsupportedMacroError(p);
                return false;
            }
            outName = clean(p.stem().string());
            if (outName.empty()) outName = "imported";
            outMacro = std::move(m);
            return true;
        }

        MacroContentKind kind = detectMacroContent(p, importError);
        switch (kind) {
            case MacroContentKind::Gdr2Binary:
                if (outIsXdJson) *outIsXdJson = true;
                return parseGdr2Binary(p, outMacro, outName);
            case MacroContentKind::GdrMsgpack:
                if (outIsXdJson) *outIsXdJson = true;
                return parseGdrMsgpack(p, outMacro, outName);
            case MacroContentKind::JsonObject:
                if (outIsXdJson) *outIsXdJson = true;
                return parseXdJson(p, outMacro, outName);
            case MacroContentKind::Unknown:
            default:
                importError = formatUnsupportedMacroError(p);
                return false;
        }
    }

    inline std::vector<MacroEntry> listEntries(bool coordsOnly = false) {
        std::vector<MacroEntry> r;
        std::unordered_set<std::string> gdr2Stems;
        std::error_code ec;

        auto scanDir = [&](fs::path const& targetDir, bool collectGdr2Stems) {
            if (!fs::exists(targetDir, ec)) return;
            for (auto& e : fs::directory_iterator(targetDir, ec)) {
                if (!e.is_regular_file(ec)) continue;
                auto p = e.path();
                auto fn = p.filename().string();
                std::string ext = toLowerCopy(p.extension().string());
                if (ext == ".macro") {
                    r.push_back({p.stem().string(), p});
                } else if (!coordsOnly && (ext == ".gdr2" || ext == ".gdr")) {
                    std::string stem = p.stem().string();
                    if (collectGdr2Stems) gdr2Stems.insert(toLowerCopy(stem));
                    r.push_back({stem + " [Inputs]", p});
                }
            }
        };

        scanDir(dir(), false);
        scanDir(exportsDir(), true);

        auto scanJson = [&](fs::path const& targetDir) {
            if (coordsOnly || !fs::exists(targetDir, ec)) return;
            for (auto& e : fs::directory_iterator(targetDir, ec)) {
                if (!e.is_regular_file(ec)) continue;
                auto p = e.path();
                auto fn = p.filename().string();
                std::string lower = toLowerCopy(fn);
                std::string ext = toLowerCopy(p.extension().string());
                if (endsWith(lower, ".gdr.json") || ext == ".json") {
                    std::string stem = endsWith(lower, ".gdr.json")
                        ? fn.substr(0, fn.size() - 9)
                        : p.stem().string();
                    if (gdr2Stems.contains(toLowerCopy(stem))) continue;
                    r.push_back({stem + " [Inputs]", p});
                }
            }
        };

        scanJson(dir());
        scanJson(exportsDir());

        std::sort(r.begin(), r.end(), [](auto& a, auto& b){ return a.displayName < b.displayName; });
        return r;
    }

    inline bool copyMacroAsInputs(fs::path const& srcMacroPath) {
        std::vector<Action> list;
        std::string baseName;
        if (!loadFromPath(srcMacroPath, list, baseName, nullptr) || list.empty()) return false;
        std::string cleanBase = clean(baseName);
        if (cleanBase.empty()) cleanBase = "macro";

        fs::path outDir = exportsDir();
        std::string stem = cleanBase + "_inputs";
        fs::path gdr2Dest = outDir / (stem + ".gdr2");
        fs::path jsonDest = outDir / (stem + ".gdr.json");

        int n = 1;
        std::error_code ec;
        while (fs::exists(gdr2Dest, ec) || fs::exists(jsonDest, ec)) {
            stem = cleanBase + "_inputs_" + std::to_string(n++);
            gdr2Dest = outDir / (stem + ".gdr2");
            jsonDest = outDir / (stem + ".gdr.json");
        }

        if (!writeGdr2File(gdr2Dest, stem, list)) {
            removeEntry(jsonDest);
            importError = "GDR2 verification failed after export.";
            return false;
        }
        if (!writeXdInputsFile(jsonDest, stem, list)) {
            removeEntry(gdr2Dest);
            removeEntry(jsonDest);
            importError = "Failed to write .gdr.json export.";
            return false;
        }
        return true;
    }
} // namespace Bot
