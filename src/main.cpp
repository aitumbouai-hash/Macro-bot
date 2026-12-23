#include <Geode/Geode.hpp>
#include <Geode/ui/GeodeUI.hpp>
#include <Geode/utils/async.hpp>
#include <Geode/utils/file.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/GameObject.hpp>
#include <Geode/modify/GJGameLevel.hpp>
#include <Geode/modify/EndLevelLayer.hpp>
#include <Geode/modify/CCScheduler.hpp>
#include <Geode/modify/FMODAudioEngine.hpp>
#include <fmod.hpp>
#include <fmod_errors.h>
#include <array>
#include <bit>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <cstdint>
#include <iomanip>
#include <iterator>
#include <limits>
#include <memory>
#include <span>
#include <unordered_map>
#include <unordered_set>

using namespace geode::prelude;
namespace fs = std::filesystem;

struct Action {
    int frame; int button; bool down; bool p1;
    double subframe = 0.0;
    float x = 0.f, y = 0.f, rot = 0.f, yv = 0.f;
    bool fix = false;
};
struct ThemeInfo { char const* tex; bool useCatBg; };

struct MacroEntry {
    std::string displayName;
    fs::path fullPath;
};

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

class MsgPackReader {
public:
    static constexpr int MAX_DEPTH = 16;
    static constexpr size_t MAX_ELEMENTS = 1'000'000;

    explicit MsgPackReader(std::span<std::uint8_t const> data) : m_data(data) {}

    struct Value {
        enum class Type {
            Nil,
            Bool,
            Uint,
            Int,
            Float,
            Str,
            Array,
            Map,
        };

        Type type = Type::Nil;
        bool b = false;
        uint64_t u = 0;
        int64_t i = 0;
        double f = 0.0;
        std::string str;
        std::vector<Value> arr;
        std::vector<std::pair<std::string, Value>> map;

        bool asBool(bool& out) const {
            if (type != Type::Bool) return false;
            out = b;
            return true;
        }

        bool asInt64(int64_t& out) const {
            if (type == Type::Int) { out = i; return true; }
            if (type == Type::Uint) {
                if (u > static_cast<uint64_t>(std::numeric_limits<int64_t>::max())) return false;
                out = static_cast<int64_t>(u);
                return true;
            }
            return false;
        }

        bool asDouble(double& out) const {
            if (type == Type::Float) { out = f; return true; }
            if (type == Type::Int) { out = static_cast<double>(i); return true; }
            if (type == Type::Uint) { out = static_cast<double>(u); return true; }
            return false;
        }

        Value const* find(char const* key) const {
            if (type != Type::Map) return nullptr;
            for (auto const& [k, v] : map) {
                if (k == key) return &v;
            }
            return nullptr;
        }
    };

    bool readValue(Value& out, int depth = 0) {
        if (depth > MAX_DEPTH || m_data.empty()) return false;

        std::uint8_t b = m_data.front();
        m_data = m_data.subspan(1);

        if (b <= 0x7f) {
            out = Value{};
            out.type = Value::Type::Uint;
            out.u = b;
            return true;
        }
        if (b >= 0x80 && b <= 0x8f) {
            return readMap(static_cast<size_t>(b & 0x0f), out, depth);
        }
        if (b >= 0x90 && b <= 0x9f) {
            return readArray(static_cast<size_t>(b & 0x0f), out, depth);
        }
        if (b >= 0xa0 && b <= 0xbf) {
            return readStr(static_cast<size_t>(b & 0x1f), out);
        }
        if (b >= 0xe0) {
            out = Value{};
            out.type = Value::Type::Int;
            out.i = static_cast<int8_t>(b);
            return true;
        }

        switch (b) {
            case 0xc0:
                out = Value{};
                out.type = Value::Type::Nil;
                return true;
            case 0xc2:
                out = Value{};
                out.type = Value::Type::Bool;
                out.b = false;
                return true;
            case 0xc3:
                out = Value{};
                out.type = Value::Type::Bool;
                out.b = true;
                return true;
            case 0xca: {
                uint32_t raw = 0;
                if (!readBE(raw)) return false;
                out = Value{};
                out.type = Value::Type::Float;
                out.f = static_cast<double>(std::bit_cast<float>(raw));
                return true;
            }
            case 0xcb: {
                uint64_t raw = 0;
                if (!readBE(raw)) return false;
                out = Value{};
                out.type = Value::Type::Float;
                out.f = std::bit_cast<double>(raw);
                return true;
            }
            case 0xcc: {
                uint8_t v = 0;
                if (!readBytes(&v, 1)) return false;
                out = Value{}; out.type = Value::Type::Uint; out.u = v;
                return true;
            }
            case 0xcd: {
                uint16_t v = 0;
                if (!readBE(v)) return false;
                out = Value{}; out.type = Value::Type::Uint; out.u = v;
                return true;
            }
            case 0xce: {
                uint32_t v = 0;
                if (!readBE(v)) return false;
                out = Value{}; out.type = Value::Type::Uint; out.u = v;
                return true;
            }
            case 0xcf: {
                uint64_t v = 0;
                if (!readBE(v)) return false;
                out = Value{}; out.type = Value::Type::Uint; out.u = v;
                return true;
            }
            case 0xd0: {
                int8_t v = 0;
                if (!readBytes(&v, 1)) return false;
                out = Value{}; out.type = Value::Type::Int; out.i = v;
                return true;
            }
            case 0xd1: {
                int16_t v = 0;
                if (!readBE(v)) return false;
                out = Value{}; out.type = Value::Type::Int; out.i = v;
                return true;
            }
            case 0xd2: {
                int32_t v = 0;
                if (!readBE(v)) return false;
                out = Value{}; out.type = Value::Type::Int; out.i = v;
                return true;
            }
            case 0xd3: {
                int64_t v = 0;
                if (!readBE(v)) return false;
                out = Value{}; out.type = Value::Type::Int; out.i = v;
                return true;
            }
            case 0xd9: {
                uint8_t len = 0;
                if (!readBytes(&len, 1)) return false;
                return readStr(len, out);
            }
            case 0xda: {
                uint16_t len = 0;
                if (!readBE(len)) return false;
                return readStr(len, out);
            }
            case 0xdb: {
                uint32_t len = 0;
                if (!readBE(len)) return false;
                return readStr(len, out);
            }
            case 0xdc: {
                uint16_t len = 0;
                if (!readBE(len)) return false;
                return readArray(len, out, depth);
            }
            case 0xdd: {
                uint32_t len = 0;
                if (!readBE(len)) return false;
                return readArray(len, out, depth);
            }
            case 0xde: {
                uint16_t len = 0;
                if (!readBE(len)) return false;
                return readMap(len, out, depth);
            }
            case 0xdf: {
                uint32_t len = 0;
                if (!readBE(len)) return false;
                return readMap(len, out, depth);
            }
            default:
                return false;
        }
    }

private:
    std::span<std::uint8_t const> m_data;

    bool readBytes(void* dst, size_t n) {
        if (n > m_data.size()) return false;
        if (n > 0) std::memcpy(dst, m_data.data(), n);
        m_data = m_data.subspan(n);
        return true;
    }

    template <typename T>
    bool readBE(T& out) {
        static_assert(std::is_trivially_copyable_v<T>);
        using UInt = std::conditional_t<sizeof(T) == 2, uint16_t,
                     std::conditional_t<sizeof(T) == 4, uint32_t, uint64_t>>;
        UInt bits = 0;
        if (!readBytes(&bits, sizeof(bits))) return false;
        if constexpr (std::endian::native == std::endian::little) {
            bits = std::byteswap(bits);
        }
        out = std::bit_cast<T>(bits);
        return true;
    }

    bool readStr(size_t len, Value& out) {
        if (len > m_data.size()) return false;
        out = Value{};
        out.type = Value::Type::Str;
        out.str.assign(reinterpret_cast<char const*>(m_data.data()), len);
        m_data = m_data.subspan(len);
        return true;
    }

    bool readArray(size_t len, Value& out, int depth) {
        if (len > MAX_ELEMENTS || depth + 1 > MAX_DEPTH) return false;
        out = Value{};
        out.type = Value::Type::Array;
        out.arr.reserve(std::min(len, static_cast<size_t>(4096)));
        for (size_t i = 0; i < len; ++i) {
            Value elem;
            if (!readValue(elem, depth + 1)) return false;
            out.arr.push_back(std::move(elem));
        }
        return true;
    }

    bool readMap(size_t len, Value& out, int depth) {
        if (len > MAX_ELEMENTS || depth + 1 > MAX_DEPTH) return false;
        out = Value{};
        out.type = Value::Type::Map;
        out.map.reserve(std::min(len, static_cast<size_t>(64)));
        for (size_t i = 0; i < len; ++i) {
            Value key;
            if (!readValue(key, depth + 1) || key.type != Value::Type::Str) return false;
            Value val;
            if (!readValue(val, depth + 1)) return false;
            out.map.emplace_back(std::move(key.str), std::move(val));
        }
        return true;
    }
};

class GDR2Reader {
public:
    explicit GDR2Reader(std::span<std::uint8_t const> data) : m_data(data) {}

    bool readBytes(void* out, size_t size) {
        if (size > m_data.size()) return false;
        std::memcpy(out, m_data.data(), size);
        m_data = m_data.subspan(size);
        return true;
    }

    bool skip(size_t size) {
        if (size > m_data.size()) return false;
        m_data = m_data.subspan(size);
        return true;
    }

    template <typename T>
    bool readVarint(T& out) {
        static_assert(std::is_integral_v<T>);
        uint64_t value = 0;
        int shift = 0;
        while (true) {
            if (m_data.empty() || shift > 63) return false;
            auto byte = m_data.front();
            m_data = m_data.subspan(1);
            value |= static_cast<uint64_t>(byte & 0x7F) << shift;
            if ((byte & 0x80) == 0) break;
            shift += 7;
        }
        out = static_cast<T>(value);
        return true;
    }

    template <typename T>
    bool readBE(T& out) {
        std::array<std::uint8_t, sizeof(T)> bytes{};
        if (!readBytes(bytes.data(), bytes.size())) return false;
        if constexpr (std::endian::native == std::endian::little)
            std::reverse(bytes.begin(), bytes.end());
        std::memcpy(&out, bytes.data(), sizeof(T));
        return true;
    }

    bool readBool(bool& out) {
        uint8_t value = 0;
        if (!readVarint(value)) return false;
        out = value != 0;
        return true;
    }

    bool readString(std::string& out) {
        size_t size = 0;
        if (!readVarint(size) || size > m_data.size()) return false;
        out.assign(reinterpret_cast<char const*>(m_data.data()), size);
        m_data = m_data.subspan(size);
        return true;
    }

private:
    std::span<std::uint8_t const> m_data;
};

static void setNodeAlpha(CCNode* node, GLubyte alpha) {
    if (!node) return;
    if (auto rgba = dynamic_cast<CCRGBAProtocol*>(node)) {
        rgba->setCascadeOpacityEnabled(true);
        rgba->setOpacity(alpha);
    }
    if (auto arr = node->getChildren()) {
        for (auto child : CCArrayExt<CCNode*>(arr)) {
            setNodeAlpha(child, alpha);
        }
    }
}

static CCSprite* loadCatSprite() {
    return CCSprite::create("cat_menu_bg.png"_spr);
}

static CCNode* makeCatBackground(float w, float h) {
    auto root = CCNode::create();
    root->setContentSize({w, h});
    root->setAnchorPoint({0.f, 0.f});
    root->setPosition({0.f, 0.f});

    auto border = CCScale9Sprite::create("square02_001.png", {0, 0, 80, 80});
    border->setContentSize({w + 6.f, h + 6.f});
    border->setAnchorPoint({0.5f, 0.5f});
    border->setPosition({w * 0.5f, h * 0.5f});
    border->setColor({235, 240, 255});
    border->setOpacity(220);
    root->addChild(border, -1);

    auto clip = CCClippingNode::create();
    clip->setContentSize({w, h});
    clip->setAnchorPoint({0.f, 0.f});
    clip->setPosition({0.f, 0.f});
    clip->setAlphaThreshold(0.05f);

    auto stencil = CCScale9Sprite::create("square02_001.png", {0, 0, 80, 80});
    stencil->setContentSize({w, h});
    stencil->setAnchorPoint({0.5f, 0.5f});
    stencil->setPosition({w * 0.5f, h * 0.5f});
    clip->setStencil(stencil);

    if (auto bg = loadCatSprite()) {
        auto cs = bg->getContentSize();
        if (cs.width > 0.f && cs.height > 0.f) {
            float scale = std::max(w / cs.width, h / cs.height);
            bg->setScale(scale);
        }
        bg->setPosition({w * 0.5f, h * 0.5f});
        bg->setOpacity(255);
        clip->addChild(bg, 0);
    } else {
        auto fallback = CCLayerColor::create({18, 22, 34, 255}, w, h);
        clip->addChild(fallback, 0);
    }

    root->addChild(clip, 0);
    return root;
}

} // namespace

namespace Bot {
    inline std::vector<Action> macro;
    inline std::string macroName;
    inline bool inputOnlyMacro = false;
    inline bool recording = false;
    inline bool playing = false;
    inline bool injecting = false;
    inline bool fixStarted = false;
    inline int lastFrame = -1;
    inline size_t idx = 0;
    inline bool completedWithBot = false;
    inline bool forcedTest = false;
    inline std::string importError;

    inline bool noclip = false;
    inline int noclipDeaths = 0;
    inline size_t noclipDeadFrames = 0;
    inline bool noclipDeadLastFrame = false;
    inline double noclipAccuracy = 100.0;

    inline bool layoutMode = false;

    inline bool speedOn = false;
    inline bool tpsOn = false;
    inline int tpsValue = 240;
    inline double extraDelta = 0.0;
    constexpr int BASE_TPS = 240;

