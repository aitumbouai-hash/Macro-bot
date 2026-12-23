#pragma once

namespace {

enum class MacroContentKind {
    Gdr2Binary,
    GdrMsgpack,
    JsonObject,
    Unknown,
};

static std::string formatUnsupportedMacroError(fs::path const& path) {
    std::error_code ec;
    auto fileSize = fs::file_size(path, ec);
    std::uintmax_t sz = ec ? 0 : fileSize;

    std::ifstream f(path, std::ios::binary);
    unsigned char firstByte = 0;
    bool hasByte = false;
    if (f) {
        char ch = 0;
        if (f.get(ch)) {
            firstByte = static_cast<unsigned char>(ch);
            hasByte = true;
        }
    }

    if (hasByte) {
        return fmt::format(
            "Unsupported macro format. (first byte: 0x{:02X}, size: {} bytes)",
            firstByte,
            sz
        );
    }
    return fmt::format(
        "Unsupported macro format. (first byte: none, size: {} bytes)",
        sz
    );
}

static MacroContentKind detectMacroContent(fs::path const& path, std::string& ioError) {
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        ioError = "Could not open the selected file (check storage access).";
        return MacroContentKind::Unknown;
    }

    char buf[16]{};
    f.read(buf, sizeof(buf));
    std::streamsize n = f.gcount();
    if (n <= 0) {
        ioError = formatUnsupportedMacroError(path);
        return MacroContentKind::Unknown;
    }

    if (n >= 3 && buf[0] == 'G' && buf[1] == 'D' && buf[2] == 'R') {
        return MacroContentKind::Gdr2Binary;
    }

    unsigned char first = static_cast<unsigned char>(buf[0]);
    if ((first >= 0x80 && first <= 0x8f) || first == 0xde || first == 0xdf) {
        return MacroContentKind::GdrMsgpack;
    }

    std::streamsize i = 0;
    if (n >= 3 &&
        static_cast<unsigned char>(buf[0]) == 0xEF &&
        static_cast<unsigned char>(buf[1]) == 0xBB &&
        static_cast<unsigned char>(buf[2]) == 0xBF) {
        i = 3;
    }
    while (i < n && (buf[i] == ' ' || buf[i] == '\t' || buf[i] == '\r' || buf[i] == '\n')) {
        ++i;
    }
    if (i < n && buf[i] == '{') {
        return MacroContentKind::JsonObject;
    }

    ioError = formatUnsupportedMacroError(path);
    return MacroContentKind::Unknown;
}

} // namespace
