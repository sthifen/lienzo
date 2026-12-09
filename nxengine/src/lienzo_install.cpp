// Port sin interfaz de NxEntry::DoInstall (NXThemes Installer, SwitchThemesNX/source/Pages/ThemeEntry/NxEntry.cpp).
#include "lienzo_install.hpp"

#include <sys/stat.h>
#include <unistd.h>

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <optional>
#include <variant>

#include "Dialogs.hpp"
#include "SwitchThemesCommon/Common.hpp"
#include "SwitchThemesCommon/Layouts/Patches.hpp"
#include "SwitchThemesCommon/NXTheme.hpp"
#include "SwitchThemesCommon/Patcher.hpp"
#include "SwitchThemesCommon/SarcLib/Sarc.hpp"
#include "SwitchThemesCommon/SarcLib/Yaz0.hpp"
#include "SwitchTools/RomfsCache.hpp"
#include "SwitchTools/hactool.hpp"
#ifdef __SWITCH__
#include <switch.h>
#endif

namespace nxi {
std::function<void(const std::string&)> g_status;
void set_status(std::function<void(const std::string&)> fn) { g_status = std::move(fn); }

namespace {
const std::string kContents = "sdmc:/atmosphere/contents/";

std::string romfs_dir(const std::string& id) { return kContents + id + "/romfs/"; }

bool exists(const std::string& p) {
    struct stat st;
    return stat(p.c_str(), &st) == 0;
}

void mkdirs(const std::string& path) {
    std::error_code ec;
    std::filesystem::create_directories(path, ec);
}

bool write(const std::string& path, const std::vector<u8>& d) {
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) return false;
    bool ok = d.empty() || fwrite(d.data(), 1, d.size(), f) == d.size();
    fclose(f);
    return ok;
}

// fs::theme::CreateStructure: carpeta del título con fsmitm.flag y romfs/lyt
void create_structure(const std::string& id) {
    mkdirs(kContents + id);
    if (!exists(kContents + id + "/fsmitm.flag")) write(kContents + id + "/fsmitm.flag", {});
    mkdirs(romfs_dir(id) + "lyt");
}

void write_version_file() {
    std::vector<u8> v(hos::VersionHash.begin(), hos::VersionHash.end());
    write(kContents + ThemeTargetInfo::TitleIdToString(ThemeTargetInfo::QlaunchID) + "/version_hash.bin", v);
}

bool sarc_open(const std::vector<u8>& data, SARC::SarcData* out) {
    if (data.empty()) return false;
    auto f = Yaz0::Decompress(data);
    *out = SARC::Unpack(f);
    return true;
}

std::vector<u8> sarc_pack(SARC::SarcData& data) {
    auto packed = SARC::Pack(data);
    return Yaz0::Compress(packed.data, 3, packed.align);
}

bool patch_layout(SwitchThemesCommon::SzsPatcher& patcher, std::string_view json, const std::string& part, InstallResult& r) {
    patcher.CompatFixes = SwitchThemesCommon::LayoutCompatibilityOption::Default;
    bool ok = json.empty() ? patcher.PatchLayouts() : patcher.PatchLayouts(Patches::LoadLayout(json), part);
    if (!ok) { r.error = "No se pudo aplicar el diseño a " + part + "."; return false; }
    if (patcher.TotalNonCompatibleFixes > 0)
        r.warnings.push_back("Parte del diseño no es compatible con tu firmware y se omitió.");
    return true;
}

std::string lock_patch_path(const std::string& build) {
    return "sdmc:/atmosphere/exefs_patches/NxThemesInstaller/" + build + ".ips";
}

InstallResult install_impl(const std::vector<uint8_t>& data) {
    InstallResult r;
    NxTheme theme = NxTheme::TryLoad(data);
    if (!theme.IsValid()) { r.error = "Tema inválido: " + theme.error.value_or("?"); return r; }
    const ThemeTargetInfo* target = ThemeTargetInfo::Find(theme.manifest->Target);
    if (!target) { r.error = "Parte del menú desconocida."; return r; }
    const std::string part = theme.manifest->Target;

    const auto& baseSzs = RomfsCache::GetFile(*target);
    const std::string commonDest = romfs_dir("0100000000001000") + "lyt/common.szs";
    if (part == "home" && exists(commonDest)) remove(commonDest.c_str());

    bool patchBgInCommon = hos::Version.major <= 5 && (part == "news" || part == "apps" || part == "set");
    bool hasCommonLayout = part == "home" && theme.HasCommonLayout();

    std::optional<FileData> image;
    if (theme.HasMainImage()) {
        auto img = theme.GetConvertedMainImage();
        if (std::holds_alternative<std::string>(img)) { r.error = "Fondo: " + std::get<std::string>(img); return r; }
        image = std::get<FileData>(img);
    }

    if (hasCommonLayout || patchBgInCommon) {
        const auto& commonSzs = RomfsCache::GetFile(ThemeTargetInfo::QlaunchCommon);
        SARC::SarcData sarc;
        if (!sarc_open(commonSzs, &sarc)) { r.error = "No se pudo abrir common.szs."; return r; }
        SwitchThemesCommon::SzsPatcher patcher(sarc);
        if (patchBgInCommon && image && !patcher.PatchMainBG(*image)) { r.error = "No se pudo poner el fondo."; return r; }
        if (hasCommonLayout && !patch_layout(patcher, theme.GetCommonLayout(), "common.szs", r)) return r;
        create_structure("0100000000001000");
        write(commonDest, sarc_pack(patcher.GetFinalSarc()));
        write_version_file();
    }

    SARC::SarcData sarc;
    if (!sarc_open(baseSzs, &sarc)) { r.error = "No se pudo abrir el archivo del menú."; return r; }
    SwitchThemesCommon::SzsPatcher patcher(sarc);
    const std::string contentId = target->StringContentId();
    const std::string szsName = target->SzsFile.substr(target->SzsFile.find_last_of('/') + 1);
    bool patched = false;

    if (!patchBgInCommon) {
        if (!patcher.DetectedSarc()) { r.error = "Tu firmware tiene un " + szsName + " que no reconozco."; return r; }
        if (image) {
            if (!patcher.PatchMainBG(*image)) { r.error = "No se pudo poner el fondo en " + szsName + "."; return r; }
            patched = true;
        }
    }

    auto apply_layout = [&]() {
        if (!theme.HasMainLayout()) return true;
        if (!patch_layout(patcher, theme.GetMainLayout(), part, r)) return false;
        patched = true;
        return true;
    };
    if (theme.manifest->Version <= 8 && !apply_layout()) return r;

    // Íconos de los botones
    if (Patches::textureReplacement::NxNameToList.count(part)) {
        for (const TextureReplacement& t : Patches::textureReplacement::NxNameToList[part]) {
            if (!theme.HasImagePart(t.NxThemeName)) continue;
            auto dds = theme.GetImagePart(t.NxThemeName, t.W, t.H);
            if (std::holds_alternative<std::string>(dds)) {
                r.warnings.push_back("Ícono " + t.NxThemeName + ": " + std::get<std::string>(dds));
                continue;
            }
            if (!patcher.PatchAppletIcon(std::get<FileData>(dds), t.NxThemeName))
                r.warnings.push_back("No se pudo poner el ícono " + t.NxThemeName + ".");
            else patched = true;
        }
    }

    if (theme.manifest->Version >= 9 && !apply_layout()) return r;

    if (patched) {
        create_structure(contentId);
        if (!write(romfs_dir(contentId) + "lyt/" + szsName, sarc_pack(patcher.GetFinalSarc()))) {
            r.error = "No se pudo escribir en la tarjeta SD.";
            return r;
        }
    }
    if (target->TitleId == ThemeTargetInfo::QlaunchID) write_version_file();
    r.ok = true;
    return r;
}
} // namespace