    inline std::string toLowerCopy(std::string s) {
        std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
            return static_cast<char>(std::tolower(c));
        });
        return s;
    }
    inline bool endsWith(std::string const& s, std::string const& suffix) {
        return s.size() >= suffix.size() &&
               s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
    }
    inline bool isGdrBinaryHeader(fs::path const& path) {
        std::ifstream f(path, std::ios::binary);
        if (!f) return false;
        char hdr[3]{};
        f.read(hdr, 3);
        return f.gcount() == 3 && hdr[0] == 'G' && hdr[1] == 'D' && hdr[2] == 'R';
    }

    static const std::unordered_set<int> s_decoIDs = {
        5, 15, 16, 17, 18, 19, 20, 21, 41, 48, 49, 50, 51, 52, 53, 54, 60, 73, 80, 85, 86, 87, 97, 106, 107,
        110, 113, 114, 115, 120, 123, 124, 125, 126, 127, 128, 129, 130, 131, 132, 133, 134, 136, 137, 138, 139,
        148, 149, 150, 151, 152, 153, 154, 155, 156, 157, 158, 159, 180, 181, 182, 190, 211, 222, 223, 224, 225,
        226, 227, 228, 229, 230, 231, 232, 233, 234, 235, 236, 237, 238, 239, 240, 241, 242, 245, 246, 259, 266,
        273, 277, 278, 279, 280, 281, 282, 283, 284, 285, 296, 297, 324, 325, 358, 373, 374, 375, 376, 377, 378,
        394, 395, 396, 405, 406, 407, 408, 409, 410, 411, 412, 413, 414, 419, 420, 448, 449, 450, 451, 452, 453,
        454, 455, 456, 457, 460, 472, 473, 474, 476, 477, 478, 479, 480, 481, 482, 485, 486, 487, 488, 489, 490,
        491, 494, 495, 496, 497, 498, 499, 500, 501, 502, 503, 504, 505, 506, 507, 508, 509, 510, 511, 512, 513,
        514, 515, 516, 517, 518, 519, 520, 521, 522, 523, 524, 525, 526, 527, 528, 529, 530, 531, 532, 533, 534,
        535, 536, 537, 538, 539, 540, 541, 542, 543, 544, 545, 546, 547, 548, 549, 550, 551, 552, 553, 554, 555,
        556, 557, 558, 559, 560, 561, 562, 563, 564, 565, 566, 567, 568, 569, 570, 571, 572, 573, 574, 575, 576,
        577, 578, 579, 580, 581, 582, 583, 584, 585, 586, 587, 588, 589, 590, 591, 592, 593, 594, 595, 596, 597,
        598, 599, 600, 601, 602, 603, 604, 605, 606, 607, 608, 609, 610, 611, 612, 613, 614, 615, 616, 617, 618,
        619, 620, 621, 622, 623, 624, 625, 626, 627, 628, 629, 630, 631, 632, 633, 634, 635, 636, 637, 638, 639,
        640, 641, 642, 643, 644, 645, 646, 647, 648, 649, 650, 653, 654, 655, 656, 657, 658, 659, 668, 669, 670,
        671, 672, 681, 682, 683, 684, 685, 686, 687, 688, 689, 690, 691, 692, 693, 694, 695, 696, 697, 698, 699,
        700, 701, 702, 703, 704, 705, 706, 707, 708, 713, 714, 715, 716, 719, 721, 722, 723, 724, 730, 731, 732,
        733, 734, 735, 736, 738, 739, 752, 753, 754, 755, 756, 757, 758, 759, 762, 763, 764, 765, 766, 767, 769,
        770, 771, 772, 773, 774, 775, 807, 808, 809, 810, 811, 812, 813, 814, 815, 816, 817, 818, 819, 820, 821,
        822, 823, 824, 825, 826, 827, 828, 829, 830, 831, 832, 833, 841, 842, 843, 844, 845, 846, 847, 848, 850,
        853, 854, 855, 856, 857, 859, 861, 862, 863, 867, 868, 869, 870, 871, 872, 873, 874, 877, 878, 880, 881,
        882, 883, 884, 885, 888, 889, 890, 891, 893, 894, 895, 896, 902, 903, 904, 905, 906, 907, 908, 909, 910,
        911, 916, 917, 920, 921, 923, 924, 925, 926, 927, 928, 929, 930, 931, 932, 933, 934, 935, 936, 937, 938,
        939, 940, 941, 942, 943, 944, 945, 946, 947, 948, 949, 950, 951, 952, 953, 954, 955, 956, 957, 958, 959,
        960, 961, 964, 965, 966, 967, 968, 969, 970, 971, 972, 973, 974, 975, 976, 977, 980, 981, 982, 983, 984,
        985, 986, 987, 988, 990, 992, 997, 998, 999, 1000, 1001, 1002, 1003, 1004, 1005, 1009, 1010, 1011, 1012,
        1013, 1014, 1015, 1016, 1017, 1018, 1019, 1020, 1021, 1024, 1025, 1026, 1027, 1028, 1029, 1030, 1031, 1032,
        1033, 1034, 1035, 1036, 1037, 1038, 1039, 1040, 1041, 1042, 1043, 1044, 1045, 1046, 1047, 1048, 1050, 1051,
        1052, 1053, 1054, 1055, 1056, 1057, 1058, 1059, 1060, 1061, 1062, 1063, 1064, 1065, 1066, 1067, 1068, 1069,
        1070, 1071, 1075, 1076, 1077, 1078, 1079, 1080, 1081, 1082, 1083, 1084, 1085, 1086, 1087, 1088, 1089, 1090,
        1091, 1092, 1093, 1094, 1095, 1096, 1097, 1098, 1099, 1100, 1101, 1102, 1103, 1104, 1105, 1106, 1107, 1108,
        1109, 1110, 1111, 1112, 1113, 1114, 1115, 1116, 1117, 1118, 1120, 1122, 1123, 1124, 1125, 1126, 1127, 1132,
        1133, 1134, 1135, 1136, 1137, 1138, 1139, 1140, 1141, 1142, 1143, 1144, 1145, 1146, 1147, 1148, 1149, 1150,
        1151, 1152, 1153, 1158, 1159, 1160, 1161, 1162, 1163, 1164, 1165, 1166, 1167, 1168, 1169, 1170, 1171, 1172,
        1173, 1174, 1175, 1176, 1177, 1178, 1179, 1180, 1181, 1182, 1183, 1184, 1185, 1186, 1187, 1188, 1189, 1190,
        1191, 1192, 1193, 1194, 1195, 1196, 1197, 1198, 1199, 1200, 1201, 1205, 1206, 1207, 1223, 1224, 1225, 1228,
        1229, 1230, 1231, 1232, 1233, 1234, 1235, 1236, 1237, 1238, 1239, 1240, 1241, 1242, 1243, 1244, 1245, 1246,
        1247, 1248, 1249, 1250, 1251, 1252, 1253, 1254, 1255, 1256, 1257, 1258, 1259, 1261, 1263, 1265, 1266, 1267,
        1269, 1270, 1271, 1272, 1273, 1274, 1276, 1277, 1278, 1279, 1280, 1281, 1282, 1283, 1284, 1285, 1286, 1287,
        1288, 1289, 1290, 1291, 1292, 1293, 1294, 1295, 1296, 1297, 1298, 1299, 1300, 1301, 1302, 1303, 1304, 1305,
        1306, 1307, 1308, 1309, 1310, 1311, 1312, 1313, 1314, 1315, 1316, 1317, 1318, 1319, 1320, 1322, 1325, 1326,
        1348, 1349, 1350, 1351, 1352, 1353, 1354, 1355, 1356, 1357, 1358, 1359, 1360, 1361, 1362, 1363, 1364, 1365,
        1366, 1367, 1368, 1369, 1370, 1371, 1372, 1373, 1374, 1375, 1376, 1377, 1378, 1379, 1380, 1381, 1382, 1383,
        1384, 1385, 1386, 1387, 1388, 1389, 1390, 1391, 1392, 1393, 1394, 1395, 1431, 1432, 1433, 1434, 1435, 1436,
        1437, 1438, 1439, 1440, 1441, 1442, 1443, 1444, 1445, 1446, 1447, 1448, 1449, 1450, 1451, 1452, 1453, 1454,
        1455, 1456, 1457, 1458, 1459, 1460, 1461, 1462, 1463, 1464, 1471, 1472, 1473, 1496, 1507, 1510, 1511, 1512,
        1513, 1514, 1515, 1516, 1517, 1518, 1519, 1521, 1522, 1523, 1524, 1525, 1526, 1527, 1528, 1529, 1530, 1531,
        1532, 1533, 1534, 1535, 1536, 1537, 1538, 1539, 1540, 1552, 1553, 1554, 1555, 1556, 1557, 1558, 1559, 1560,
        1586, 1588, 1590, 1591, 1592, 1593, 1596, 1597, 1599, 1600, 1601, 1602, 1603, 1604, 1605, 1606, 1607, 1608,
        1609, 1610, 1617, 1618, 1621, 1622, 1623, 1624, 1625, 1626, 1627, 1628, 1629, 1630, 1631, 1632, 1633, 1634,
        1635, 1636, 1637, 1638, 1639, 1640, 1641, 1642, 1643, 1644, 1645, 1646, 1647, 1648, 1649, 1650, 1651, 1652,
        1653, 1654, 1655, 1656, 1657, 1658, 1659, 1660, 1661, 1662, 1663, 1664, 1665, 1666, 1667, 1668, 1669, 1670,
        1671, 1672, 1673, 1674, 1675, 1676, 1677, 1678, 1679, 1680, 1681, 1682, 1683, 1684, 1685, 1686, 1687, 1688,
        1689, 1690, 1691, 1692, 1693, 1694, 1695, 1696, 1697, 1698, 1699, 1700, 1737, 1738, 1739, 1740, 1741, 1742,
        1752, 1753, 1754, 1756, 1757, 1758, 1759, 1760, 1761, 1762, 1763, 1764, 1765, 1766, 1767, 1768, 1769, 1770,
        1771, 1772, 1773, 1774, 1775, 1776, 1777, 1778, 1779, 1780, 1781, 1782, 1783, 1784, 1785, 1786, 1787, 1788,
        1789, 1790, 1791, 1792, 1793, 1794, 1795, 1796, 1797, 1798, 1799, 1800, 1801, 1802, 1803, 1804, 1805, 1806,
        1807, 1808, 1809, 1810, 1820, 1821, 1823, 1824, 1825, 1826, 1827, 1828, 1830, 1831, 1832, 1833, 1834, 1835,
        1836, 1837, 1838, 1839, 1840, 1841, 1842, 1843, 1844, 1845, 1846, 1847, 1848, 1849, 1850, 1851, 1852, 1853,
        1854, 1855, 1856, 1857, 1858, 1860, 1861, 1862, 1863, 1864, 1865, 1866, 1867, 1868, 1869, 1870, 1871, 1872,
        1873, 1874, 1875, 1876, 1877, 1878, 1879, 1880, 1881, 1882, 1883, 1884, 1885, 1886, 1887, 1888, 1889, 1890,
        1891, 1892, 1893, 1894, 1895, 1896, 1897, 1898, 1899, 1900, 1901, 1902, 1908, 1909, 1919, 1920, 1921, 1922,
        1923, 1924, 1925, 1926, 1927, 1928, 1936, 1937, 1938, 1939, 2020, 2021, 2022, 2023, 2024, 2025, 2026, 2027,
        2028, 2029, 2030, 2031, 2032, 2033, 2034, 2035, 2036, 2037, 2038, 2039, 2040, 2041, 2042, 2043, 2044, 2045,
        2046, 2047, 2048, 2049, 2050, 2051, 2052, 2053, 2054, 2055, 2064, 2065, 2070, 2071, 2072, 2073, 2074, 2075,
        2076, 2077, 2078, 2079, 2080, 2081, 2082, 2083, 2084, 2085, 2086, 2087, 2088, 2089, 2090, 2091, 2092, 2093,
        2094, 2095, 2096, 2097, 2098, 2099, 2100, 2101, 2102, 2103, 2104, 2105, 2106, 2107, 2108, 2109, 2110, 2111,
        2112, 2113, 2114, 2115, 2116, 2117, 2118, 2119, 2120, 2121, 2122, 2123, 2124, 2125, 2126, 2127, 2128, 2129,
        2130, 2131, 2132, 2133, 2134, 2135, 2136, 2137, 2138, 2139, 2140, 2141, 2142, 2143, 2144, 2145, 2146, 2147,
        2148, 2149, 2150, 2151, 2152, 2153, 2154, 2155, 2156, 2157, 2158, 2159, 2160, 2161, 2162, 2163, 2164, 2165,
        2166, 2167, 2168, 2169, 2170, 2171, 2172, 2173, 2174, 2175, 2176, 2177, 2178, 2179, 2180, 2181, 2182, 2183,
        2184, 2185, 2186, 2187, 2188, 2189, 2190, 2191, 2192, 2193, 2194, 2195, 2196, 2197, 2198, 2199, 2200, 2201,
        2202, 2203, 2204, 2205, 2206, 2207, 2208, 2209, 2210, 2211, 2212, 2213, 2214, 2215, 2216, 2217, 2218, 2219,
        2220, 2221, 2222, 2223, 2224, 2225, 2226, 2227, 2228, 2229, 2230, 2231, 2232, 2233, 2234, 2235, 2236, 2237,
        2238, 2239, 2240, 2241, 2242, 2243, 2244, 2245, 2246, 2247, 2248, 2249, 2250, 2251, 2252, 2253, 2254, 2255,
        2256, 2257, 2258, 2259, 2260, 2261, 2262, 2263, 2264, 2265, 2266, 2267, 2268, 2269, 2270, 2271, 2272, 2273,
        2274, 2275, 2276, 2277, 2278, 2279, 2280, 2281, 2282, 2283, 2284, 2285, 2286, 2287, 2288, 2289, 2290, 2291,
        2292, 2293, 2294, 2295, 2296, 2297, 2298, 2299, 2300, 2301, 2302, 2303, 2304, 2305, 2306, 2307, 2308, 2309,
        2310, 2311, 2312, 2313, 2314, 2315, 2316, 2317, 2318, 2319, 2320, 2321, 2322, 2323, 2324, 2325, 2326, 2327,
        2328, 2329, 2330, 2331, 2332, 2333, 2334, 2335, 2336, 2337, 2338, 2339, 2340, 2341, 2342, 2343, 2344, 2345,
        2346, 2347, 2348, 2349, 2350, 2351, 2352, 2353, 2354, 2355, 2356, 2357, 2358, 2359, 2360, 2361, 2362, 2363,
        2364, 2365, 2366, 2367, 2368, 2369, 2370, 2371, 2372, 2373, 2374, 2375, 2376, 2377, 2378, 2379, 2380, 2381,
        2382, 2383, 2384, 2385, 2386, 2387, 2388, 2389, 2390, 2391, 2392, 2393, 2394, 2395, 2396, 2397, 2398, 2399,
        2400, 2401, 2402, 2403, 2404, 2405, 2406, 2407, 2408, 2409, 2410, 2411, 2412, 2413, 2414, 2415, 2416, 2417,
        2418, 2419, 2420, 2421, 2422, 2423, 2424, 2425, 2426, 2427, 2428, 2429, 2430, 2431, 2432, 2433, 2434, 2435,
        2436, 2437, 2438, 2439, 2440, 2441, 2442, 2443, 2444, 2445, 2446, 2447, 2448, 2449, 2450, 2451, 2452, 2453,
        2454, 2455, 2456, 2457, 2458, 2459, 2460, 2461, 2462, 2463, 2464, 2465, 2466, 2467, 2468, 2469, 2470, 2471,
        2472, 2473, 2474, 2475, 2476, 2477, 2478, 2479, 2480, 2481, 2482, 2483, 2484, 2485, 2486, 2487, 2488, 2489,
        2490, 2491, 2492, 2493, 2494, 2495, 2496, 2497, 2498, 2499, 2500, 2501, 2502, 2503, 2504, 2505, 2506, 2507,
        2508, 2509, 2510, 2511, 2512, 2513, 2514, 2515, 2516, 2517, 2518, 2519, 2520, 2521, 2522, 2523, 2524, 2525,
        2526, 2527, 2528, 2529, 2530, 2531, 2532, 2533, 2534, 2535, 2536, 2537, 2538, 2539, 2540, 2541, 2542, 2543,
        2544, 2545, 2546, 2547, 2548, 2549, 2550, 2551, 2552, 2553, 2554, 2555, 2556, 2557, 2558, 2559, 2560, 2561,
        2562, 2563, 2564, 2565, 2566, 2567, 2568, 2569, 2570, 2571, 2572, 2573, 2574, 2575, 2576, 2577, 2578, 2579,
        2580, 2581, 2582, 2583, 2584, 2585, 2586, 2587, 2588, 2589, 2590, 2591, 2592, 2593, 2594, 2595, 2596, 2597,
        2598, 2599, 2600, 2601, 2602, 2603, 2604, 2605, 2606, 2607, 2608, 2609, 2610, 2611, 2612, 2613, 2614, 2615,
        2616, 2617, 2618, 2619, 2620, 2621, 2622, 2623, 2624, 2625, 2626, 2627, 2628, 2629, 2630, 2631, 2632, 2633,
        2634, 2635, 2636, 2637, 2638, 2639, 2640, 2641, 2642, 2643, 2644, 2645, 2646, 2647, 2648, 2649, 2650, 2651,
        2652, 2653, 2654, 2655, 2656, 2657, 2658, 2659, 2660, 2661, 2662, 2663, 2664, 2665, 2666, 2667, 2668, 2669,
        2670, 2671, 2672, 2673, 2674, 2675, 2676, 2677, 2678, 2679, 2680, 2681, 2682, 2683, 2684, 2685, 2686, 2687,
        2688, 2689, 2690, 2691, 2692, 2693, 2694, 2695, 2696, 2697, 2698, 2699, 2700, 2703, 2704, 2708, 2709, 2710,
        2711, 2712, 2713, 2714, 2715, 2716, 2717, 2718, 2719, 2720, 2721, 2722, 2723, 2724, 2725, 2726, 2727, 2728,
        2729, 2730, 2731, 2732, 2733, 2734, 2735, 2736, 2737, 2738, 2739, 2740, 2741, 2742, 2743, 2744, 2745, 2746,
        2747, 2748, 2749, 2750, 2751, 2752, 2753, 2754, 2755, 2756, 2757, 2758, 2759, 2760, 2761, 2762, 2763, 2764,
        2765, 2766, 2767, 2768, 2769, 2770, 2773, 2776, 2777, 2778, 2779, 2780, 2781, 2782, 2783, 2784, 2785, 2786,
        2787, 2788, 2789, 2790, 2791, 2792, 2793, 2794, 2795, 2796, 2797, 2798, 2799, 2800, 2801, 2802, 2803, 2804,
        2805, 2806, 2807, 2838, 2839, 2840, 2841, 2842, 2843, 2844, 2845, 2846, 2847, 2848, 2849, 2850, 2851, 2852,
        2853, 2854, 2855, 2856, 2857, 2858, 2859, 2860, 2861, 2862, 2863, 2864, 2865, 2867, 2868, 2869, 2870, 2871,
        2872, 2873, 2874, 2875, 2876, 2877, 2878, 2879, 2880, 2881, 2882, 2883, 2884, 2885, 2886, 2887, 2888, 2889,
        2890, 2891, 2892, 2893, 2894, 2895, 2896, 2897, 2927, 2928, 2929, 2930, 2931, 2932, 2933, 2934, 2935, 2936,
        2937, 2938, 2939, 2940, 2941, 2942, 2943, 2944, 2945, 2946, 2947, 2948, 2949, 2950, 2951, 2952, 2953, 2954,
        2955, 2956, 2957, 2958, 2959, 2960, 2961, 2962, 2963, 2964, 2965, 2966, 2967, 2968, 2969, 2970, 2971, 2972,
        2973, 2974, 2975, 2976, 2977, 2978, 2979, 2980, 2981, 2982, 2983, 2984, 2985, 2986, 2987, 2988, 2989, 2990,
        2991, 2992, 2993, 2994, 2995, 2996, 2997, 2998, 3000, 3001, 3002, 3032, 3038, 3039, 3040, 3041, 3042, 3043,
        3044, 3045, 3046, 3047, 3048, 3049, 3050, 3051, 3052, 3053, 3054, 3055, 3056, 3057, 3058, 3059, 3060, 3061,
        3062, 3063, 3064, 3065, 3066, 3067, 3068, 3069, 3070, 3071, 3072, 3073, 3074, 3075, 3076, 3077, 3078, 3079,
        3080, 3081, 3082, 3083, 3084, 3085, 3086, 3087, 3088, 3089, 3090, 3091, 3092, 3093, 3094, 3095, 3096, 3097,
        3101, 3102, 3103, 3104, 3105, 3106, 3107, 3108, 3109, 3110, 3111, 3112, 3113, 3114, 3115, 3116, 3117, 3118,
        3119, 3120, 3121, 3122, 3123, 3124, 3125, 3126, 3127, 3128, 3129, 3130, 3131, 3132, 3133, 3134, 3135, 3136,
        3137, 3138, 3139, 3140, 3141, 3142, 3143, 3144, 3145, 3146, 3147, 3148, 3149, 3150, 3151, 3152, 3153, 3154,
        3155, 3156, 3157, 3158, 3159, 3160, 3161, 3162, 3163, 3164, 3165, 3166, 3167, 3168, 3169, 3170, 3171, 3172,
        3173, 3174, 3175, 3176, 3177, 3178, 3179, 3180, 3181, 3182, 3183, 3184, 3185, 3186, 3187, 3188, 3189, 3190,
        3191, 3192, 3193, 3194, 3195, 3196, 3197, 3198, 3199, 3200, 3201, 3202, 3203, 3204, 3205, 3206, 3207, 3208,
        3209, 3210, 3211, 3212, 3213, 3214, 3215, 3216, 3217, 3218, 3219, 3220, 3221, 3222, 3223, 3224, 3225, 3226,
        3227, 3228, 3229, 3230, 3231, 3232, 3233, 3234, 3235, 3236, 3237, 3238, 3239, 3240, 3241, 3242, 3243, 3244,
        3245, 3246, 3247, 3248, 3249, 3250, 3251, 3252, 3253, 3254, 3255, 3256, 3257, 3258, 3259, 3260, 3261, 3262,
        3263, 3264, 3265, 3266, 3267, 3268, 3269, 3270, 3271, 3272, 3273, 3274, 3275, 3276, 3277, 3278, 3279, 3280,
        3281, 3282, 3283, 3284, 3285, 3286, 3287, 3288, 3289, 3290, 3291, 3292, 3293, 3294, 3295, 3296, 3297, 3298,
        3299, 3300, 3301, 3302, 3303, 3304, 3305, 3306, 3307, 3308, 3309, 3310, 3311, 3312, 3313, 3314, 3315, 3316,
        3317, 3318, 3319, 3320, 3321, 3322, 3323, 3324, 3325, 3326, 3327, 3328, 3329, 3330, 3331, 3332, 3333, 3334,
        3335, 3336, 3337, 3338, 3339, 3340, 3341, 3342, 3343, 3344, 3345, 3346, 3347, 3348, 3349, 3350, 3351, 3352,
        3353, 3354, 3355, 3356, 3357, 3358, 3359, 3360, 3361, 3362, 3363, 3364, 3365, 3366, 3367, 3368, 3369, 3370,
        3371, 3372, 3373, 3374, 3375, 3376, 3377, 3378, 3379, 3380, 3381, 3382, 3383, 3384, 3385, 3386, 3387, 3388,
        3389, 3390, 3391, 3392, 3393, 3394, 3395, 3396, 3397, 3398, 3399, 3400, 3401, 3402, 3403, 3404, 3405, 3406,
        3407, 3408, 3409, 3410, 3411, 3412, 3413, 3414, 3415, 3416, 3417, 3418, 3419, 3420, 3421, 3422, 3423, 3424,
        3425, 3426, 3427, 3428, 3429, 3430, 3431, 3432, 3433, 3434, 3435, 3436, 3437, 3438, 3439, 3440, 3441, 3442,
        3443, 3444, 3445, 3446, 3447, 3448, 3449, 3450, 3451, 3452, 3453, 3454, 3455, 3456, 3457, 3458, 3459, 3460,
        3461, 3462, 3463, 3464, 3465, 3466, 3467, 3468, 3469, 3470, 3471, 3472, 3473, 3474, 3475, 3476, 3477, 3478,
        3479, 3480, 3481, 3482, 3483, 3484, 3485, 3486, 3487, 3488, 3489, 3490, 3491, 3492, 3493, 3494, 3495, 3496,
        3497, 3498, 3499, 3500, 3501, 3502, 3503, 3504, 3505, 3506, 3507, 3508, 3509, 3510, 3511, 3512, 3513, 3514,
        3515, 3516, 3517, 3518, 3519, 3520, 3521, 3522, 3523, 3524, 3525, 3526, 3527, 3528, 3529, 3530, 3531, 3532,
        3533, 3534, 3535, 3536, 3537, 3538, 3539, 3540, 3541, 3542, 3543, 3544, 3545, 3546, 3547, 3548, 3549, 3550,
        3551, 3552, 3553, 3554, 3555, 3556, 3557, 3558, 3559, 3560, 3561, 3562, 3563, 3564, 3565, 3566, 3567, 3568,
        3569, 3570, 3571, 3572, 3573, 3574, 3575, 3576, 3577, 3578, 3579, 3580, 3581, 3582, 3583, 3584, 3585, 3586,
        3587, 3588, 3589, 3590, 3591, 3592, 3593, 3594, 3595, 3596, 3597, 3598, 3599, 3621, 3622, 3623, 3624, 3625,
        3626, 3627, 3628, 3629, 3630, 3631, 3632, 3633, 3634, 3635, 3636, 3637, 3638, 3639, 3646, 3647, 3648, 3649,
        3650, 3651, 3652, 3653, 3654, 3656, 3657, 3658, 3659, 3700, 3701, 3702, 3703, 3704, 3705, 3706, 3707, 3708,
        3709, 3710, 3711, 3712, 3713, 3714, 3715, 3716, 3717, 3718, 3719, 3720, 3721, 3722, 3723, 3724, 3725, 3726,
        3727, 3728, 3729, 3730, 3731, 3732, 3733, 3734, 3735, 3736, 3737, 3738, 3739, 3740, 3741, 3742, 3743, 3744,
        3745, 3746, 3747, 3748, 3749, 3750, 3751, 3752, 3753, 3754, 3755, 3756, 3757, 3758, 3759, 3760, 3761, 3762,
        3763, 3764, 3765, 3766, 3767, 3768, 3769, 3770, 3771, 3772, 3773, 3774, 3775, 3776, 3777, 3778, 3779, 3780,
        3781, 3782, 3783, 3784, 3785, 3786, 3787, 3788, 3789, 3790, 3791, 3792, 3793, 3794, 3795, 3796, 3797, 3798,
        3799, 3801, 3802, 3803, 3804, 3805, 3806, 3807, 3808, 3809, 3810, 3811, 3812, 3813, 3814, 3815, 3816, 3817,
        3818, 3819, 3820, 3821, 3822, 3823, 3824, 3825, 3826, 3827, 3828, 3829, 3830, 3831, 3832, 3833, 3834, 3835,
        3836, 3837, 3838, 3839, 3840, 3841, 3842, 3843, 3844, 3845, 3846, 3847, 3848, 3849, 3850, 3851, 3852, 3853,
        3854, 3855, 3856, 3857, 3858, 3859, 3860, 3861, 3862, 3863, 3864, 3865, 3866, 3867, 3868, 3869, 3870, 3871,
        3872, 3873, 3874, 3875, 3876, 3877, 3878, 3879, 3880, 3881, 3882, 3883, 3884, 3885, 3886, 3887, 3888, 3889,
        3890, 3891, 3892, 3893, 3894, 3895, 3896, 3897, 3898, 3899, 3900, 3901, 3902, 3903, 3904, 3905, 3906, 3907,
        3908, 3909, 3910, 3911, 3912, 3913, 3914, 3915, 3916, 3917, 3918, 3919, 3920, 3921, 3922, 3923, 3924, 3925,
        3926, 3927, 3928, 3929, 3930, 3931, 3932, 3933, 3934, 3935, 3936, 3937, 3938, 3939, 3940, 3941, 3942, 3943,
        3944, 3945, 3946, 3947, 3948, 3949, 3950, 3951, 3952, 3953, 3954, 3955, 3956, 3957, 3958, 3959, 3960, 3961,
        3962, 3963, 3964, 3965, 3966, 3967, 3968, 3969, 3970, 3971, 3972, 3973, 3974, 3975, 3976, 3977, 3978, 3979,
        3980, 3981, 3982, 3983, 3984, 3985, 3986, 3987, 3988, 3989, 3990, 3991, 3992, 3993, 3994, 3995, 3996, 3997,
        3998, 3999, 4000, 4001, 4002, 4003, 4004, 4005, 4006, 4007, 4008, 4009, 4010, 4011, 4012, 4013, 4014, 4015,
        4016, 4017, 4018, 4019, 4020, 4021, 4022, 4023, 4024, 4025, 4026, 4027, 4028, 4029, 4030, 4031, 4032, 4033,
        4034, 4035, 4036, 4037, 4038, 4039, 4040, 4041, 4042, 4043, 4044, 4045, 4046, 4047, 4048, 4049, 4050, 4051,
        4052, 4053, 4054, 4055, 4056, 4057, 4058, 4059, 4060, 4061, 4062, 4063, 4064, 4065, 4066, 4067, 4068, 4069,
        4070, 4071, 4072, 4073, 4074, 4075, 4076, 4077, 4078, 4079, 4080, 4081, 4082, 4083, 4084, 4085, 4086, 4087,
        4088, 4089, 4090, 4091, 4092, 4093, 4094, 4095, 4096, 4097, 4098, 4099, 4100, 4101, 4102, 4103, 4104, 4105,
        4106, 4107, 4108, 4109, 4110, 4111, 4112, 4113, 4114, 4115, 4116, 4117, 4118, 4119, 4120, 4121, 4122, 4123,
        4124, 4125, 4126, 4127, 4128, 4129, 4130, 4131, 4132, 4133, 4134, 4135, 4136, 4137, 4138, 4139, 4140, 4141,
        4142, 4143, 4144, 4145, 4146, 4147, 4148, 4149, 4150, 4151, 4152, 4153, 4154, 4155, 4156, 4157, 4158, 4159,
        4160, 4161, 4162, 4163, 4164, 4165, 4166, 4167, 4168, 4169, 4170, 4171, 4172, 4173, 4174, 4175, 4176, 4177,
        4178, 4179, 4180, 4181, 4182, 4183, 4184, 4185, 4186, 4187, 4188, 4189, 4190, 4191, 4192, 4193, 4194, 4195,
        4196, 4197, 4198, 4199, 4200, 4201, 4202, 4203, 4204, 4205, 4206, 4207, 4208, 4209, 4210, 4211, 4212, 4213,
        4214, 4215, 4216, 4217, 4218, 4219, 4220, 4221, 4222, 4223, 4224, 4225, 4226, 4227, 4228, 4229, 4230, 4231,
        4232, 4233, 4234, 4235, 4236, 4237, 4238, 4239, 4240, 4241, 4242, 4243, 4244, 4245, 4246, 4247, 4248, 4249,
        4250, 4251, 4252, 4253, 4254, 4255, 4256, 4257, 4258, 4259, 4260, 4261, 4262, 4263, 4264, 4265, 4266, 4267,
        4268, 4269, 4270, 4271, 4272, 4273, 4274, 4275, 4276, 4277, 4278, 4279, 4280, 4281, 4282, 4283, 4284, 4285,
        4286, 4287, 4288, 4289, 4290, 4291, 4292, 4293, 4294, 4295, 4296, 4297, 4298, 4299, 4300, 4301, 4302, 4303,
        4304, 4305, 4306, 4307, 4308, 4309, 4310, 4311, 4312, 4313, 4314, 4315, 4316, 4317, 4318, 4319, 4320, 4321,
        4322, 4323, 4324, 4325, 4326, 4327, 4328, 4329, 4330, 4331, 4332, 4333, 4334, 4335, 4336, 4337, 4338, 4339,
        4340, 4341, 4342, 4343, 4344, 4345, 4346, 4347, 4348, 4349, 4350, 4351, 4352, 4353, 4354, 4355, 4356, 4357,
        4358, 4359, 4360, 4361, 4362, 4363, 4364, 4365, 4366, 4367, 4368, 4369, 4370, 4371, 4372, 4373, 4374, 4375,
        4376, 4377, 4378, 4379, 4380, 4381, 4382, 4383, 4384, 4385
    };
    static const std::unordered_set<int> s_objectFilter = {
        16, 17, 221, 743, 744, 899, 900, 915, 1006, 32, 33, 29, 30, 104, 105, 717, 718, 1007, 1520, 2903,
        3029, 3030, 3031, 2999, 3606, 3612, 3009, 3010, 3014, 3015, 3021, 3020, 1818, 1819, 1612, 1613, 3608
    };

    inline double speedValue() {
        return std::clamp(Mod::get()->getSettingValue<double>("speed-value"), 0.05, 2.0);
    }
    inline bool speedActive() {
        return speedOn && std::abs(speedValue() - 1.0) > 0.001;
    }

    inline void applyMusicPitch(float scale) {
        auto engine = FMODAudioEngine::sharedEngine();
        if (!engine || !engine->m_system) return;
        FMOD::ChannelGroup* master = nullptr;
        if (engine->m_system->getMasterChannelGroup(&master) == FMOD_OK && master) {
            master->setPitch(scale);
        }
    }

    inline void applyTimeScale(CCScheduler* sch = nullptr) {
        if (!sch) sch = CCDirector::get()->getScheduler();
        if (!sch) return;
        float target = speedActive() ? static_cast<float>(speedValue()) : 1.f;
        if (std::abs(sch->getTimeScale() - target) > 0.0001f) sch->setTimeScale(target);
        applyMusicPitch(target);
    }
    inline void resetTimeScale(CCScheduler* sch = nullptr) {
        if (!sch) sch = CCDirector::get()->getScheduler();
        if (sch && std::abs(sch->getTimeScale() - 1.f) > 0.0001f) sch->setTimeScale(1.f);
        applyMusicPitch(1.f);
    }

    inline void resetNoclipStats() {
        noclipDeaths = 0;
        noclipDeadFrames = 0;
        noclipDeadLastFrame = false;
        noclipAccuracy = 100.0;
    }

    inline bool botActive() {
        return recording || playing || (noclip && noclipDeaths > 0) || speedActive() || tpsOn;
    }
    inline bool setB(char const* key) {
        if (Mod::get()->hasSetting(key)) return Mod::get()->getSettingValue<bool>(key);
        return false;
    }
    inline bool setBDef(char const* key, bool def) {
        if (Mod::get()->hasSetting(key)) return Mod::get()->getSettingValue<bool>(key);
        return def;
    }
    inline void clickSound() {
        if (setB("click-sounds"))
            FMODAudioEngine::sharedEngine()->playEffect("playSound_01.ogg", 1.f, 0.f, 1.f);
    }
    inline int frameOf(GJBaseGameLayer* l) { return static_cast<int>(l->m_gameState.m_currentProgress); }

    inline std::string endMessage() {
        std::string m = Mod::get()->getSettingValue<std::string>("end-message");
        size_t a = m.find_first_not_of(" \t");
        size_t b = m.find_last_not_of(" \t");
        m = (a == std::string::npos) ? "" : m.substr(a, b - a + 1);
        if (m.empty()) m = "Completed with macro - soggy Bot";
        if (m.size() > 40) m = m.substr(0, 40);
        return m;
    }

    inline ThemeInfo theme() {
        auto name = Mod::get()->hasSetting("theme")
            ? Mod::get()->getSettingValue<std::string>("theme")
            : std::string("Cat");
        if (name == "GD Style") return {"GJ_square01.png", false};
        return {"square02_001.png", true};
    }

    inline fs::path dir() {
        auto d = fs::path(Mod::get()->getSaveDir().string()) / "macros";
        std::error_code ec; fs::create_directories(d, ec);
        return d;
    }
    inline fs::path exportsDir() {
        auto d = fs::path(Mod::get()->getSaveDir().string()) / "exports";
        std::error_code ec; fs::create_directories(d, ec);
        return d;
    }
    inline std::string clean(std::string n) {
        std::string o;
        for (char c : n) {
            auto u = static_cast<unsigned char>(c);
            if (u >= 128 || isalnum(u) || c == ' ' || c == '_' || c == '-') o += c;
        }
        return o;
    }
    inline std::string levelName() {
        if (auto pl = PlayLayer::get()) {
            if (pl->m_level) return clean(std::string(pl->m_level->m_levelName));
        }
        return "";
    }
    inline std::string jsonEscape(std::string const& s) {
        std::string o;
        for (char c : s) { if (c == '"' || c == '\\') o += '\\'; o += c; }
        return o;
    }

    inline bool readMacroStream(std::istream& f, std::vector<Action>& m) {
        std::string line;
        while (std::getline(f, line)) {
            std::istringstream ls(line);
            int fr, b, d, p;
            if (!(ls >> fr >> b >> d >> p)) continue;
            Action a{fr, b, d != 0, p != 0};
            float x, y, rot, yv; int fx;
            if (ls >> x >> y >> rot >> yv >> fx) {
                a.x = x; a.y = y; a.rot = rot; a.yv = yv; a.fix = fx != 0;
            }
            m.push_back(a);
        }
        std::sort(m.begin(), m.end(), [](auto& x, auto& y){ return x.frame < y.frame; });
        return !m.empty();
    }
    inline bool hasCoords(std::vector<Action> const& m) {
        for (auto const& a : m) if (a.fix) return true;
        return false;
    }
    inline void applyLoadedMacro(std::vector<Action> m, std::string const& name, bool forceInputOnly = false) {
        bool coords = hasCoords(m);
        inputOnlyMacro = forceInputOnly || !coords;
        macro = std::move(m);
        idx = 0;
        lastFrame = -1;
        fixStarted = false;
        macroName = name;
    }
    inline bool writeCoordsMacroFile(fs::path const& outPath, std::vector<Action> const& list) {
        std::ofstream f(outPath);
        if (!f) return false;
        f << std::setprecision(9);
        for (auto const& a : list) {
            f << a.frame << ' ' << a.button << ' ' << (a.down ? 1 : 0) << ' ' << (a.p1 ? 1 : 0) << ' '
              << a.x << ' ' << a.y << ' ' << a.rot << ' ' << a.yv << ' ' << (a.fix ? 1 : 0) << '\n';
        }
        return static_cast<bool>(f);
    }
    inline bool writeXdInputsFile(fs::path const& outPath, std::string const& name, std::vector<Action> const& list) {
        std::ofstream f(outPath);
        if (!f) return false;
        int last = list.empty() ? 0 : list.back().frame;
        f << "{\"author\":\"\",\"botInfo\":{\"name\":\"soggy Bot\",\"version\":\"1.5.0\"},"
          << "\"description\":\"\",\"duration\":" << (last / static_cast<double>(BASE_TPS)) << ",\"gameVersion\":2.2091,"
          << "\"framerate\":" << static_cast<double>(BASE_TPS) << ".0,\"inputs\":[";
        for (size_t i = 0; i < list.size(); i++) {
            auto const& a = list[i];
            if (i) f << ',';
            f << "{\"btn\":" << a.button << ",\"down\":" << (a.down ? "true" : "false")
              << ",\"frame\":" << a.frame << ",\"2p\":" << (a.p1 ? "false" : "true") << "}";
        }
        f << "],\"levelInfo\":{\"id\":0,\"name\":\"" << jsonEscape(name) << "\"},"
          << "\"seed\":0,\"coins\":0,\"ldm\":false,\"version\":1}";
        return static_cast<bool>(f);
    }
    inline bool saveWithCoords(std::string const& name) {
        auto n = clean(name);
        if (n.empty()) return false;
        if (!writeCoordsMacroFile(dir() / (n + ".macro"), macro)) return false;
        macroName = n;
        inputOnlyMacro = false;
        return true;
    }
    inline bool removeEntry(fs::path const& p) {
        std::error_code ec;
        return fs::remove(p, ec);
    }

    inline bool readNum(std::string const& obj, std::string const& key, long long& out) {
        auto p = obj.find("\"" + key + "\"");
        if (p == std::string::npos) return false;
        p = obj.find(':', p);
        if (p == std::string::npos) return false;
        p++;
        while (p < obj.size() && obj[p] == ' ') p++;
        try { out = std::stoll(obj.substr(p)); } catch (...) { return false; }
        return true;
    }
    inline bool readBool(std::string const& obj, std::string const& key, bool& out) {
        auto p = obj.find("\"" + key + "\"");
        if (p == std::string::npos) return false;
        p = obj.find(':', p);
        if (p == std::string::npos) return false;
        p++;
        while (p < obj.size() && obj[p] == ' ') p++;
        out = obj.compare(p, 4, "true") == 0;
        return true;
    }

    inline bool parseGdr2Binary(fs::path const& path, std::vector<Action>& outMacro, std::string& outName) {
        std::ifstream f(path, std::ios::binary);
        if (!f) {
            importError = "Could not open binary GDR file.";
            return false;
        }
        std::vector<std::uint8_t> data((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        if (data.size() < 4 || data[0] != 'G' || data[1] != 'D' || data[2] != 'R') {
            importError = "Unsupported GDR format.";
            return false;
        }

        GDR2Reader reader(data);
        char magic[3]{};
        if (!reader.readBytes(magic, sizeof(magic))) return false;

        uint64_t version = 0;
        if (!reader.readVarint(version) || version != 2) {
            importError = "Unsupported GDR binary version.";
            return false;
        }

        std::string inputTag, author, desc, botName, levelNameStr;
        float duration = 0.f;
        double framerate = 240.0;
        int gameVersion = 0, replaySeed = 0, coins = 0, botVersion = 0, levelId = 0;
        bool ldm = false, platformer = false;

        if (!reader.readString(inputTag) || !reader.readString(author) ||
            !reader.readString(desc) || !reader.readBE(duration) ||
            !reader.readVarint(gameVersion) || !reader.readBE(framerate) ||
            !reader.readVarint(replaySeed) || !reader.readVarint(coins) ||
            !reader.readBool(ldm) || !reader.readBool(platformer) ||
            !reader.readString(botName) || !reader.readVarint(botVersion) ||
            !reader.readVarint(levelId) || !reader.readString(levelNameStr)) {
            importError = "Corrupted GDR2 header.";
            return false;
        }

        size_t extensionSize = 0;
        if (!reader.readVarint(extensionSize) || !reader.skip(extensionSize)) return false;

        size_t deathCount = 0;
        if (!reader.readVarint(deathCount)) return false;
        for (size_t i = 0; i < deathCount; ++i) {
            uint64_t delta = 0;
            if (!reader.readVarint(delta)) return false;
        }

        size_t inputCount = 0, p1InputCount = 0;
        if (!reader.readVarint(inputCount) || !reader.readVarint(p1InputCount) || p1InputCount > inputCount) {
            importError = "Invalid GDR2 input counts.";
            return false;
        }

        double fps = framerate > 0.0 ? framerate : static_cast<double>(BASE_TPS);
        double scale = static_cast<double>(BASE_TPS) / fps;
        bool hasInputExtensions = !inputTag.empty();

        std::vector<Action> m;
        m.reserve(inputCount);
        uint64_t p1Frame = 0, p2Frame = 0;

        for (size_t i = 0; i < inputCount; ++i) {
            uint64_t packed = 0;
            if (!reader.readVarint(packed)) return false;
            bool player2 = i >= p1InputCount;
            uint64_t& frameBase = player2 ? p2Frame : p1Frame;
            uint64_t delta = platformer ? (packed >> 3) : (packed >> 1);
            int button = platformer ? static_cast<int>((packed >> 1) & 0b11) : 1;
            bool down = (packed & 1) != 0;
            frameBase += delta;

            int scaledFrame = static_cast<int>(std::llround(static_cast<double>(frameBase) * scale));
            m.push_back(Action{scaledFrame, button, down, !player2});

            if (hasInputExtensions) {
                size_t inputExtSize = 0;
                if (!reader.readVarint(inputExtSize) || !reader.skip(inputExtSize)) return false;
            }
        }

        if (m.empty()) return false;
        std::sort(m.begin(), m.end(), [](auto& x, auto& y){ return x.frame < y.frame; });
        outName = clean(path.stem().string());
        if (outName.empty()) outName = "imported_gdr2";
        outMacro = std::move(m);
        return true;
    }

    inline bool parseGdrMsgpack(fs::path const& path, std::vector<Action>& outMacro, std::string& outName) {
        importError.clear();
        std::ifstream f(path, std::ios::binary);
        if (!f) {
            importError = "Could not open GDR MessagePack file.";
            return false;
        }
        std::vector<std::uint8_t> data((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        if (data.empty()) {
            importError = "Unsupported GDR format.";
            return false;
        }

        MsgPackReader reader(data);
        MsgPackReader::Value root;
        if (!reader.readValue(root, 0) || root.type != MsgPackReader::Value::Type::Map) {
            importError = "Unsupported GDR format.";
            return false;
        }

        double framerate = static_cast<double>(BASE_TPS);
        if (auto const* fpsVal = root.find("framerate")) {
            double tmp = 0.0;
            if (fpsVal->asDouble(tmp) && tmp > 0.0) {
                framerate = tmp;
            }
        }
        double scale = static_cast<double>(BASE_TPS) / framerate;

        auto const* inputsVal = root.find("inputs");
        if (!inputsVal || inputsVal->type != MsgPackReader::Value::Type::Array || inputsVal->arr.empty()) {
            importError = "Unsupported GDR format.";
            return false;
        }

        std::vector<Action> m;
        m.reserve(inputsVal->arr.size());

        for (auto const& item : inputsVal->arr) {
            if (item.type != MsgPackReader::Value::Type::Map) continue;

            int64_t frameRaw = 0;
            int64_t btnRaw = 1;
            bool down = true;
            bool is2P = false;
            double subframe = 0.0;

            if (auto const* v = item.find("frame")) {
                if (!v->asInt64(frameRaw)) continue;
            } else {
                continue;
            }
            if (auto const* v = item.find("btn")) {
                v->asInt64(btnRaw);
            }
            if (auto const* v = item.find("down")) {
                v->asBool(down);
            }
            if (auto const* v = item.find("2p")) {
                v->asBool(is2P);
            }
            if (auto const* v = item.find("subframe")) {
                v->asDouble(subframe);
            }

            int frame = static_cast<int>(std::llround((static_cast<double>(frameRaw) + subframe) * scale));
            Action act{frame, static_cast<int>(btnRaw), down, !is2P};
            act.subframe = subframe;
            m.push_back(act);
        }

        if (m.empty()) {
            importError = "Unsupported GDR format.";
            return false;
        }

        std::sort(m.begin(), m.end(), [](auto& x, auto& y) { return x.frame < y.frame; });
        outName = clean(path.stem().string());
        if (outName.empty()) outName = "imported";
        outMacro = std::move(m);
        return true;
    }

    inline void writeVarint(std::ostream& out, uint64_t value) {
        while (true) {
            uint8_t byte = static_cast<uint8_t>(value & 0x7F);
            value >>= 7;
            if (value != 0) {
                byte |= 0x80;
                out.put(static_cast<char>(byte));
            } else {
                out.put(static_cast<char>(byte));
                break;
            }
        }
    }

    inline void writeGdrString(std::ostream& out, std::string const& s) {
        writeVarint(out, static_cast<uint64_t>(s.size()));
        if (!s.empty()) {
            out.write(s.data(), static_cast<std::streamsize>(s.size()));
        }
    }

    template <typename T>
    inline void writeBE(std::ostream& out, T value) {
        static_assert(std::is_trivially_copyable_v<T>);
        using UInt = std::conditional_t<sizeof(T) == 4, uint32_t, uint64_t>;
        auto bits = std::bit_cast<UInt>(value);
        if constexpr (std::endian::native == std::endian::little) {
            bits = std::byteswap(bits);
        }
        out.write(reinterpret_cast<char const*>(&bits), sizeof(bits));
    }

    inline bool writeGdr2File(fs::path const& outPath, std::string const& name, std::vector<Action> const& list) {
        std::ofstream f(outPath, std::ios::binary | std::ios::trunc);
        if (!f) return false;

        std::vector<Action> p1Inputs;
        std::vector<Action> p2Inputs;
        p1Inputs.reserve(list.size());
        p2Inputs.reserve(list.size());
        int lastFrameVal = 0;

        for (auto const& a : list) {
            int frame = std::max(0, a.frame);
            if (frame > lastFrameVal) lastFrameVal = frame;
            Action copy = a;
            copy.frame = frame;
            if (a.p1) p1Inputs.push_back(copy);
            else p2Inputs.push_back(copy);
        }

        std::stable_sort(p1Inputs.begin(), p1Inputs.end(), [](Action const& a, Action const& b) {
            return a.frame < b.frame;
        });
        std::stable_sort(p2Inputs.begin(), p2Inputs.end(), [](Action const& a, Action const& b) {
            return a.frame < b.frame;
        });

        float duration = static_cast<float>(static_cast<double>(lastFrameVal) / static_cast<double>(BASE_TPS));
        double framerate = static_cast<double>(BASE_TPS);

        f.write("GDR", 3);
        writeVarint(f, 2);

        writeGdrString(f, "");
        writeGdrString(f, "");
        writeGdrString(f, "");

        writeBE(f, duration);
        writeVarint(f, 0);
        writeBE(f, framerate);

        writeVarint(f, 0);
        writeVarint(f, 0);
        f.put(0);
        f.put(0);

        writeGdrString(f, "soggy Bot");
        writeVarint(f, 1);
        writeVarint(f, 0);
        writeGdrString(f, name);

        writeVarint(f, 0);
        writeVarint(f, 0);

        uint64_t totalCount = static_cast<uint64_t>(p1Inputs.size() + p2Inputs.size());
        uint64_t p1Count = static_cast<uint64_t>(p1Inputs.size());
        writeVarint(f, totalCount);
        writeVarint(f, p1Count);

        int prevFrame = 0;
        for (auto const& a : p1Inputs) {
            uint64_t delta = static_cast<uint64_t>(std::max(0, a.frame - prevFrame));
            prevFrame = a.frame;
            uint64_t packed = (delta << 1) | (a.down ? 1ULL : 0ULL);
            writeVarint(f, packed);
        }

        prevFrame = 0;
        for (auto const& a : p2Inputs) {
            uint64_t delta = static_cast<uint64_t>(std::max(0, a.frame - prevFrame));
            prevFrame = a.frame;
            uint64_t packed = (delta << 1) | (a.down ? 1ULL : 0ULL);
            writeVarint(f, packed);
        }

        f.flush();
        if (!f) return false;
        f.close();

        std::vector<Action> verified;
        std::string verifiedName;
        std::string prevError = importError;
        bool ok = parseGdr2Binary(outPath, verified, verifiedName);
        importError = prevError;

        if (!ok || verified.size() != list.size()) {
            removeEntry(outPath);
            return false;
        }

        std::vector<int> expectedFrames;
        std::vector<int> actualFrames;
        expectedFrames.reserve(list.size());
        actualFrames.reserve(verified.size());
        for (auto const& a : list) expectedFrames.push_back(std::max(0, a.frame));
        for (auto const& a : verified) actualFrames.push_back(a.frame);
        std::sort(expectedFrames.begin(), expectedFrames.end());
        std::sort(actualFrames.begin(), actualFrames.end());

        if (expectedFrames != actualFrames) {
            removeEntry(outPath);
            return false;
        }

        return true;
    }

    inline bool parseXdJson(fs::path const& path, std::vector<Action>& outMacro, std::string& outName) {
        std::ifstream f(path, std::ios::binary);
        if (!f) return false;
        std::stringstream ss; ss << f.rdbuf();
        std::string s = ss.str();

        if (s.size() >= 3 &&
            static_cast<unsigned char>(s[0]) == 0xEF &&
            static_cast<unsigned char>(s[1]) == 0xBB &&
            static_cast<unsigned char>(s[2]) == 0xBF) {
            s.erase(0, 3);
        }

        long long fps = BASE_TPS;
        readNum(s, "framerate", fps);
        if (fps <= 0) fps = BASE_TPS;
        double scale = static_cast<double>(BASE_TPS) / static_cast<double>(fps);
        auto p = s.find("\"inputs\"");
        if (p == std::string::npos) return false;
        p = s.find('[', p);
        if (p == std::string::npos) return false;
        std::vector<Action> m;
        while (true) {
            auto a = s.find('{', p);
            auto end = s.find(']', p);
            if (a == std::string::npos || (end != std::string::npos && end < a)) break;
            auto b = s.find('}', a);
            if (b == std::string::npos) break;
            auto obj = s.substr(a, b - a + 1);
            long long fr = 0, btn = 1; bool down = true, p2 = false;
            readNum(obj, "frame", fr); readNum(obj, "btn", btn);
            readBool(obj, "down", down); readBool(obj, "2p", p2);
            double sub = 0.0;
            auto sp = obj.find("\"subframe\"");
            if (sp != std::string::npos) {
                sp = obj.find(':', sp);
                if (sp != std::string::npos) {
                    try { sub = std::stod(obj.substr(sp + 1)); } catch (...) { sub = 0.0; }
                }
            }
            int frame = static_cast<int>(std::llround((static_cast<double>(fr) + sub) * scale));
            Action act{frame, static_cast<int>(btn), down, !p2};
            act.subframe = sub;
            m.push_back(act);
            p = b + 1;
        }
        if (m.empty()) return false;
        std::sort(m.begin(), m.end(), [](auto& x, auto& y){ return x.frame < y.frame; });
        auto fn = path.filename().string();
        std::string lower = toLowerCopy(fn);
        if (endsWith(lower, ".gdr.json")) fn = fn.substr(0, fn.size() - 9);
        else fn = path.stem().string();
        outName = clean(fn);
        if (outName.empty()) outName = "imported";
        outMacro = std::move(m);
        return true;
    }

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
}

namespace BotMusic {
    struct Track {
        std::string path;
        double bpm = 128.0;
    };

    inline std::vector<Track> playlist;
    inline int currentIndex = -1;
    inline bool isPlaying = false;
    inline float pitch = 1.0f;
    inline unsigned int durationMs = 0;
    inline unsigned int positionMs = 0;
    inline bool draggingSeek = false;

    inline FMOD::Sound* sound = nullptr;
    inline FMOD::Channel* channel = nullptr;

    inline fs::path playlistFile() {
        auto d = fs::path(Mod::get()->getSaveDir().string()) / "music";
        std::error_code ec;
        fs::create_directories(d, ec);
        return d / "playlist.txt";
    }

    inline void savePlaylist() {
        std::ofstream f(playlistFile(), std::ios::trunc);
        if (!f) return;
        for (auto const& t : playlist) {
            f << t.bpm << '\t' << t.path << '\n';
        }
    }

    inline void loadPlaylist() {
        playlist.clear();
        std::ifstream f(playlistFile());
        if (!f) return;
        std::string line;
        while (std::getline(f, line)) {
            if (line.empty()) continue;
            auto p = line.find('\t');
            if (p == std::string::npos) continue;
            Track t;
            try { t.bpm = std::stod(line.substr(0, p)); } catch (...) { t.bpm = 128.0; }
            t.path = line.substr(p + 1);
            std::error_code ec;
            if (fs::exists(t.path, ec)) playlist.push_back(std::move(t));
        }
        if (!playlist.empty() && currentIndex < 0) currentIndex = 0;
    }

    inline void releaseSound() {
        if (channel) {
            channel->stop();
            channel = nullptr;
        }
        if (sound) {
            sound->release();
            sound = nullptr;
        }
        durationMs = 0;
        positionMs = 0;
        isPlaying = false;
    }

    inline void applyPitch() {
        if (!channel) return;
        float rate = 44100.f;
        if (sound) {
            float defFreq = 44100.f;
            if (sound->getDefaults(&defFreq, nullptr) == FMOD_OK && defFreq > 0.f) {
                rate = defFreq;
            }
        }
        channel->setFrequency(rate * pitch);
    }

    inline bool playIndex(int idx) {
        if (idx < 0 || idx >= static_cast<int>(playlist.size())) return false;
        auto engine = FMODAudioEngine::sharedEngine();
        if (!engine || !engine->m_system) return false;

        releaseSound();
        currentIndex = idx;
        auto const& tr = playlist[currentIndex];

        FMOD_RESULT res = engine->m_system->createSound(
            tr.path.c_str(),
            FMOD_DEFAULT | FMOD_CREATESTREAM,
            nullptr,
            &sound
        );
        if (res != FMOD_OK || !sound) return false;

        unsigned int len = 0;
        sound->getLength(&len, FMOD_TIMEUNIT_MS);
        durationMs = len;
        positionMs = 0;

        res = engine->m_system->playSound(sound, nullptr, false, &channel);
        if (res != FMOD_OK || !channel) {
            releaseSound();
            return false;
        }
        applyPitch();
        isPlaying = true;
        return true;
    }

    inline void addAndPlayFile(fs::path const& p) {
        if (playlist.empty()) loadPlaylist();
        playlist.push_back(Track{p.string(), 128.0});
        savePlaylist();
        playIndex(static_cast<int>(playlist.size()) - 1);
    }

    inline void togglePause() {
        if (!channel) {
            if (!playlist.empty()) playIndex(std::max(0, currentIndex));
            return;
        }
        bool paused = false;
        channel->getPaused(&paused);
        channel->setPaused(!paused);
        isPlaying = paused;
    }

    inline void nextTrack() {
        if (playlist.empty()) return;
        playIndex((currentIndex + 1) % static_cast<int>(playlist.size()));
    }

    inline void prevTrack() {
        if (playlist.empty()) return;
        int n = static_cast<int>(playlist.size());
        playIndex((currentIndex - 1 + n) % n);
    }

    inline void seekMs(unsigned int ms) {
        if (!channel) return;
        ms = std::min(ms, durationMs);
        channel->setPosition(ms, FMOD_TIMEUNIT_MS);
        positionMs = ms;
    }

    inline void seekDelta(int deltaMs) {
        long long target = static_cast<long long>(positionMs) + deltaMs;
        if (target < 0) target = 0;
        seekMs(static_cast<unsigned int>(target));
    }

    inline void tick() {
        if (!channel) return;
        bool playingNow = false;
        if (channel->isPlaying(&playingNow) != FMOD_OK || !playingNow) {
            bool paused = false;
            channel->getPaused(&paused);
            if (!paused && isPlaying && !playlist.empty()) {
                nextTrack();
            }
            return;
        }
        unsigned int pos = 0;
        if (channel->getPosition(&pos, FMOD_TIMEUNIT_MS) == FMOD_OK && !draggingSeek) {
            positionMs = pos;
        }
    }

    inline std::string fmtTime(unsigned int ms) {
        unsigned int sec = ms / 1000;
        return fmt::format("{}:{:02d}", sec / 60, sec % 60);
    }
}

namespace GatoPathFinder {
    struct State {
        bool running = false;
        bool handlingDeath = false;
        bool previousPlaying = false;
        int bestFrame = 0;
        int currentAttemptBest = 0;
        int backtrackStep = 4;
        int maxShiftPerAction = 6;
        int maxActionsBack = 8;
        int warmupFrames = 12;
        int minActionFrame = 6;
        int minProgressForRecord = 2;
        int minSolveFrame = 30;
        int searchWindowFrames = 120;
        int addAttempts = 0;
        int maxAddedActions = 24;
        int restartSerial = 0;
        int lastHandledDeathSerial = -1;
        bool attemptArmed = false;
        bool spawnCaptured = false;
        CCPoint spawnPoint = CCPointZero;
        std::unordered_map<std::string, int> shiftAttempts;
    };

    inline State& get() {
        static State s;
        return s;
    }

    inline bool isRunning() { return get().running; }

    inline std::string actionKey(Action const& a) {
        return fmt::format("{}:{}:{}:{}", a.frame, a.button, a.p1 ? 1 : 2, a.down ? 1 : 0);
    }

    inline void clearActionFix(Action& a) {
        a.fix = false;
        a.x = 0.f;
        a.y = 0.f;
        a.rot = 0.f;
        a.yv = 0.f;
    }

    inline void insertSorted(std::vector<Action>& list, Action const& act) {
        auto it = std::upper_bound(list.begin(), list.end(), act,
            [](Action const& l, Action const& r) { return l.frame < r.frame; });
        list.insert(it, act);
    }

    inline bool hasExactAction(std::vector<Action> const& list, Action const& act) {
        return std::any_of(list.begin(), list.end(), [&](Action const& e) {
            return e.frame == act.frame && e.button == act.button &&
                   e.p1 == act.p1 && e.down == act.down;
        });
    }

    inline bool shiftCandidate(std::vector<Action>& list, State& st,
                               int frameFloor, int frameLimit, int mode) {
        int considered = 0;
        for (int i = static_cast<int>(list.size()) - 1; i >= 0; --i) {
            Action act = list[i];
            if (act.frame > frameLimit) continue;
            if (act.frame < frameFloor) break;

            bool match = false;
            if (mode == 0) match = (act.button == 1 && act.down);
            else if (mode == 1) match = act.down;
            else match = true;
            if (!match) continue;

            if (++considered > st.maxActionsBack) break;

            std::string key = actionKey(act);
            int tries = st.shiftAttempts[key];
            if (tries >= st.maxShiftPerAction) continue;

            int oldFrame = act.frame;
            int newFrame = std::max(st.minActionFrame, oldFrame - st.backtrackStep * (tries + 1));
            if (i > 0) newFrame = std::max(newFrame, list[i - 1].frame + 1);
            if (newFrame >= oldFrame) continue;

            act.frame = newFrame;
            clearActionFix(act);

            list.erase(list.begin() + i);
            insertSorted(list, act);

            st.shiftAttempts.erase(key);
            st.shiftAttempts[actionKey(act)] = tries + 1;
            return true;
        }
        return false;
    }

    inline void stop(std::string const& msg = "", bool error = false) {
        auto& st = get();
        if (!st.running && msg.empty()) return;
        st.running = false;
        st.handlingDeath = false;
        Bot::playing = st.previousPlaying;
        if (!msg.empty()) {
            Notification::create(msg, error ? NotificationIcon::Error : NotificationIcon::Success)->show();
        }
    }

    inline void start(PlayLayer* pl) {
        if (!pl) return;
        auto& st = get();
        if (st.running) return;

        st.running = true;
        st.handlingDeath = false;
        st.previousPlaying = Bot::playing;
        st.bestFrame = 0;
        st.currentAttemptBest = 0;
        st.addAttempts = 0;
        st.shiftAttempts.clear();
        st.restartSerial = 0;
        st.lastHandledDeathSerial = -1;
        st.attemptArmed = false;
        st.spawnCaptured = false;
        st.spawnPoint = CCPointZero;

        Bot::recording = false;
        Bot::playing = true;
        Bot::idx = 0;
        Bot::lastFrame = -1;
        Bot::fixStarted = false;

        if (pl->m_isPaused) {
            if (auto pause = CCDirector::get()->getRunningScene()->getChildByType<PauseLayer>(0)) {
                pause->onResume(nullptr);
            }
        }
        pl->resetLevel();
        Notification::create("PathFinder started", NotificationIcon::Info)->show();
    }

    inline void onFrame(PlayLayer* pl, int frame) {
        auto& st = get();
        if (!st.running) return;

        if (frame <= 1) {
            st.attemptArmed = false;
            st.spawnCaptured = false;
        }
        if (pl && pl->m_player1) {
            if (!st.spawnCaptured) {
                st.spawnPoint = pl->m_player1->getPosition();
                st.spawnCaptured = true;
            }
            if (!st.attemptArmed) {
                auto pos = pl->m_player1->getPosition();
                if (std::abs(pos.x - st.spawnPoint.x) > 24.f ||
                    std::abs(pos.y - st.spawnPoint.y) > 24.f ||
                    frame >= st.minSolveFrame) {
                    st.attemptArmed = true;
                }
            }
        } else if (frame >= st.minSolveFrame) {
            st.attemptArmed = true;
        }

        if (frame > st.currentAttemptBest) st.currentAttemptBest = frame;
        if (frame > st.warmupFrames) st.lastHandledDeathSerial = -1;
    }

    inline void onLevelComplete(int frame) {
        auto& st = get();
        if (!st.running) return;
        st.currentAttemptBest = std::max(st.currentAttemptBest, frame);
        if (st.currentAttemptBest >= st.minProgressForRecord &&
            st.currentAttemptBest > st.bestFrame) {
            st.bestFrame = st.currentAttemptBest;
        }
        stop(fmt::format("PathFinder completed at frame {}.", st.bestFrame));
    }

    inline void onDeath(int frame) {
        auto& st = get();
        if (!st.running || st.handlingDeath) return;
        if (st.lastHandledDeathSerial == st.restartSerial) return;

        st.handlingDeath = true;
        st.lastHandledDeathSerial = st.restartSerial;
        st.currentAttemptBest = std::max(st.currentAttemptBest, frame);

        if (!st.attemptArmed || st.currentAttemptBest < st.minSolveFrame) {
            st.handlingDeath = false;
            return;
        }

        if (st.currentAttemptBest >= st.minProgressForRecord &&
            st.currentAttemptBest > st.bestFrame) {
            st.bestFrame = st.currentAttemptBest;
            st.shiftAttempts.clear();
            st.addAttempts = 0;
        }

        auto& list = Bot::macro;
        int effectiveFrame = std::max(frame, st.minActionFrame);
        int anchorFrame = st.bestFrame > 0 ? std::max(st.bestFrame, effectiveFrame) : effectiveFrame;
        int frameFloor = std::max(st.minActionFrame, anchorFrame - st.searchWindowFrames);
        int frameLimit = std::max(
            std::max(st.bestFrame, effectiveFrame),
            st.currentAttemptBest <= st.warmupFrames ? st.warmupFrames : effectiveFrame
        );

        bool changed = shiftCandidate(list, st, frameFloor, frameLimit, 0)
                    || shiftCandidate(list, st, frameFloor, frameLimit, 1)
                    || shiftCandidate(list, st, frameFloor, frameLimit, 2);

        if (!changed && st.addAttempts < st.maxAddedActions) {
            int targetFrame = std::clamp(
                frameLimit - st.backtrackStep * (st.addAttempts + 1), frameFloor, frameLimit);
            Action press{targetFrame, 1, true, true};
            Action release{targetFrame + 1, 1, false, true};
            bool inserted = false;
            if (!hasExactAction(list, press))   { insertSorted(list, press);   inserted = true; }
            if (!hasExactAction(list, release)) { insertSorted(list, release); inserted = true; }
            if (!inserted) {
                st.addAttempts++;
                targetFrame = std::clamp(targetFrame - st.backtrackStep, frameFloor, frameLimit);
                press.frame = targetFrame;
                release.frame = targetFrame + 1;
                if (!hasExactAction(list, press))   insertSorted(list, press);
                if (!hasExactAction(list, release)) insertSorted(list, release);
            }
            st.addAttempts++;
            changed = true;
        }

        if (!changed) {
            stop(fmt::format("CRITICAL STUCK at frame {}!", std::max(st.bestFrame, frame)), true);
            return;
        }

        std::sort(list.begin(), list.end(), [](Action const& a, Action const& b) {
            return a.frame < b.frame;
        });

        Loader::get()->queueInMainThread([] {
            auto& s = get();
            if (!s.running) { s.handlingDeath = false; return; }
            if (auto pl = PlayLayer::get()) {
                if (pl->m_isPaused) {
                    if (auto pause = CCDirector::get()->getRunningScene()->getChildByType<PauseLayer>(0)) {
                        pause->onResume(nullptr);
                    }
                }
                pl->resetLevel();
            }
            s.currentAttemptBest = 0;
            s.attemptArmed = false;
            s.spawnCaptured = false;
            Bot::idx = 0;
            Bot::lastFrame = -1;
            Bot::fixStarted = false;
            s.restartSerial++;
            s.handlingDeath = false;
        });
    }
}

class $modify(BotFMODAudio, FMODAudioEngine) {
    void update(float dt) {
        FMODAudioEngine::update(dt);
        BotMusic::tick();
        float pitch = 1.f;
        if (PlayLayer::get() && Bot::speedActive()) {
            pitch = static_cast<float>(Bot::speedValue());
        }
        Bot::applyMusicPitch(pitch);
    }
};

class $modify(BotScheduler, CCScheduler) {
    void update(float dt) {
        if (PlayLayer::get()) {
            Bot::applyTimeScale(this);
        } else {
            Bot::resetTimeScale(this);
        }
        CCScheduler::update(dt);
    }
};

class $modify(BotGameObject, GameObject) {
    void addGlow(std::string p0) {
        GameObject::addGlow(std::move(p0));
        if (!Bot::layoutMode || !PlayLayer::get()) return;
        if ((m_objectType == GameObjectType::Decoration &&
             m_objectID != 44 && m_objectID != 38 && m_objectID != 749 && m_objectID != 747) ||
            m_isNoTouch || Bot::s_decoIDs.contains(m_objectID)) {
            m_isHide = true;
        } else {
            m_isHide = false;
        }
    }
};

class $modify(BotGJBGL, GJBaseGameLayer) {
    void simulateImportedClick(Action const& a) {
        auto performButton = a.down ? &PlayerObject::pushButton : &PlayerObject::releaseButton;
        bool player2 = !a.p1;
        bool swapControls = GameManager::get()->getGameVariable(GameVar::Flip2PlayerControls);
        player2 = swapControls ? !player2 : player2;
        auto btn = static_cast<PlayerButton>(a.button);

        auto triggerEvent = [this, btn, down = a.down](bool secondPlayer) {
            GJGameEvent event = GJGameEvent::None;
            switch (btn) {
                case PlayerButton::Jump:  event = down ? GJGameEvent::JumpPush  : GJGameEvent::JumpRelease;  break;
                case PlayerButton::Left:  event = down ? GJGameEvent::LeftPush  : GJGameEvent::LeftRelease;  break;
                case PlayerButton::Right: event = down ? GJGameEvent::RightPush : GJGameEvent::RightRelease; break;
                default: return;
            }
            this->gameEventTriggered(event, 0, secondPlayer ? 2 : 1);
        };

        if (m_levelSettings && m_levelSettings->m_twoPlayerMode) {
            PlayerObject* player = player2 ? m_player2 : m_player1;
            if (player && (player->*performButton)(btn)) triggerEvent(player2);
        } else {
            if (m_player1 && (m_player1->*performButton)(btn)) triggerEvent(false);
            if (m_gameState.m_isDualMode && m_player2 && (m_player2->*performButton)(btn)) triggerEvent(true);
        }

        if (m_effectManager) m_effectManager->playerButton(a.down, !player2);
        if (a.down) {
            m_clicks++;
            if (btn == PlayerButton::Jump) m_jumping = true;
        }
    }

    void stepNoclipStats() {
        auto* pl = PlayLayer::get();
        if (!pl) {
            Bot::resetNoclipStats();
            return;
        }
        if (pl->m_hasCompletedLevel || pl->m_levelEndAnimationStarted) return;

        bool wasDead = Bot::noclipDeadLastFrame;
        if (wasDead) {
            Bot::noclipDeadFrames++;
        }
        Bot::noclipDeadLastFrame = false;

        auto frame = m_gameState.m_currentProgress;
        if (frame > 0) {
            double acc = static_cast<double>(frame - static_cast<double>(Bot::noclipDeadFrames)) * 100.0 / static_cast<double>(frame);
            Bot::noclipAccuracy = std::clamp(acc, 0.0, 100.0);
        }
    }

    void addToSection(GameObject* object) {
        if (!object) {
            GJBaseGameLayer::addToSection(object);
            return;
        }
        double x = object->m_positionX;
        double y = object->m_positionY;
        auto sanitize = [](double& value) {
            if (std::isnan(value)) {
                value = 0.0;
            } else if (std::isinf(value)) {
                value = value > 0.0 ? std::numeric_limits<double>::max() : std::numeric_limits<double>::lowest();
            }
        };
        sanitize(object->m_positionX);
        sanitize(object->m_positionY);
        GJBaseGameLayer::addToSection(object);
        object->m_positionX = x;
        object->m_positionY = y;
    }

    void updateColor(
        cocos2d::ccColor3B& color,
        float fadeTime,
        int colorID,
        bool blending,
        float opacity,
        cocos2d::ccHSVValue& copyHSV,
        int colorIDToCopy,
        bool copyOpacity,
        EffectGameObject* callerObject,
        int unk1,
        int unk2
    ) {
        if (Bot::layoutMode && PlayLayer::get() && !m_isEditor) {
            switch (colorID) {
                case 1000: color = {40, 125, 255}; break;
                case 1001:
                case 1009: color = {0, 102, 255}; break;
                case 1002: color = {255, 255, 255}; break;
                case 1013:
                case 1014: color = {40, 125, 255}; break;
                default: break;
            }
        }
        GJBaseGameLayer::updateColor(
            color, fadeTime, colorID, blending, opacity,
            copyHSV, colorIDToCopy, copyOpacity, callerObject, unk1, unk2
        );
    }

    void handleButton(bool down, int button, bool p1) {
        if (PlayLayer::get()) {
            if (Bot::playing && !Bot::injecting) return;
            if (Bot::recording && !Bot::injecting) {
                Action a{static_cast<int>(m_gameState.m_currentProgress), button, down, p1};
                auto pl = p1 ? m_player1 : m_player2;
                if (pl) {
                    a.x = pl->getPositionX();
                    a.y = pl->getPositionY();
                    a.rot = pl->getRotation();
                    a.yv = static_cast<float>(pl->m_yVelocity);
                    a.fix = true;
                }
                Bot::macro.push_back(a);
            }
        }
        GJBaseGameLayer::handleButton(down, button, p1);
    }

    void update(float dt) {
        if (PlayLayer::get() && Bot::tpsOn && Bot::tpsValue > 0) {
            Bot::extraDelta += dt;
            double warp = std::min(static_cast<double>(m_gameState.m_timeWarp), 1.0);
            double effTps = static_cast<double>(Bot::tpsValue) / std::max(0.01, warp);
            double spt = 1.0 / effTps;
            double steps = std::round(Bot::extraDelta / spt);
            double totalDelta = steps * spt;
            Bot::extraDelta -= totalDelta;
            int subTicks = std::clamp(static_cast<int>(steps), 1, 16);
            float subDt = static_cast<float>(totalDelta / static_cast<double>(subTicks));
            for (int i = 0; i < subTicks; i++) {
                GJBaseGameLayer::update(subDt);
            }
            return;
        }
        GJBaseGameLayer::update(dt);
    }

    void applyInputOnlyFixes(Action const& a, int f) {
        if (a.down) Bot::fixStarted = true;
        auto pl = a.p1 ? m_player1 : m_player2;
        if (!pl || !Bot::fixStarted) return;
        if (a.subframe > 0.25 && (f - a.frame) >= 1 && a.down) {
            pl->m_yVelocity = static_cast<float>(pl->m_yVelocity * 0.985);
        }
        if (!std::isfinite(pl->m_yVelocity)) pl->m_yVelocity = 0.f;
        if (!std::isfinite(pl->getRotation())) pl->setRotation(0.f);
    }

    void applyCoordFixes(Action const& a) {
        if (a.down) Bot::fixStarted = true;
        if (!a.fix || !Bot::fixStarted) return;
        auto pl = a.p1 ? m_player1 : m_player2;
        if (!pl) return;
        pl->setPosition({a.x, a.y});
        pl->setRotation(a.rot);
        pl->m_yVelocity = a.yv;
    }

    void processCommands(float dt, bool isHalfTick, bool isLastTick) {
        if (PlayLayer::get()) {
            int rawF = static_cast<int>(m_gameState.m_currentProgress);
            int f = rawF;

            if (Bot::recording) {
                if (f < Bot::lastFrame)
                    std::erase_if(Bot::macro, [f](Action const& a){ return a.frame >= f; });
                Bot::lastFrame = f;
            }
            if (Bot::playing && !Bot::macro.empty()) {
                if (f < Bot::lastFrame || Bot::idx > Bot::macro.size() || Bot::lastFrame < 0) {
                    Bot::injecting = true;
                    GJBaseGameLayer::handleButton(false, 1, true);
                    GJBaseGameLayer::handleButton(false, 1, false);
                    Bot::injecting = false;
                    Bot::fixStarted = false;
                    Bot::idx = std::lower_bound(Bot::macro.begin(), Bot::macro.end(), f,
                        [](Action const& a, int v){ return a.frame < v; }) - Bot::macro.begin();
                }
                Bot::lastFrame = f;
                bool fixes = Bot::setBDef("input-fixes", true);
                int prevActionFrame = -1;
                int prevActionBtn = -1;
                bool prevActionP1 = true;
                bool prevActionDown = false;
                while (Bot::idx < Bot::macro.size() && Bot::macro[Bot::idx].frame <= f) {
                    auto& a = Bot::macro[Bot::idx++];
                    if (Bot::inputOnlyMacro) {
                        if (fixes &&
                            a.frame == prevActionFrame && a.button == prevActionBtn &&
                            a.p1 == prevActionP1 && a.down == prevActionDown) {
                            continue;
                        }
                        prevActionFrame = a.frame;
                        prevActionBtn = a.button;
                        prevActionP1 = a.p1;
                        prevActionDown = a.down;

                        if (fixes) this->applyInputOnlyFixes(a, f);
                        Bot::injecting = true;
                        this->simulateImportedClick(a);
                        Bot::injecting = false;
                    } else {
                        if (fixes) this->applyCoordFixes(a);
                        Bot::injecting = true;
                        this->handleButton(a.down, a.button, a.p1);
                        Bot::injecting = false;
                    }
                    if (a.down) Bot::clickSound();
                }
            }
        }
        GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);
        if (PlayLayer::get()) this->stepNoclipStats();
    }
};

static CCNode* makeClockIcon() {
    const float R = 15.f;
    auto box = CCNode::create();
    box->setContentSize({R * 2, R * 2});
    box->setAnchorPoint({.5f, .5f});
    auto d = CCDrawNode::create();
    ccColor4F white = {1.f, 1.f, 1.f, 1.f};
    ccColor4F black = {0.f, 0.f, 0.f, 1.f};
    CCPoint c = {R, R};
    d->drawDot(c, R, black);
    d->drawDot(c, R - 1.6f, white);
    for (int i = 0; i < 12; i++) {
        float a = i * 3.14159265f / 6.f;
        bool big = i % 3 == 0;
        float r1 = R - (big ? 6.f : 4.5f), r2 = R - 2.6f;
        d->drawSegment({R + std::sin(a) * r1, R + std::cos(a) * r1},
                       {R + std::sin(a) * r2, R + std::cos(a) * r2}, big ? .8f : .5f, black);
    }
    d->drawSegment(c, {R, R + 8.f}, .8f, black);
    d->drawSegment(c, {R + 5.f, R + 1.f}, .9f, black);
    d->drawDot(c, 1.4f, black);
    box->addChild(d);
    return box;
}

class $modify(BotPlayLayer, PlayLayer) {
    struct Fields { bool quitting = false; };

    void addObject(GameObject* obj) {
        if (Bot::layoutMode && obj) {
            if (Bot::s_objectFilter.contains(obj->m_objectID)) {
                obj->m_isHide = true;
                return;
            }
            obj->m_hasNoGlow = true;
            obj->m_activeMainColorID = -1;
            obj->m_activeDetailColorID = -1;
            obj->m_detailUsesHSV = false;
            obj->m_baseUsesHSV = false;
            obj->m_isHide = false;
            obj->setOpacity(255);
        }
        PlayLayer::addObject(obj);
    }

    void ensureClock() {
        if (!m_uiLayer) return;
        auto menu = m_uiLayer->getChildByID("bot-clock-menu"_spr);
        if (!menu) {
            auto btn = CCMenuItemSpriteExtra::create(makeClockIcon(), this, menu_selector(BotPlayLayer::onClock));
            btn->setID("bot-clock-btn"_spr);
            auto m = CCMenu::create();
            m->setPosition({0.f, 0.f});
            m->setID("bot-clock-menu"_spr);
            m->addChild(btn);
            auto win = CCDirector::get()->getWinSize();
            btn->setPosition({win.width - 64.f, win.height - 28.f});
            m_uiLayer->addChild(m, 100);
            menu = m;
        }
        bool show = !m_fields->quitting && (Bot::recording || Bot::speedOn);
        menu->setVisible(show);
    }
    void onClock(CCObject*) {
        Bot::speedOn = !Bot::speedOn;
        Bot::applyTimeScale();
        auto msg = Bot::speedOn
            ? fmt::format("Speedhack ON ({:.2f}x)", Bot::speedValue())
            : std::string("Speedhack OFF");
        Notification::create(msg, NotificationIcon::Info, .8f)->show();
    }

    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        Bot::applyTimeScale();
        GatoPathFinder::onFrame(this, Bot::frameOf(this));
        bool active = Bot::botActive() || GatoPathFinder::isRunning();

        this->ensureClock();

        if (auto oldDot = this->getChildByID("cheat-dot"_spr)) {
            oldDot->removeFromParent();
        }
        auto dot = typeinfo_cast<CCDrawNode*>(this->getChildByID("soggy-cheat-dot"_spr));
        if (!dot) {
            dot = CCDrawNode::create();
            dot->setID("soggy-cheat-dot"_spr);
            this->addChild(dot, 1000);
        }
        dot->clear();
        bool showDot = active && Bot::setB("cheat-indicator");
        dot->setVisible(showDot);
        if (showDot) {
            auto win = CCDirector::get()->getWinSize();
            dot->drawDot({10.f, win.height - 10.f}, 4.5f, {0.f, 1.f, 0.f, 1.f});
        }

        auto wm = this->getChildByID("gato-watermark"_spr);
        if (!wm) {
            auto win = CCDirector::get()->getWinSize();
            auto l = CCLabelBMFont::create("soggyBot", "bigFont.fnt");
            l->setScale(1.f);
            l->setOpacity(60);
            l->setPosition({win.width / 2, win.height / 2});
            l->setID("gato-watermark"_spr);
            this->addChild(l, 1000);
            wm = l;
        }
        wm->setVisible(active && Bot::setB("watermark"));
    }
    void destroyPlayer(PlayerObject* player, GameObject* object) {
        if (object == m_anticheatSpike) {
            PlayLayer::destroyPlayer(player, object);
            return;
        }
        if (GatoPathFinder::isRunning() && (player == m_player1 || player == m_player2)) {
            GatoPathFinder::onDeath(Bot::frameOf(this));
            return;
        }
        if (Bot::noclip) {
            bool isP1 = player == m_player1;
            bool isP2 = player == m_player2;
            if (isP1 || isP2) {
                if (!Bot::noclipDeadLastFrame) {
                    Bot::noclipDeaths++;
                }
                Bot::noclipDeadLastFrame = true;
                return;
            }
        }
        PlayLayer::destroyPlayer(player, object);
    }
    void levelComplete() {
        GatoPathFinder::onLevelComplete(Bot::frameOf(this));
        bool used = Bot::botActive();
        if (Bot::recording) {
            Bot::recording = false;
            Notification::create("Macro recorded (level complete)", NotificationIcon::Success)->show();
        }
        Bot::completedWithBot = used;
        if (used && Bot::setB("auto-safe-mode") && !m_isTestMode) {
            m_isTestMode = true;
            Bot::forcedTest = true;
        }
        PlayLayer::levelComplete();
    }
    void resetLevel() {
        if (Bot::forcedTest) { m_isTestMode = false; Bot::forcedTest = false; }
        Bot::completedWithBot = false;
        Bot::fixStarted = false;
        Bot::extraDelta = 0.0;
        Bot::resetNoclipStats();
        PlayLayer::resetLevel();
    }
    void onQuit() {
        m_fields->quitting = true;
        if (m_uiLayer) {
            if (auto m = m_uiLayer->getChildByID("bot-clock-menu"_spr)) m->setVisible(false);
        }
        if (Bot::forcedTest) { m_isTestMode = false; Bot::forcedTest = false; }
        if (Bot::recording && !Bot::macro.empty()) {
            Notification::create("Recording stopped. Your inputs are kept: open soggy Bot in any level to Save or Play.",
                                 NotificationIcon::Info)->show();
        }
        GatoPathFinder::stop();
        Bot::recording = false;
        Bot::lastFrame = -1;
        Bot::fixStarted = false;
        Bot::extraDelta = 0.0;
        Bot::resetNoclipStats();
        Bot::speedOn = false;
        Bot::resetTimeScale();
        PlayLayer::onQuit();
    }
};

class $modify(BotLevel, GJGameLevel) {
    void savePercentage(int percent, bool isPracticeMode, int clicks, int attempts, bool isChkValid) {
        if (Bot::setB("auto-safe-mode") && (Bot::botActive() || Bot::completedWithBot)) return;
        GJGameLevel::savePercentage(percent, isPracticeMode, clicks, attempts, isChkValid);
    }
};

static void fitLabel(CCLabelBMFont* l, float maxW, float maxScale) {
    l->setScale(maxScale);
    float cw = l->getContentSize().width * maxScale;
    if (cw > maxW && l->getContentSize().width > 0.f)
        l->setScale(maxW / l->getContentSize().width);
}

class $modify(BotEnd, EndLevelLayer) {
    struct Fields { int n = 0; bool found = false; };

    void customSetup() {
        EndLevelLayer::customSetup();
        if (!Bot::completedWithBot) return;
        this->schedule(schedule_selector(BotEnd::tick), 0.3f, 3, 0.1f);
    }
    void tick(float) {
        if (!Bot::completedWithBot) return;
        m_fields->n++;
        auto msg = Bot::endMessage();
        CCLabelBMFont* target = nullptr;
        float bestY = -1e9f;
        if (m_mainLayer) {
            for (auto child : CCArrayExt<CCNode*>(m_mainLayer->getChildren())) {
                auto l = typeinfo_cast<CCLabelBMFont*>(child);
                if (!l || std::string(l->getFntFile()) != "bigFont.fnt") continue;
                std::string s = l->getString();
                if (s.find(':') != std::string::npos) continue;
                if (std::any_of(s.begin(), s.end(), [](unsigned char c){ return std::isdigit(c) != 0; })) continue;
                if (l->getPositionY() > bestY) { bestY = l->getPositionY(); target = l; }
            }
        }
        if (target) {
            target->setString(msg.c_str());
            fitLabel(target, 340.f, 1.f);
            m_fields->found = true;
            if (auto fb = this->getChildByID("end-fallback"_spr)) fb->removeFromParent();
        } else if (m_fields->n >= 4 && !m_fields->found && !this->getChildByID("end-fallback"_spr)) {
            auto win = CCDirector::get()->getWinSize();
            auto lbl = CCLabelBMFont::create(msg.c_str(), "bigFont.fnt");
            fitLabel(lbl, 340.f, 1.f);
            lbl->setPosition({win.width / 2, 88.f});
            lbl->setID("end-fallback"_spr);
            this->addChild(lbl, 100);
        }
    }
};

static ButtonSprite* mkSpr(char const* t, int w, char const* tex, float h = 30.f, float sc = .7f, GLubyte alpha = 215) {
    auto spr = ButtonSprite::create(t, w, true, "goldFont.fnt", tex, h, sc);
    setNodeAlpha(spr, alpha);
    return spr;
}
static CCNode* frameIcon(char const* frame, float scale) {
    if (CCSpriteFrameCache::get()->spriteFrameByName(frame)) {
        auto s = CCSprite::createWithSpriteFrameName(frame);
        s->setScale(scale);
        return s;
    }
    return nullptr;
}
static void fitTo(CCNode* n, float diameter) {
    float w = n->getContentSize().width;
    if (w > 0.f) n->setScale(diameter / w);
}

static CCNode* makeTrashIcon() {
    const float R = 15.f;
    auto box = CCNode::create();
    box->setContentSize({R * 2, R * 2});
    box->setAnchorPoint({.5f, .5f});
    auto d = CCDrawNode::create();
    ccColor4F outline = {0.05f, 0.05f, 0.07f, 1.f};
    ccColor4F redDark = {0.62f, 0.07f, 0.09f, 1.f};
    ccColor4F red = {0.90f, 0.16f, 0.17f, 1.f};
    ccColor4F gloss = {1.f, 0.60f, 0.55f, 0.35f};
    ccColor4F white = {0.98f, 0.98f, 1.f, 1.f};
    ccColor4F edge = {0.40f, 0.04f, 0.06f, 1.f};
    CCPoint c = {R, R};
    d->drawDot(c, R, outline);
    d->drawDot(c, R - 1.6f, redDark);
    d->drawDot({R, R + 1.2f}, R - 3.2f, red);
    d->drawDot({R, R + 5.f}, R - 8.5f, gloss);
    CCPoint lid[4] = {{7.5f, 19.f}, {22.5f, 19.f}, {22.5f, 21.4f}, {7.5f, 21.4f}};
    d->drawPolygon(lid, 4, white, .7f, edge);
    CCPoint handle[4] = {{12.f, 21.4f}, {18.f, 21.4f}, {18.f, 23.4f}, {12.f, 23.4f}};
    d->drawPolygon(handle, 4, white, .7f, edge);
    CCPoint body[4] = {{9.f, 7.f}, {21.f, 7.f}, {19.8f, 18.4f}, {10.2f, 18.4f}};
    d->drawPolygon(body, 4, white, .7f, edge);
    d->drawSegment({12.6f, 9.4f}, {12.6f, 16.2f}, .75f, red);
    d->drawSegment({15.f, 9.4f}, {15.f, 16.2f}, .75f, red);
    d->drawSegment({17.4f, 9.4f}, {17.4f, 16.2f}, .75f, red);
    box->addChild(d);
    return box;
}

static CCNode* makeFolderIcon() {
    if (auto spr = frameIcon("folderIcon_001.png", .52f)) return spr;
    const float R = 15.f;
    auto box = CCNode::create();
    box->setContentSize({R * 2, R * 2});
    box->setAnchorPoint({.5f, .5f});
    auto d = CCDrawNode::create();
    ccColor4F outline = {0.06f, 0.06f, 0.08f, 1.f};
    ccColor4F goldDark = {0.68f, 0.46f, 0.05f, 1.f};
    ccColor4F gold = {0.96f, 0.78f, 0.16f, 1.f};
    ccColor4F goldLight = {1.f, 0.90f, 0.35f, 1.f};
    CCPoint c = {R, R};
    d->drawDot(c, R, outline);
    d->drawDot(c, R - 1.6f, goldDark);
    CCPoint tab[4] = {{6.5f, 16.5f}, {14.5f, 16.5f}, {16.2f, 19.5f}, {6.5f, 19.5f}};
    d->drawPolygon(tab, 4, goldLight, .6f, outline);
    CCPoint body[4] = {{5.8f, 7.2f}, {24.2f, 7.2f}, {23.2f, 17.5f}, {6.8f, 17.5f}};
    d->drawPolygon(body, 4, gold, .7f, outline);
    box->addChild(d);
    return box;
}

static CCNode* makeGearIcon() {
    if (auto spr = frameIcon("GJ_optionsBtn_001.png", .52f)) return spr;
    const float S = 28.f;
    auto box = CCNode::create();
    box->setContentSize({S, S});
    box->setAnchorPoint({.5f, .5f});
    auto d = CCDrawNode::create();
    ccColor4F outline = {0.06f, 0.06f, 0.08f, 1.f};
    ccColor4F gearCol = {0.72f, 0.86f, 0.24f, 1.f};
    CCPoint c = {S / 2.f, S / 2.f};
    for (int i = 0; i < 8; i++) {
        float ang = i * 3.14159265f / 4.f;
        CCPoint tip = {c.x + std::cos(ang) * 10.5f, c.y + std::sin(ang) * 10.5f};
        d->drawDot(tip, 3.2f, outline);
        d->drawDot(tip, 2.1f, gearCol);
    }
    d->drawDot(c, 7.8f, outline);
    d->drawDot(c, 6.3f, gearCol);
    d->drawDot(c, 3.2f, outline);
    box->addChild(d);
    return box;
}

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

class BotBase : public Popup {
protected:
    bool initBase(float w, float h, char const* title) {
        auto th = Bot::theme();
        if (!Popup::init(w, h, th.tex)) return false;
        if (th.useCatBg) {
            if (m_bgSprite) {
                m_bgSprite->setVisible(false);
            }
            if (m_mainLayer) {
                auto catBg = makeCatBackground(w, h);
                catBg->setID("cat-menu-bg"_spr);
                m_mainLayer->addChild(catBg, -10);
            }
        } else if (m_bgSprite) {
            m_bgSprite->setVisible(true);
            m_bgSprite->setColor({255, 255, 255});
            m_bgSprite->setOpacity(225);
        }
        this->setTitle(title);
        return true;
    }
    static CCNode* makePanel(float w, float h, GLubyte opacity = 80) {
        if (Bot::theme().useCatBg) return nullptr;
        auto p = CCScale9Sprite::create("square02_001.png", {0, 0, 80, 80});
        p->setContentSize({w, h});
        p->setColor({10, 12, 18});
        p->setOpacity(opacity);
        return p;
    }
    static CCMenuItemSpriteExtra* makeSoftButton(
        CCNode* spr, CCObject* target, SEL_MenuHandler cb, GLubyte alpha = 210
    ) {
        setNodeAlpha(spr, alpha);
        return CCMenuItemSpriteExtra::create(spr, target, cb);
    }
};

class MusicPlayerPopup : public BotBase {
    CCLabelBMFont* m_timeLbl = nullptr;
    CCLabelBMFont* m_pitchLbl = nullptr;
    CCDrawNode* m_barFill = nullptr;
    CCNode* m_barBg = nullptr;
    TextInput* m_bpmInput = nullptr;
    float m_barW = 310.f;

    static void pickAudioFile() {
        geode::utils::file::FilePickOptions opts;
        opts.filters.push_back(geode::utils::file::FilePickOptions::Filter{
            .description = "Audio files",
            .files = {"*.mp3", "*.ogg", "*.wav", "*.flac", "*.m4a"},
        });
        geode::async::spawn(
            geode::utils::file::pick(geode::utils::file::PickMode::OpenFile, std::move(opts)),
            [](geode::utils::file::PickResult res) {
                if (!res.isOk()) return;
                auto picked = std::move(res).unwrap();
                if (!picked.has_value()) return;
                BotMusic::addAndPlayFile(fs::path(picked->string()));
            }
        );
    }

    void refreshBar() {
        if (!m_barFill) return;
        float ratio = BotMusic::durationMs > 0
            ? std::clamp(static_cast<float>(BotMusic::positionMs) / static_cast<float>(BotMusic::durationMs), 0.f, 1.f)
            : 0.f;
        m_barFill->clear();
        if (ratio > 0.0001f) {
            float fillW = m_barW * ratio;
            cocos2d::CCPoint rect[4] = {
                {0.f, -4.f},
                {fillW, -4.f},
                {fillW, 4.f},
                {0.f, 4.f},
            };
            cocos2d::ccColor4F fillColor = {0.25f, 0.85f, 1.f, 1.f};
            cocos2d::ccColor4F borderColor = {0.f, 0.f, 0.f, 0.f};
            m_barFill->drawPolygon(rect, 4, fillColor, 0.f, borderColor);
        }
        if (m_timeLbl) {
            m_timeLbl->setString(fmt::format("{} / {}",
                BotMusic::fmtTime(BotMusic::positionMs),
                BotMusic::fmtTime(BotMusic::durationMs)).c_str());
        }
        if (m_pitchLbl) {
            m_pitchLbl->setString(fmt::format("{:.2f}x", BotMusic::pitch).c_str());
        }
    }

    void updateTick(float) {
        BotMusic::tick();
        refreshBar();
    }

protected:
    CCMenuItemSpriteExtra* addBtn(CCNode* spr, SEL_MenuHandler cb, CCPoint p) {
        auto b = makeSoftButton(spr, this, cb, 225);
        b->setPosition(p);
        m_buttonMenu->addChild(b);
        return b;
    }

    bool init() override {
        const float W = 438.f, H = 250.f;
        if (!initBase(W, H, "")) return false;
        BotMusic::loadPlaylist();

        m_barBg = makePanel(m_barW, 10.f, 140);
        if (m_barBg) {
            m_barBg->setPosition({W / 2.f, H - 72.f});
            m_mainLayer->addChild(m_barBg);
        }

        m_barFill = CCDrawNode::create();
        m_barFill->setPosition({W / 2.f - m_barW / 2.f, H - 72.f});
        m_mainLayer->addChild(m_barFill, 2);

        m_timeLbl = CCLabelBMFont::create("0:00 / 0:00", "bigFont.fnt");
        m_timeLbl->setScale(.32f);
        m_timeLbl->setPosition({W / 2.f, H - 94.f});
        m_mainLayer->addChild(m_timeLbl);

        addBtn(mkSpr("-5s", 46, "GJ_button_04.png", 22.f, .45f), menu_selector(MusicPlayerPopup::onBack5), {W / 2.f - 135.f, H - 132.f});
        addBtn(mkSpr("<<", 46, "GJ_button_01.png", 22.f, .45f), menu_selector(MusicPlayerPopup::onPrev), {W / 2.f - 72.f, H - 132.f});
        addBtn(mkSpr("||", 96, "GJ_button_01.png", 22.f, .45f), menu_selector(MusicPlayerPopup::onToggle), {W / 2.f, H - 132.f});
        addBtn(mkSpr(">>", 46, "GJ_button_01.png", 22.f, .45f), menu_selector(MusicPlayerPopup::onNext), {W / 2.f + 72.f, H - 132.f});
        addBtn(mkSpr("+5s", 46, "GJ_button_04.png", 22.f, .45f), menu_selector(MusicPlayerPopup::onFwd5), {W / 2.f + 135.f, H - 132.f});

        m_pitchLbl = CCLabelBMFont::create("1.00x", "bigFont.fnt");
        m_pitchLbl->setScale(.34f);
        m_pitchLbl->setPosition({110.f, 64.f});
        m_mainLayer->addChild(m_pitchLbl);
        addBtn(mkSpr("-", 34, "GJ_button_04.png", 20.f, .45f), menu_selector(MusicPlayerPopup::onPitchDown), {178.f, 64.f});
        addBtn(mkSpr("+", 34, "GJ_button_04.png", 20.f, .45f), menu_selector(MusicPlayerPopup::onPitchUp), {218.f, 64.f});

        m_bpmInput = TextInput::create(74.f, "128");
        m_bpmInput->setPosition({332.f, 64.f});
        if (BotMusic::currentIndex >= 0 && BotMusic::currentIndex < static_cast<int>(BotMusic::playlist.size())) {
            m_bpmInput->setString(fmt::format("{:.0f}", BotMusic::playlist[BotMusic::currentIndex].bpm));
        }
        m_mainLayer->addChild(m_bpmInput);
        addBtn(mkSpr("Set", 46, "GJ_button_01.png", 20.f, .4f), menu_selector(MusicPlayerPopup::onSetBpm), {392.f, 64.f});

        addBtn(mkSpr("+", 140, "GJ_button_02.png", 22.f, .45f), menu_selector(MusicPlayerPopup::onUpload), {W / 2.f - 82.f, 28.f});
        addBtn(mkSpr(fmt::format("{}", BotMusic::playlist.size()).c_str(), 140, "GJ_button_01.png", 22.f, .45f),
               menu_selector(MusicPlayerPopup::onCyclePlaylist), {W / 2.f + 82.f, 28.f});

        refreshBar();
        this->schedule(schedule_selector(MusicPlayerPopup::updateTick), 0.1f);
        return true;
    }

    void onUpload(CCObject*) { pickAudioFile(); }
    void onToggle(CCObject*) { BotMusic::togglePause(); refreshBar(); }
    void onNext(CCObject*) { BotMusic::nextTrack(); refreshBar(); }
    void onPrev(CCObject*) { BotMusic::prevTrack(); refreshBar(); }
    void onBack5(CCObject*) { BotMusic::seekDelta(-5000); refreshBar(); }
    void onFwd5(CCObject*) { BotMusic::seekDelta(5000); refreshBar(); }
    void onPitchDown(CCObject*) { BotMusic::pitch = std::max(0.5f, BotMusic::pitch - 0.05f); BotMusic::applyPitch(); refreshBar(); }
    void onPitchUp(CCObject*) { BotMusic::pitch = std::min(2.0f, BotMusic::pitch + 0.05f); BotMusic::applyPitch(); refreshBar(); }
    void onSetBpm(CCObject*) {
        if (BotMusic::currentIndex < 0 || BotMusic::currentIndex >= static_cast<int>(BotMusic::playlist.size())) return;
        try {
            double v = std::clamp(std::stod(std::string(m_bpmInput->getString())), 30.0, 300.0);
            BotMusic::playlist[BotMusic::currentIndex].bpm = v;
            BotMusic::savePlaylist();
        } catch (...) {}
    }
    void onCyclePlaylist(CCObject*) {
        if (BotMusic::playlist.empty()) { pickAudioFile(); return; }
        BotMusic::nextTrack();
        refreshBar();
    }

public:
    static MusicPlayerPopup* create() {
        auto r = new MusicPlayerPopup();
        if (r->init()) { r->autorelease(); return r; }
        delete r; return nullptr;
    }
};

class ListPopup : public BotBase {
protected:
    static constexpr int COLS = 2;
    static constexpr int ROWS_MAX = 6;
    static constexpr int PER_PAGE = COLS * ROWS_MAX;
    static constexpr float LW = 420.f;
    std::vector<std::pair<std::string, std::string>> m_items;
    std::vector<CCNode*> m_dyn;
    CCLabelBMFont* m_pageLbl = nullptr;
    CCMenuItemSpriteExtra* m_prev = nullptr;
    CCMenuItemSpriteExtra* m_next = nullptr;
    int m_page = 0;
    float m_H = 120.f;
    char const* m_tex = "GJ_button_01.png";
    char const* m_emptyText = "Nothing here";

    bool initList(char const* title, char const* hint, char const* emptyText, char const* tex) {
        m_tex = tex; m_emptyText = emptyText;
        int n = static_cast<int>(m_items.size());
        int onFirst = std::min(n, PER_PAGE);
        int rows = std::max(1, (onFirst + COLS - 1) / COLS);
        int pages = std::max(1, (n + PER_PAGE - 1) / PER_PAGE);
        m_H = 66.f + 34.f * (rows - 1) + 29.f + (pages > 1 ? 28.f : 0.f);
        m_H = std::max(m_H, 120.f);
        if (!initBase(LW, m_H, title)) return false;

        auto h = CCLabelBMFont::create(hint, "bigFont.fnt");
        h->setScale(.34f);
        h->setOpacity(205);
        h->setPosition({LW / 2, m_H - 42.f});
        m_mainLayer->addChild(h);

        if (pages > 1) {
            CCNode* pSpr = frameIcon("GJ_arrow_01_001.png", .55f);
            if (!pSpr) pSpr = mkSpr("<", 40, "GJ_button_04.png", 24.f, .6f);
            CCNode* nSpr = nullptr;
            if (CCSpriteFrameCache::get()->spriteFrameByName("GJ_arrow_01_001.png")) {
                auto s = CCSprite::createWithSpriteFrameName("GJ_arrow_01_001.png");
                s->setFlipX(true); s->setScale(.55f);
                nSpr = s;
            } else nSpr = mkSpr(">", 40, "GJ_button_04.png", 24.f, .6f);
            m_prev = makeSoftButton(pSpr, this, menu_selector(ListPopup::onPrev), 215);
            m_next = makeSoftButton(nSpr, this, menu_selector(ListPopup::onNext), 215);
            m_prev->setPosition({LW / 2 - 60.f, 18.f});
            m_next->setPosition({LW / 2 + 60.f, 18.f});
            m_buttonMenu->addChild(m_prev);
            m_buttonMenu->addChild(m_next);
            m_pageLbl = CCLabelBMFont::create("1/1", "bigFont.fnt");
            m_pageLbl->setScale(.4f);
            m_pageLbl->setPosition({LW / 2, 18.f});
            m_mainLayer->addChild(m_pageLbl);
        }
        rebuild();
        return true;
    }
    virtual void onItem(std::string const& value) = 0;

    void rebuild() {
        for (auto n : m_dyn) n->removeFromParent();
        m_dyn.clear();
        int pages = std::max(1, (int)((m_items.size() + PER_PAGE - 1) / PER_PAGE));
        m_page = std::clamp(m_page, 0, pages - 1);

        if (m_items.empty()) {
            auto l = CCLabelBMFont::create(m_emptyText, "bigFont.fnt");
            fitLabel(l, LW - 60.f, .55f);
            l->setPosition({LW / 2, m_H / 2 - 8.f});
            m_mainLayer->addChild(l);
            m_dyn.push_back(l);
        }
        for (int i = 0; i < PER_PAGE; i++) {
            size_t k = static_cast<size_t>(m_page) * PER_PAGE + i;
            if (k >= m_items.size()) break;
            int r = i / COLS, c = i % COLS;
            auto spr = mkSpr(" ", 164, m_tex, 30.f, .6f, 215);
            float cw = spr->getContentSize().width;
            auto lbl = CCLabelBMFont::create(m_items[k].first.c_str(), "bigFont.fnt");
            fitLabel(lbl, cw - 22.f, .44f);
            lbl->setPosition({cw / 2, spr->getContentSize().height / 2 + 1.f});
            spr->addChild(lbl);
            auto btn = CCMenuItemSpriteExtra::create(spr, this, menu_selector(ListPopup::onRowBtn));
            float x = LW / 2 + (c == 0 ? -1.f : 1.f) * (cw / 2 + 7.f);
            float y = m_H - 66.f - 34.f * r;
            btn->setPosition({x, y});
            btn->setUserObject("value", CCString::create(m_items[k].second));
            m_buttonMenu->addChild(btn);
            m_dyn.push_back(btn);
        }
        if (m_pageLbl) {
            std::string pg = std::to_string(m_page + 1) + "/" + std::to_string(pages);
            m_pageLbl->setString(pg.c_str());
            m_prev->setVisible(m_page > 0);
            m_next->setVisible(m_page + 1 < pages);
        }
    }
    void onRowBtn(CCObject* s) {
        auto str = typeinfo_cast<CCString*>(static_cast<CCNode*>(s)->getUserObject("value"));
        if (!str) return;
        onItem(str->getCString());
    }
    void onPrev(CCObject*) { if (m_page > 0) { m_page--; rebuild(); } }
    void onNext(CCObject*) { m_page++; rebuild(); }
};

class CopyInputsSelectPopup : public ListPopup {
protected:
    bool init() {
        for (auto& e : Bot::listEntries(true)) m_items.push_back({e.displayName, e.fullPath.string()});
        return initList(
            "Copy as Inputs",
            "Select a macro to export as GDR2 and xdBot inputs",
            "No coordinate macros found",
            "GJ_button_02.png"
        );
    }
    void onItem(std::string const& pathStr) override {
        if (Bot::copyMacroAsInputs(fs::path(pathStr))) {
            Notification::create("Exported inputs to the exports folder", NotificationIcon::Success)->show();
            this->onClose(nullptr);
        } else {
            auto err = Bot::importError.empty() ? "Could not copy that macro." : Bot::importError;
            FLAlertLayer::create("soggy Bot", err.c_str(), "OK")->show();
        }
    }
public:
    static CopyInputsSelectPopup* create() {
        auto r = new CopyInputsSelectPopup();
        if (r->init()) { r->autorelease(); return r; }
        delete r; return nullptr;
    }
};

class SavePopup : public BotBase {
    TextInput* m_input = nullptr;
protected:
    bool init() {
        if (!initBase(320.f, 170.f, "Save macro")) return false;
        auto sz = m_mainLayer->getContentSize();
        m_input = TextInput::create(240.f, "Macro name");
        m_input->setPosition({sz.width / 2, sz.height / 2 + 14});
        m_input->setString(Bot::levelName());
        m_mainLayer->addChild(m_input);
        auto cancel = makeSoftButton(mkSpr("Cancel", 92, "GJ_button_06.png"), this, menu_selector(SavePopup::onCancel), 215);
        auto ok = makeSoftButton(mkSpr("Save", 92, "GJ_button_01.png"), this, menu_selector(SavePopup::onSave), 215);
        cancel->setPosition({sz.width / 2 - 62, 34});
        ok->setPosition({sz.width / 2 + 62, 34});
        m_buttonMenu->addChild(cancel);
        m_buttonMenu->addChild(ok);
        return true;
    }
    void onCancel(CCObject*) { this->onClose(nullptr); }
    void onSave(CCObject*) {
        if (Bot::macro.empty()) { FLAlertLayer::create("soggy Bot", "Nothing recorded yet.", "OK")->show(); return; }
        std::string name = std::string(m_input->getString());
        if (Bot::saveWithCoords(name)) {
            Bot::recording = false;
            Notification::create("Macro saved, recording stopped", NotificationIcon::Success)->show();
        } else {
            FLAlertLayer::create("soggy Bot", "Invalid name or save error.", "OK")->show();
        }
        this->onClose(nullptr);
    }
public:
    static SavePopup* create() {
        auto r = new SavePopup();
        if (r->init()) { r->autorelease(); return r; }
        delete r; return nullptr;
    }
};

class MacroListPopup : public ListPopup {
    bool m_delete = false;
protected:
    bool init(bool del) {
        m_delete = del;
        for (auto& e : Bot::listEntries(false)) m_items.push_back({e.displayName, e.fullPath.string()});
        return initList(del ? "Delete macro" : "Load macro",
                        del ? "Tap a macro to delete it" : "Tap a macro to load it",
                        "No saved macros",
                        del ? "GJ_button_06.png" : "GJ_button_01.png");
    }
    void onItem(std::string const& pathStr) override {
        fs::path p(pathStr);
        std::string label = p.stem().string();
        if (!m_delete) {
            std::vector<Action> loaded;
            std::string name;
            bool isXdJson = false;
            if (Bot::loadFromPath(p, loaded, name, &isXdJson)) {
                applyOrWarnNoCoords(std::move(loaded), name, false, isXdJson);
            } else {
                auto err = Bot::importError.empty() ? "Could not load the macro." : Bot::importError;
                FLAlertLayer::create("soggy Bot", err.c_str(), "OK")->show();
            }
            return;
        }
        Ref<MacroListPopup> self = this;
        geode::createQuickPopup("Delete macro", "Delete \"" + label + "\"? This cannot be undone.",
            "Cancel", "Delete", [self, p](auto*, bool btn2) {
                if (!btn2) return;
                Bot::removeEntry(p);
                Notification::create("Macro deleted", NotificationIcon::Success)->show();
                self->onClose(nullptr);
                MacroListPopup::create(true)->show();
            });
    }
public:
    static MacroListPopup* create(bool del) {
        auto r = new MacroListPopup();
        if (r->init(del)) { r->autorelease(); return r; }
        delete r; return nullptr;
    }
};

class BotPopup : public BotBase {
protected:
    struct RowItem { CCNode* node; SEL_MenuHandler cb; };

    static constexpr int PAGE_COUNT = 3;
    std::vector<CCNode*> m_pg[PAGE_COUNT];
    int m_curPage = 0;
    CCLabelBMFont* m_speedLbl = nullptr;
    CCLabelBMFont* m_tpsLbl = nullptr;
    CCDrawNode* m_dots = nullptr;

    template <typename T>
    T* reg(int pg, T* n) {
        if (n && pg >= 0 && pg < PAGE_COUNT) m_pg[pg].push_back(n);
        return n;
    }
    CCMenuItemToggler* addTog(SEL_MenuHandler h, bool on, CCPoint p, float sc = .6f, int pg = -1) {
        auto t = CCMenuItemToggler::createWithStandardSprites(this, h, sc);
        t->toggle(on);
        setNodeAlpha(t, 225);
        t->setPosition(p);
        m_buttonMenu->addChild(t);
        return reg(pg, t);
    }
    CCLabelBMFont* addLabel(char const* text, char const* font, CCPoint p, float scale, bool left = false, int pg = -1) {
        auto l = CCLabelBMFont::create(text, font);
        l->setScale(scale);
        if (left) l->setAnchorPoint({0.f, .5f});
        l->setPosition(p);
        m_mainLayer->addChild(l);
        return reg(pg, l);
    }
    CCMenuItemSpriteExtra* addBtn(CCNode* spr, SEL_MenuHandler h, CCPoint p, int pg = -1, GLubyte alpha = 215) {
        auto b = makeSoftButton(spr, this, h, alpha);
        b->setPosition(p);
        m_buttonMenu->addChild(b);
        return reg(pg, b);
    }
    CCNode* addPanel(float w, float h, CCPoint p, int pg = -1, GLubyte opacity = 78) {
        auto pn = makePanel(w, h, opacity);
        if (!pn) return nullptr;
        pn->setPosition(p);
        m_mainLayer->addChild(pn);
        return reg(pg, pn);
    }
    void addRow(std::vector<RowItem> items, float cx, float y, float gap, float maxW, int pg = -1) {
        float sumW = 0.f;
        for (auto& it : items) sumW += it.node->getContentSize().width * it.node->getScale();
        float gaps = gap * static_cast<float>(items.empty() ? 0 : items.size() - 1);
        if (sumW + gaps > maxW && sumW > 0.f) {
            float f = std::max(.5f, (maxW - gaps) / sumW);
            for (auto& it : items) it.node->setScale(it.node->getScale() * f);
            sumW *= f;
        }
        float x = cx - (sumW + gaps) / 2.f;
        for (auto& it : items) {
            float w = it.node->getContentSize().width * it.node->getScale();
            auto b = CCMenuItemSpriteExtra::create(it.node, this, it.cb);
            b->setPosition({x + w / 2.f, y});
            m_buttonMenu->addChild(b);
            reg(pg, b);
            x += w + gap;
        }
    }
    CCNode* arrowSpr(bool flip, float sc = .48f) {
        if (CCSpriteFrameCache::get()->spriteFrameByName("GJ_arrow_01_001.png")) {
            auto s = CCSprite::createWithSpriteFrameName("GJ_arrow_01_001.png");
            s->setFlipX(flip);
            s->setScale(sc);
            return s;
        }
        return mkSpr(flip ? ">" : "<", 24, "GJ_button_04.png", 18.f, .5f, 215);
    }
    void drawDots() {
        m_dots->clear();
        for (int i = 0; i < PAGE_COUNT; i++) {
            m_dots->drawDot({(i - 1.f) * 14.f, 0.f}, 2.6f,
                i == m_curPage ? ccc4f(1.f, .86f, .25f, 1.f) : ccc4f(.55f, .58f, .65f, .85f));
        }
    }
    void showPage() {
        for (int i = 0; i < PAGE_COUNT; i++)
            for (auto n : m_pg[i]) n->setVisible(i == m_curPage);
        drawDots();
    }

    bool init() override {
        const float W = 456.f, H = 284.f;
        if (!initBase(W, H, "soggy Bot")) return false;

        const float LCX = 116.f;
        const float LCW = 204.f;
        const float RCX = 335.f;

        addPanel(LCW, 100.f, {LCX, 198.f}, -1, 78);
        std::string act = "ACTIONS: " + std::to_string(Bot::macro.size());
        auto actLbl = addLabel(act.c_str(), "bigFont.fnt", {26.f, 234.f}, .26f, true);
        fitLabel(actLbl, 64.f, .26f);
        addLabel("MACRO", "goldFont.fnt", {LCX, 234.f}, .54f);

        CCNode* infoSpr = frameIcon("GJ_infoIcon_001.png", .56f);
        if (!infoSpr) infoSpr = mkSpr("?", 22, "GJ_button_04.png", 18.f, .5f, 215);
        addBtn(infoSpr, menu_selector(BotPopup::onInfo), {206.f, 234.f}, -1, 230);

        addTog(menu_selector(BotPopup::onRecordTog), Bot::recording, {LCX - 42.f, 208.f}, .8f);
        addTog(menu_selector(BotPopup::onPlay), Bot::playing, {LCX + 42.f, 208.f}, .8f);
        addLabel("RECORD", "bigFont.fnt", {LCX - 42.f, 187.f}, .27f);
        addLabel("PLAY", "bigFont.fnt", {LCX + 42.f, 187.f}, .27f);

        addRow({
            {mkSpr("Save", 66, "GJ_button_01.png", 20.f, .46f, 220), menu_selector(BotPopup::onSave)},
            {mkSpr("Load", 66, "GJ_button_01.png", 20.f, .46f, 220), menu_selector(BotPopup::onLoad)},
        }, LCX, 164.f, 10.f, LCW - 20.f);

        addPanel(LCW, 96.f, {LCX, 92.f}, -1, 78);
        addLabel("TOOLS", "goldFont.fnt", {LCX, 127.f}, .48f);

        addRow({
            {mkSpr("Auto Macro", 168, "GJ_button_02.png", 20.f, .42f, 225), menu_selector(BotPopup::onAuto)},
        }, LCX, 101.f, 0.f, LCW - 16.f);

        CCNode* folder = makeFolderIcon();
        fitTo(folder, 26.f);
        addBtn(folder, menu_selector(BotPopup::onImport), {LCX - 78.f, 66.f}, -1, 255);

        addRow({
            {mkSpr("Coords", 60, "GJ_button_01.png", 20.f, .42f, 225), menu_selector(BotPopup::onSave)},
            {mkSpr("Inputs", 60, "GJ_button_02.png", 20.f, .42f, 225), menu_selector(BotPopup::onCopyInputs)},
        }, LCX + 18.f, 66.f, 8.f, LCW - 56.f);

        addPanel(214.f, 204.f, {RCX, 146.f}, -1, 78);
        m_dots = CCDrawNode::create();
        m_dots->setPosition({RCX, 213.f});
        m_mainLayer->addChild(m_dots);
        addBtn(arrowSpr(false, .46f), menu_selector(BotPopup::onPagePrev), {250.f, 228.f}, -1, 225);
        addBtn(arrowSpr(true,  .46f), menu_selector(BotPopup::onPageFlip), {420.f, 228.f}, -1, 225);

        addLabel("HACKS", "goldFont.fnt", {RCX, 228.f}, .56f, false, 0);

        addPanel(190.f, 25.f, {RCX, 192.f}, 0, 62);
        addLabel("Speedhack", "bigFont.fnt", {248.f, 192.f}, .29f, true, 0);
        m_speedLbl = addLabel(fmt::format("{:.2f}", Bot::speedValue()).c_str(), "bigFont.fnt", {366.f, 192.f}, .29f, false, 0);
        addBtn(arrowSpr(false, .30f), menu_selector(BotPopup::onSpeedMinus), {342.f, 192.f}, 0, 225);
        addBtn(arrowSpr(true,  .30f), menu_selector(BotPopup::onSpeedPlus),  {390.f, 192.f}, 0, 225);
        addTog(menu_selector(BotPopup::onSpeedTog), Bot::speedOn, {414.f, 192.f}, .50f, 0);

        addPanel(190.f, 25.f, {RCX, 163.f}, 0, 62);
        addLabel("Noclip", "bigFont.fnt", {248.f, 163.f}, .29f, true, 0);
        addTog(menu_selector(BotPopup::onNoclip), Bot::noclip, {414.f, 163.f}, .50f, 0);

        addPanel(190.f, 25.f, {RCX, 134.f}, 0, 62);
        addLabel("Input Fixes", "bigFont.fnt", {248.f, 134.f}, .29f, true, 0);
        auto fixT = addTog(menu_selector(BotPopup::onSetting), Bot::setBDef("input-fixes", true), {414.f, 134.f}, .50f, 0);
        fixT->setUserObject("key", CCString::create("input-fixes"));

        auto tip = addLabel("Clock button (top right) toggles speed in a level", "bigFont.fnt", {RCX, 92.f}, .24f, false, 0);
        fitLabel(tip, 188.f, .24f);
        tip->setOpacity(185);

        addLabel("SETTINGS", "goldFont.fnt", {RCX, 228.f}, .56f, false, 1);
        struct Row { char const* text; char const* key; bool def; };
        Row rows[] = {
            {"Auto Restart", "auto-restart-play", true},
            {"Auto Safe Mode", "auto-safe-mode", false},
            {"Cheat Indicator", "cheat-indicator", false},
            {"Watermark", "watermark", false},
            {"Click Sounds", "click-sounds", false},
        };
        float y = 198.f;
        for (auto& r : rows) {
            addPanel(190.f, 22.f, {RCX, y}, 1, 62);
            auto lbl = addLabel(r.text, "bigFont.fnt", {248.f, y}, .27f, true, 1);
            fitLabel(lbl, 140.f, .27f);
            auto t = addTog(menu_selector(BotPopup::onSetting), Bot::setBDef(r.key, r.def), {414.f, y}, .48f, 1);
            t->setUserObject("key", CCString::create(r.key));
            y -= 24.f;
        }

        addLabel("EXTRAS", "goldFont.fnt", {RCX, 228.f}, .56f, false, 2);

        addPanel(190.f, 25.f, {RCX, 192.f}, 2, 62);
        addLabel("Layout Mode", "bigFont.fnt", {248.f, 192.f}, .29f, true, 2);
        addTog(menu_selector(BotPopup::onLayoutMode), Bot::layoutMode, {414.f, 192.f}, .50f, 2);

        addPanel(190.f, 25.f, {RCX, 163.f}, 2, 62);
        addLabel("TPS Bypass", "bigFont.fnt", {248.f, 163.f}, .29f, true, 2);
        m_tpsLbl = addLabel(std::to_string(Bot::tpsValue).c_str(), "bigFont.fnt", {366.f, 163.f}, .29f, false, 2);
        addBtn(arrowSpr(false, .30f), menu_selector(BotPopup::onTpsMinus), {342.f, 163.f}, 2, 225);
        addBtn(arrowSpr(true,  .30f), menu_selector(BotPopup::onTpsPlus),  {390.f, 163.f}, 2, 225);
        addTog(menu_selector(BotPopup::onTpsTog), Bot::tpsOn, {414.f, 163.f}, .50f, 2);

        addPanel(190.f, 25.f, {RCX, 134.f}, 2, 62);
        addLabel("PathFinder", "bigFont.fnt", {248.f, 134.f}, .29f, true, 2);
        addTog(menu_selector(BotPopup::onPathFinder), GatoPathFinder::isRunning(), {414.f, 134.f}, .50f, 2);

        std::string mode = GatoPathFinder::isRunning() ? "PathFinder" : Bot::recording ? "Recording" : Bot::playing ? "Playing" : "Idle";
        std::string nm = !Bot::macroName.empty() ? Bot::macroName : (Bot::macro.empty() ? "none" : "unsaved");
        std::string st = nm + " | " + mode;
        auto stLbl = addLabel(st.c_str(), "bigFont.fnt", {W / 2, 22.f}, .27f);
        fitLabel(stLbl, 176.f, .27f);

        auto noteSpr = CircleButtonSprite::create(
            CCLabelBMFont::create("♪", "bigFont.fnt"), CircleBaseColor::Blue, CircleBaseSize::Small);
        addBtn(noteSpr, menu_selector(BotPopup::onOpenMusic), {28.f, H - 24.f}, -1, 255);

        CCNode* gear = makeGearIcon();
        fitTo(gear, 30.f);
        addBtn(gear, menu_selector(BotPopup::onMoreSettings), {34.f, 22.f}, -1, 255);

        CCNode* trash = makeTrashIcon();
        fitTo(trash, 30.f);
        addBtn(trash, menu_selector(BotPopup::onDelete), {W - 34.f, 22.f}, -1, 255);

        showPage();
        return true;
    }

    void onOpenMusic(CCObject*) { MusicPlayerPopup::create()->show(); }

    void onInfo(CCObject*) {
        FLAlertLayer::create("soggy Bot",
            "<cg>Record</c>: records your inputs with coords.\n"
            "<cg>Play</c>: replays the loaded macro.\n"
            "<cg>Save</c>: saves macro with coordinates.\n"
            "<cg>Inputs</c>: exports a macro as GDR2 and xdBot inputs.\n"
            "<cg>Auto Macro</c>: temporarily disabled.\n"
            "<cg>PathFinder</c>: backtracks deaths to solve the level.",
            "OK")->show();
    }
    void onPageFlip(CCObject*) { m_curPage = (m_curPage + 1) % PAGE_COUNT; showPage(); }
    void onPagePrev(CCObject*) { m_curPage = (m_curPage + PAGE_COUNT - 1) % PAGE_COUNT; showPage(); }
    void onNoclip(CCObject* s) { Bot::noclip = !static_cast<CCMenuItemToggler*>(s)->isToggled(); }
    void onLayoutMode(CCObject* s) {
        Bot::layoutMode = !static_cast<CCMenuItemToggler*>(s)->isToggled();
        Notification::create(
            Bot::layoutMode ? "Layout Mode ON (re-enter level for full effect)" : "Layout Mode OFF",
            NotificationIcon::Info, 1.f
        )->show();
    }
    void onPathFinder(CCObject* s) {
        bool on = !static_cast<CCMenuItemToggler*>(s)->isToggled();
        if (!on) {
            GatoPathFinder::stop("PathFinder stopped.");
            return;
        }
        auto pl = PlayLayer::get();
        if (!pl) return;
        this->onClose(nullptr);
        GatoPathFinder::start(pl);
    }
    void onSpeedTog(CCObject* s) {
        Bot::speedOn = !static_cast<CCMenuItemToggler*>(s)->isToggled();
        Bot::applyTimeScale();
    }
    void changeSpeed(double delta) {
        double v = std::clamp(std::round((Bot::speedValue() + delta) * 100.0) / 100.0, 0.05, 2.0);
        Mod::get()->setSettingValue<double>("speed-value", v);
        m_speedLbl->setString(fmt::format("{:.2f}", v).c_str());
        if (Bot::speedOn) Bot::applyTimeScale();
    }
    void onSpeedMinus(CCObject*) { changeSpeed(-0.05); }
    void onSpeedPlus(CCObject*) { changeSpeed(0.05); }

    void onTpsTog(CCObject* s) { Bot::tpsOn = !static_cast<CCMenuItemToggler*>(s)->isToggled(); }
    void changeTps(int delta) {
        Bot::tpsValue = std::clamp(Bot::tpsValue + delta, 30, 960);
        m_tpsLbl->setString(std::to_string(Bot::tpsValue).c_str());
    }
    void onTpsMinus(CCObject*) { changeTps(-30); }
    void onTpsPlus(CCObject*) { changeTps(30); }

    void onRecordTog(CCObject* s) {
        bool on = !static_cast<CCMenuItemToggler*>(s)->isToggled();
        if (!on) {
            Bot::recording = false;
            Notification::create("Recording stopped", NotificationIcon::Info)->show();
            return;
        }
        auto pl = PlayLayer::get();
        if (!pl) return;
        GatoPathFinder::stop();
        Bot::macro.clear(); Bot::macroName.clear(); Bot::inputOnlyMacro = false;
        Bot::idx = 0; Bot::lastFrame = -1; Bot::fixStarted = false;
        Bot::playing = false;
        Bot::recording = true;
        if (!pl->m_isPracticeMode) pl->togglePracticeMode(true);
        this->onClose(nullptr);
        if (auto pause = CCDirector::get()->getRunningScene()->getChildByType<PauseLayer>(0))
            pause->onResume(nullptr);
        pl->resetLevel();
        Notification::create("Recording macro (practice mode)", NotificationIcon::Info)->show();
    }
    void onPlay(CCObject* s) {
        auto t = static_cast<CCMenuItemToggler*>(s);
        bool on = !t->isToggled();
        if (on && Bot::macro.empty()) {
            t->toggle(true);
            FLAlertLayer::create("soggy Bot", "Record or load a macro first.", "OK")->show();
            return;
        }
        Bot::playing = on;
        Bot::fixStarted = false;
        if (on) {
            GatoPathFinder::stop();
            Bot::recording = false;
            Bot::idx = 0;
            Bot::lastFrame = -1;
            if (Bot::setBDef("auto-restart-play", true)) {
                if (auto pl = PlayLayer::get()) {
                    this->onClose(nullptr);
                    if (auto pause = CCDirector::get()->getRunningScene()->getChildByType<PauseLayer>(0))
                        pause->onResume(nullptr);
                    pl->resetLevel();
                }
            }
        }
    }
    void onSetting(CCObject* s) {
        auto t = dynamic_cast<CCMenuItemToggler*>(s);
        if (!t) return;
        auto keyObj = dynamic_cast<CCString*>(t->getUserObject("key"));
        if (!keyObj) return;
        char const* key = keyObj->getCString();
        if (Mod::get()->hasSetting(key)) {
            Mod::get()->setSettingValue<bool>(key, !t->isToggled());
        }
    }
    void onSave(CCObject*) { SavePopup::create()->show(); }
    void onLoad(CCObject*) { MacroListPopup::create(false)->show(); }
    void onDelete(CCObject*) { MacroListPopup::create(true)->show(); }
    void onImport(CCObject*) { pickMacroFile(); }
    void onCopyInputs(CCObject*) { CopyInputsSelectPopup::create()->show(); }
    void onMoreSettings(CCObject*) { geode::openSettingsPopup(Mod::get()); }
    void onAuto(CCObject*) {
        auto alert = FLAlertLayer::create(
            "AUTO MACRO",
            "AUTO MACRO TEMPORARILY DISABLED BECAUSE IT CAUSED CRASHES AND DID NOT WORK CORRECTLY.",
            "OK"
        );
        if (alert && alert->m_mainLayer) {
            for (auto child : CCArrayExt<CCNode*>(alert->m_mainLayer->getChildren())) {
                if (auto lbl = typeinfo_cast<CCLabelBMFont*>(child)) {
                    std::string txt = lbl->getString();
                    if (txt.find("AUTO MACRO TEMPORARILY DISABLED") != std::string::npos) {
                        fitLabel(lbl, 310.f, 0.72f);
                    }
                }
            }
        }
        alert->show();
    }
public:
    static BotPopup* create() {
        auto r = new BotPopup();
        if (r->init()) { r->autorelease(); return r; }
        delete r; return nullptr;
    }
};

class $modify(BotPause, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();
        Bot::resetTimeScale();
        auto spr = CircleButtonSprite::create(
            CCLabelBMFont::create("B", "bigFont.fnt"), CircleBaseColor::Green, CircleBaseSize::Small);
        auto btn = CCMenuItemSpriteExtra::create(spr, this, menu_selector(BotPause::onBot));
        btn->setID("macro-bot-button"_spr);
        auto leftMenu = this->getChildByID("left-button-menu");
        if (leftMenu) {
            leftMenu->addChild(btn);
            leftMenu->updateLayout();
        } else {
            auto fallbackMenu = CCMenu::create();
            fallbackMenu->setPosition({30.f, 30.f});
            fallbackMenu->addChild(btn);
            this->addChild(fallbackMenu);
        }
    }
    void onBot(CCObject*) { BotPopup::create()->show(); }
};
