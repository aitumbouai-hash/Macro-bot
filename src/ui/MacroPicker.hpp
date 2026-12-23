#pragma once

enum class ParseStatus { Ok, UnsupportedFormat, Invalid };

static ParseStatus parseAnyMacro(fs::path const& path, std::vector<Action>& outMacro, std::string& outName, bool& outIsInputOnly) {
    Bot::importError.clear();
    outIsInputOnly = false;

    if (Bot::toLowerCopy(path.extension().string()) == ".macro") {
        std::ifstream f(path, std::ios::binary);
        if (!f) {
            Bot::importError = "Could not open macro file.";
            return ParseStatus::Invalid;
        }
        std::vector<Action> m;
        if (!Bot::readMacroStream(f, m)) {
            Bot::importError = formatUnsupportedMacroError(path);
            return ParseStatus::Invalid;
        }
        outName = Bot::clean(path.stem().string());
        if (outName.empty()) outName = "imported";
        outMacro = std::move(m);
        outIsInputOnly = false;
        return ParseStatus::Ok;
    }

    MacroContentKind kind = detectMacroContent(path, Bot::importError);
    switch (kind) {
        case MacroContentKind::Gdr2Binary:
            if (!Bot::parseGdr2Binary(path, outMacro, outName)) {
                return ParseStatus::UnsupportedFormat;
            }
            outIsInputOnly = true;
            return ParseStatus::Ok;
        case MacroContentKind::GdrMsgpack:
            if (!Bot::parseGdrMsgpack(path, outMacro, outName)) {
                return ParseStatus::UnsupportedFormat;
            }
            outIsInputOnly = true;
            return ParseStatus::Ok;
        case MacroContentKind::JsonObject:
            if (!Bot::parseXdJson(path, outMacro, outName)) {
                Bot::importError = formatUnsupportedMacroError(path);
                return ParseStatus::Invalid;
            }
            outIsInputOnly = true;
            return ParseStatus::Ok;
        case MacroContentKind::Unknown:
        default:
            Bot::importError = formatUnsupportedMacroError(path);
            return ParseStatus::UnsupportedFormat;
    }
}

static void applyOrWarnNoCoords(std::vector<Action> m, std::string const& name, bool saveCopy = false, bool forceInputOnly = false) {
    bool isInputOnly = forceInputOnly || !Bot::hasCoords(m);
    if (isInputOnly) {
        auto sharedMacro = std::make_shared<std::vector<Action>>(std::move(m));
        geode::createQuickPopup(
            "soggy Bot",
            "It looks like the file you imported only contains inputs and does not have coordinates that our macro uses. This could mean lower accuracy, which may cause deaths in some parts. Do you want to continue?",
            "Cancel",
            "Continue",
            [sharedMacro, name, saveCopy, forceInputOnly](auto*, bool btn2) {
                if (!btn2) return;
                Bot::applyLoadedMacro(std::move(*sharedMacro), name, forceInputOnly);
                if (saveCopy) Bot::saveWithCoords(name);
                FLAlertLayer::create("soggy Bot",
                    ("Macro \"" + name + "\" loaded. Now enable Play.").c_str(), "OK")->show();
            }
        );
        return;
    }
    Bot::applyLoadedMacro(std::move(m), name, false);
    if (saveCopy) Bot::saveWithCoords(name);
    FLAlertLayer::create("soggy Bot",
        ("Macro \"" + name + "\" loaded. Now enable Play.").c_str(), "OK")->show();
}

static void pickMacroFile() {
    geode::utils::file::FilePickOptions opts;
    opts.filters.push_back(geode::utils::file::FilePickOptions::Filter {
        .description = "Macro files",
        .files = { "*.macro", "*.json", "*.gdr.json", "*.gdr", "*.gdr2" },
    });
    geode::async::spawn(
        geode::utils::file::pick(geode::utils::file::PickMode::OpenFile, std::move(opts)),
        [](geode::utils::file::PickResult result) {
            if (!result.isOk()) {
                FLAlertLayer::create("soggy Bot", "Could not read the selected file from the picker.", "OK")->show();
                return;
            }
            auto picked = std::move(result).unwrap();
            if (!picked.has_value()) return;
            fs::path path = fs::path(picked->string());
            std::vector<Action> parsed;
            std::string name;
            bool isInputOnly = false;
            ParseStatus st = parseAnyMacro(path, parsed, name, isInputOnly);
            if (st == ParseStatus::Ok) {
                applyOrWarnNoCoords(std::move(parsed), name, true, isInputOnly);
            } else if (st == ParseStatus::UnsupportedFormat) {
                FLAlertLayer::create("soggy Bot", Bot::importError.c_str(), "OK")->show();
            } else if (!Bot::importError.empty()) {
                FLAlertLayer::create("soggy Bot", Bot::importError.c_str(), "OK")->show();
            } else {
                FLAlertLayer::create("soggy Bot", "That file is not a valid macro.", "OK")->show();
            }
        }
    );
}