bool init(std::string& err) {
#ifdef __SWITCH__
    if (R_FAILED(setsysInitialize())) { err = "No se pudo leer la versión del sistema."; return false; }
    SetSysFirmwareVersion fw;
    ::Result rc = setsysGetFirmwareVersion(&fw);
    setsysExit();
    if (R_FAILED(rc)) { err = "No se pudo leer la versión del sistema."; return false; }
    hos::Version = {fw.major, fw.minor, fw.micro};
    memcpy(hos::VersionHash.data(), fw.version_hash, sizeof(fw.version_hash));
#else
    hos::Version = {20, 0, 0};
    memcpy(hos::VersionHash.data(), "fakever", sizeof("fakever"));
#endif
    return true;
}

int firmware_major() { return hos::Version.major; }

InstallResult install(const std::vector<uint8_t>& nxtheme) {
    try {
        return install_impl(nxtheme);
    } catch (const std::exception& e) {
        InstallResult r;
        r.error = e.what();
        return r;
    }
}

void uninstall_part(const std::string& part) {
    const ThemeTargetInfo* t = ThemeTargetInfo::Find(part);
    if (!t) return;
    std::string szs = t->SzsFile.substr(t->SzsFile.find_last_of('/') + 1);
    std::string p = romfs_dir(t->StringContentId()) + "lyt/" + szs;
    remove(p.c_str());
    if (part == "home") remove((romfs_dir("0100000000001000") + "lyt/common.szs").c_str());
}

bool ensure_lock_patches(std::string& err) {
    if (hos::Version.major < 9) return true;
    try {
        std::string build = hactool::QlaunchBuildID();
        std::string dst = lock_patch_path(build);
        if (exists(dst)) return true;
        std::string src = "romfs:/patches/" + build + ".ips";
        FILE* f = fopen(src.c_str(), "rb");
        if (!f) { err = "No hay parche de bloqueo para tu firmware."; return false; }
        std::vector<u8> d;
        u8 b[4096];
        size_t n;
        while ((n = fread(b, 1, sizeof(b), f)) > 0) d.insert(d.end(), b, b + n);
        fclose(f);
        mkdirs("sdmc:/atmosphere/exefs_patches/NxThemesInstaller");
        if (!write(dst, d)) { err = "No se pudo escribir el parche de bloqueo."; return false; }
        return true;
    } catch (const std::exception& e) {
        err = e.what();
        return false;
    }
}
} // namespace nxi
