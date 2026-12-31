// Keep the shared cellFs descriptor table and its normal read/seek/close handlers.
#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <random>
#include <set>
#include <string>
#include <vector>
#include "unzip.h"
#ifdef _WIN32
#include "iowin32.h"
#include <io.h>
#include <fcntl.h>
#endif

#include "question_pack_relocate.h"
#include "mod_assets.h"
#include "mod_merge.h"
#include "question_pack_ids.h"
#include "ppu_fs.cpp"

#if defined(BUZZ_STANDALONE) && !defined(__ANDROID__)
#ifdef _WIN32
#include <bcrypt.h>
#elif defined(__APPLE__)
#include <CommonCrypto/CommonDigest.h>
#else
#include <openssl/evp.h>
#endif

#include "profile_cast.h"
namespace {
buzz_profiles::Profiles profiles;
std::mutex profileMutex;
}
extern "C" size_t buzz_profile_read(void *data,size_t size,size_t count,FILE *fp) {
    auto got=std::fread(data,size,count,fp);
    if (size==1 && got==196608) {
        std::lock_guard lock(profileMutex);
        auto changes=profiles.load(static_cast<unsigned char *>(data),got);
        fprintf(stderr,"[profiles] resolved %u selections for %u characters\n",changes,profiles.cast.size);
    }
    return got;
}
extern "C" size_t buzz_profile_write(const void *data,size_t size,size_t count,FILE *fp) {
    if (size!=1 || count!=196608) return std::fwrite(data,size,count,fp);
    std::lock_guard lock(profileMutex);
    auto *bytes=static_cast<const unsigned char *>(data);
    std::vector<unsigned char> copy(bytes,bytes+count);
    profiles.preserve(copy.data(),count);
    return std::fwrite(copy.data(),size,count,fp);
}
namespace {
namespace fs = std::filesystem;
struct Pack {
    fs::path source;
    std::string folder, name;
    uint64_t size;
    unsigned number;
    std::string language;
    std::string key() const { return folder + "/" + name; }
};

struct Archive {
    unzFile zip;
    explicit Archive(const fs::path &path) {
#ifdef _WIN32
        zlib_filefunc64_def io{};
        fill_win32_filefunc64W(&io);
        zip = unzOpen2_64(path.c_str(), &io);
#else
        zip = unzOpen64(path.c_str());
#endif
        if (!zip)
            throw std::runtime_error("invalid ZIP archive");
    }
    ~Archive() { unzClose(zip); }
    Archive(const Archive &) = delete;
};
Pack inspect(const fs::path &path) {
    Archive archive(path);
    auto zip = archive.zip;
    std::set<std::string> files;
    std::string language;
    unsigned number = 0;
    int status = unzGoToFirstFile(zip);
    for (; status == UNZ_OK; status = unzGoToNextFile(zip)) {
        unz_file_info64 info{};
        char entry[512]{};
        if (unzGetCurrentFileInfo64(zip, &info, entry, sizeof entry, nullptr, 0, nullptr, 0) != UNZ_OK ||
            info.size_filename >= sizeof entry || info.size_filename != strlen(entry) ||
            info.compression_method || (info.flag & 1) || files.size() >= 100000 ||
            !files.emplace(entry).second)
            throw std::runtime_error("unsupported or duplicate entry");
        const std::string name(entry);
        if (name.find("..") != std::string::npos || name.find('\\') != std::string::npos || name.empty() ||
            name.front() == '/' || name.find(':') != std::string::npos)
            throw std::runtime_error("invalid entry path");
        if (!name.ends_with(".qak"))
            continue;
        std::array<unsigned char, 0x177> header{};
        if (unzOpenCurrentFile(zip) != UNZ_OK)
            throw std::runtime_error("invalid question file");
        const int n = unzReadCurrentFile(zip, header.data(), (unsigned)header.size());
        const int result = unzCloseCurrentFile(zip);
        if (n != (int)header.size() || result != UNZ_OK || header[0] != 0xfe || header[1] != 0xff)
            throw std::runtime_error("invalid question header");
        const unsigned id = header[18] | (header[19] << 8);
        const std::string lang((const char *)header.data() + 0x174, 3);
        if (id < 101 || id > 9999 ||
            lang.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ") != std::string::npos ||
            !name.starts_with(lang + "/ROUNDS/") || (number && (number != id || lang != language)))
            throw std::runtime_error("inconsistent question pack ID or language");
        number = id;
        language = lang;
    }
    if (!number || status != UNZ_END_OF_LIST_OF_FILE)
        throw std::runtime_error("missing question data");
    for (const auto &file : files) {
        if (!file.ends_with(".qak"))
            continue;
        for (auto ext : {"kaq", "hdr", "hst"})
            if (!files.count(file.substr(0, file.size() - 3) + ext))
                throw std::runtime_error("missing round data");
    }
    for (auto script :
         {"register", "GENERATED/questioncategories", "GENERATED/addpackinfo", "GENERATED/roundpackages"})
        if (!files.count(language + "/SCRIPTS/" + script + ".clu"))
            throw std::runtime_error("missing pack script");
    const auto folder = "PACK" + std::to_string(number + 10000).substr(1);
    return {path, folder, language + folder + ".edat", fs::file_size(path), number, language};
}

bool identical(const Pack &a, const Pack &b) {
    if (a.size != b.size)
        return false;
    std::ifstream left(a.source, std::ios::binary), right(b.source, std::ios::binary);
    std::array<char, 32768> x, y;
    for (uint64_t rest = a.size; rest;) {
        const auto n = std::min<uint64_t>(rest, x.size());
        if (!left.read(x.data(), n) || !right.read(y.data(), n) || memcmp(x.data(), y.data(), n))
            return false;
        rest -= n;
    }
    return true;
}

std::map<std::string, Pack> packs;
struct Entry {
    std::string name;
    const Pack *file;
};
using Entries = std::vector<Entry>;
std::map<std::string, Entries> directories;
std::string root;
struct Cursor {
    const Entries *entries;
    bool synthetic;
    size_t index;
};
Cursor cursors[FS_MAX]{};
std::mutex cursorMutex;

std::vector<Pack> loose;
struct WorkingCopy {
    fs::path dir, path;
    explicit WorkingCopy(const std::string &name) {
        std::random_device random;
        dir = fs::temp_directory_path() /
              ("buzz-pack-" + std::to_string(random()) + "-" + std::to_string(random()));
        path = dir / name;
        if (!fs::create_directory(dir))
            throw std::runtime_error("cannot create working directory");
    }
#ifdef _WIN32
    HANDLE lifetime = INVALID_HANDLE_VALUE;
    void deleteOnExit() {
        // The game can exit while the guest still holds an open descriptor.
        lifetime = CreateFileW(path.c_str(), DELETE, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr,
                               OPEN_EXISTING, FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    }
#endif
    ~WorkingCopy() {
#ifdef _WIN32
        if (lifetime != INVALID_HANDLE_VALUE)
            CloseHandle(lifetime);
#endif
        std::error_code ec;
        fs::remove(path, ec);
        fs::remove(dir, ec);
    }
};
std::vector<std::unique_ptr<WorkingCopy>> copies, mergedAssets;

relocation::IDs categories(const Pack &pack) {
    Archive archive(pack.source);
    const auto name = pack.language + "/SCRIPTS/GENERATED/questioncategories.clu";
    unz_file_info64 info{};
    relocation::require(unzLocateFile(archive.zip, name.c_str(), 1) == UNZ_OK &&
                        unzGetCurrentFileInfo64(archive.zip, &info, nullptr, 0, nullptr, 0, nullptr, 0) ==
                            UNZ_OK &&
                        info.uncompressed_size <= 16 * 1024 * 1024);
    return relocation::Chunk(relocation::metadata(archive.zip, unsigned(info.uncompressed_size)))
        .categories(pack.number);
}

std::string label(const fs::path &path) {
    const auto bytes = path.filename().u8string();
    return {reinterpret_cast<const char *>(bytes.data()), bytes.size()};
}

// Hash the original file, never the temporary copy whose metadata we change.
std::string fingerprint(const Pack &pack) {
    std::ifstream input(pack.source, std::ios::binary);
    std::array<unsigned char, 32> digest{};
    auto check = [](bool ok) {
        if (!ok)
            throw std::runtime_error("cannot calculate pack SHA-256");
    };
#ifdef _WIN32
    struct Hash {
        BCRYPT_ALG_HANDLE algorithm{};
        BCRYPT_HASH_HANDLE handle{};
        ~Hash() {
            if (handle)
                BCryptDestroyHash(handle);
            if (algorithm)
                BCryptCloseAlgorithmProvider(algorithm, 0);
        }
    } hash;
    check(BCryptOpenAlgorithmProvider(&hash.algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) == 0);
    check(BCryptCreateHash(hash.algorithm, &hash.handle, nullptr, 0, nullptr, 0, 0) == 0);
#elif defined(__APPLE__)
    CC_SHA256_CTX hash;
    check(CC_SHA256_Init(&hash) == 1);
#else
    std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)> hash(EVP_MD_CTX_new(), EVP_MD_CTX_free);
    check(hash && EVP_DigestInit_ex(hash.get(), EVP_sha256(), nullptr) == 1);
#endif
    std::array<unsigned char, 65536> buffer;
    for (uint64_t left = pack.size; left;) {
        const unsigned n = unsigned(std::min<uint64_t>(left, buffer.size()));
        check(bool(input.read(reinterpret_cast<char *>(buffer.data()), n)));
#ifdef _WIN32
        check(BCryptHashData(hash.handle, buffer.data(), n, 0) == 0);
#elif defined(__APPLE__)
        check(CC_SHA256_Update(&hash, buffer.data(), n) == 1);
#else
        check(EVP_DigestUpdate(hash.get(), buffer.data(), n) == 1);
#endif
        left -= n;
    }
    check(input.peek() == EOF && !input.bad());
#ifdef _WIN32
    check(BCryptFinishHash(hash.handle, digest.data(), unsigned(digest.size()), 0) == 0);
#elif defined(__APPLE__)
    check(CC_SHA256_Final(digest.data(), &hash) == 1);
#else
    check(EVP_DigestFinal_ex(hash.get(), digest.data(), nullptr) == 1);
#endif
    constexpr char digits[] = "0123456789abcdef";
    std::string result;
    for (unsigned char c : digest) {
        result += digits[c >> 4];
        result += digits[c & 15];
    }
    return result;
}

const fs::path registry = "../QuestionPacks/pack-ids.tsv";
void saveHistory(const pack_ids::History &history) {
    auto temp = registry;
    temp += "." + std::to_string(std::random_device{}()) + ".tmp";
    try {
        std::ofstream out;
        out.exceptions(std::ios::badbit | std::ios::failbit);
        out.open(temp, std::ios::binary);
        pack_ids::write(out, history);
        out.close();
        fs::rename(temp, registry);
    } catch (const std::exception &e) {
        std::error_code ec;
        fs::remove(temp, ec);
        fprintf(stderr, "[packs] Cannot save pack-ids.tsv: %s\n", e.what());
    }
}

void assignPacks(const fs::path &installed) {
    pack_ids::Occupied reserved;
    std::map<std::string, std::vector<const Pack *>> seen;
    std::vector<Pack> physical;
    std::vector<const Pack *> candidates;
    std::vector<pack_ids::Request> requests;
    std::set<pack_ids::Identity> unique;
    for (const auto &base : {installed, fs::path("dev_hdd0/game/BCES00195/USRDIR"),
                             fs::path("dev_hdd0/game/BCES00098/USRDIR")}) {
        if (!fs::is_directory(base))
            continue;
        for (const auto &entry : fs::directory_iterator(base)) {
            const auto folder = label(entry.path());
            if (!folder.starts_with("PACK") || folder.size() != 8 || !entry.is_directory())
                continue;
            for (const auto &file : fs::directory_iterator(entry)) {
                auto name = label(file.path());
                if (name.ends_with(".EDAT"))
                    name.replace(name.size() - 5, 5, ".edat");
                if (!file.is_regular_file() || name.size() != 16 || name.substr(3) != folder + ".edat" ||
                    folder.find_first_not_of("0123456789", 4) != std::string::npos)
                    continue;
                const auto number = unsigned(std::stoi(folder.substr(4)));
                if (number < 101)
                    continue;
                physical.push_back({file.path(), folder, name, file.file_size(), number, name.substr(0, 3)});
            }
        }
    }
    for (auto &pack : physical) {
        seen[pack.key()].push_back(&pack);
        reserved[pack.language].insert(pack.number);
    }
    for (const auto &pack : loose) {
        try {
            pack_ids::Identity key{pack.language, fingerprint(pack)};
            const auto &installedCopies = seen[pack.key()];
            if (!unique.insert(key).second ||
                std::any_of(installedCopies.begin(), installedCopies.end(),
                            [&](auto other) { return identical(*other, pack); })) {
                fprintf(stderr, "[packs] Skipping %s: duplicate (%s)\n", label(pack.source).c_str(),
                        pack.key().c_str());
                continue;
            }
            candidates.push_back(&pack);
            requests.push_back({key, pack.number});
        } catch (const std::exception &e) {
            fprintf(stderr, "[packs] Skipping %s: %s\n", label(pack.source).c_str(), e.what());
        }
    }
    std::ifstream input(registry, std::ios::binary);
    auto history = pack_ids::read(input);
    std::error_code ec;
    const bool writable = input.is_open() ? !input.bad() : !fs::exists(registry, ec) && !ec;
    input.close();
    if (!writable)
        fprintf(stderr, "[packs] Cannot read pack-ids.tsv, using temporary assignments\n");
    const auto saved = history;
    pack_ids::assign(requests, reserved, saved);
    std::vector<size_t> pending;
    for (size_t i = 0; i < candidates.size(); ++i) {
        const auto &pack = *candidates[i];
        const auto &request = requests[i];
        if (!request.assigned) {
            fprintf(stderr, "[packs] Skipping %s: no free pack ID\n", label(pack.source).c_str());
        } else if (request.assigned == pack.number) {
            packs.emplace(pack.key(), pack);
            pack_ids::remember(history, request.key, pack.number);
            fprintf(stderr, "[packs] %s -> %s\n", label(pack.source).c_str(), pack.key().c_str());
        } else
            pending.push_back(i);
    }
    // Allocate categories in stable pack order as well, regardless of filename.
    std::sort(pending.begin(), pending.end(),
              [&](size_t a, size_t b) { return requests[a].assigned < requests[b].assigned; });
    for (auto index : pending) {
        const auto *pack = candidates[index];
        const auto id = requests[index].assigned;
        try {
            relocation::IDs used;
            auto reserve = [&](const Pack &other) {
                if (other.language != pack->language)
                    return;
                const auto ids = categories(other);
                used.insert(ids.begin(), ids.end());
            };
            for (const auto &other : physical)
                reserve(other);
            for (const auto &[key, other] : packs)
                reserve(other);
            relocation::Mapping mapping{pack->number, id, {}, {}};
            unsigned next = 500;
            for (unsigned old : categories(*pack)) {
                while (used.count(next))
                    ++next;
                if (next > 999)
                    throw std::runtime_error("no free category IDs");
                mapping.cats.emplace(old, next++);
            }
            auto copy = std::make_unique<WorkingCopy>(pack->language + relocation::folder(id) + ".edat");
            Archive archive(pack->source);
            relocation::copyArchive(archive.zip, mapping, copy->path);
            auto result = inspect(copy->path);
            relocation::require(result.number == id && result.language == pack->language &&
                                categories(result).size() == mapping.cats.size());
            copies.push_back(std::move(copy));
            pack_ids::remember(history, requests[index].key, id);
            packs.emplace(result.key(), result);
            fprintf(stderr, "[packs] Remapped %s: %s -> %s (%zu categories)\n", label(pack->source).c_str(),
                    pack->key().c_str(), result.key().c_str(), mapping.cats.size());
        } catch (const std::exception &e) {
            fprintf(stderr, "[packs] Skipping %s: cannot resolve conflict: %s\n", label(pack->source).c_str(),
                    e.what());
        }
    }
    if (writable && history != saved)
        saveHistory(history);
}

void discover(const fs::path &dir) {
    std::vector<fs::path> paths;
    for (const auto &entry : fs::directory_iterator(dir)) {
        if (!fs::is_regular_file(entry.symlink_status()))
            continue;
        auto ext = entry.path().extension().u8string();
        for (auto &c : ext)
            if (c >= 'A' && c <= 'Z')
                c += 'a' - 'A';
        if (ext == u8".edat")
            paths.push_back(entry.path());
    }
    std::sort(paths.begin(), paths.end());
    for (const auto &path : paths) {
        try {
            loose.push_back(inspect(path));
        } catch (const std::exception &e) {
            fprintf(stderr, "[packs] Skipping %s: %s\n", label(path).c_str(), e.what());
        }
    }
}

std::string guestPath(ppu_context *ctx) {
    char path[1024];
    guest_strcpy(path, (uint32_t)ctx->gpr[3], sizeof path);
    return path;
}
void openDirectory(ppu_context *ctx) {
    auto path = guestPath(ctx);
    while (!path.empty() && path.back() == '/')
        path.pop_back();
    cellFsOpendir(ctx);
    if (!ctx->gpr[4])
        return;
    std::lock_guard lock(cursorMutex);
    if (root.empty() &&
        (path == "/dev_hdd0/game/BCUS98209/USRDIR" || path == "/dev_hdd0/game/BCES00440/USRDIR" ||
         path == "/dev_hdd0/game/BCES00644/USRDIR" || path == "/dev_hdd0/game/BCES00645/USRDIR" ||
         path == "/dev_hdd0/game/BCES00646/USRDIR" || path == "/dev_hdd0/game/BCES00647/USRDIR")) {
        root = path + "/";
        try {
            assignPacks(path.substr(1));
#ifdef _WIN32
            for (auto &copy : copies)
                copy->deleteOnExit();
#endif
        } catch (const std::exception &e) {
            fprintf(stderr, "[packs] Cannot assign packs: %s\n", e.what());
        }
        std::error_code ec;
        for (const auto &[key, pack] : packs) {
            const auto directory = path + "/" + pack.folder;
            if (fs::exists(root.substr(1) + key, ec) || ec) {
                fprintf(stderr, "[packs] Installed file takes priority: %s\n", key.c_str());
                continue;
            }
            if (!directories.count(directory) && !fs::exists(directory.substr(1), ec) && !ec)
                directories[path].push_back({pack.folder, nullptr});
            directories[directory].push_back({pack.name, &pack});
        }
    }
    const auto it = directories.find(path);
    const auto *entries = it == directories.end() ? nullptr : &it->second;
    const bool synthetic = ctx->gpr[3] != CELL_OK;
    if (synthetic) {
        if (!entries)
            return;
        DIR *d = opendir(".");
        if (!d)
            return;
        const int fd = fd_alloc_dir(d);
        if (fd < 0) {
            closedir(d);
            return;
        }
        vm_write32((uint32_t)ctx->gpr[4], fd);
        ctx->gpr[3] = CELL_OK;
    }
    const auto fd = vm_read32((uint32_t)ctx->gpr[4]);
    if (fd < FS_MAX)
        cursors[fd] = {entries, synthetic, 0};
}
void readDirectory(ppu_context *ctx) {
    unsigned fd = (uint32_t)ctx->gpr[3];
    std::lock_guard lock(cursorMutex);
    if (fd >= FS_MAX || !fd_dir(fd) || !cursors[fd].entries)
        return cellFsReaddir(ctx);
    auto &cursor = cursors[fd];
    const auto out = (uint32_t)ctx->gpr[4], count = (uint32_t)ctx->gpr[5];
    const uint64_t limit = ppu_vm_size ? ppu_vm_size : 0x100000000ull;
    if (!out || uint64_t(out) + 0x102 > limit || (count && uint64_t(count) + 8 > limit)) {
        ctx->gpr[3] = 0x8001000Du;
        return;
    }
    if (!cursor.synthetic) {
        cellFsReaddir(ctx);
        if (ctx->gpr[3] != CELL_OK || !count || vm_read64(count))
            return;
    }
    ctx->gpr[3] = CELL_OK;
    if (cursor.index == cursor.entries->size()) {
        if (count)
            vm_write64(count, 0);
        return;
    }
    const auto &entry = cursor.entries->at(cursor.index++);
    const auto &folder = entry.name;
    vm_base[out] = entry.file ? CELL_FS_TYPE_REG : CELL_FS_TYPE_DIR;
    vm_base[out + 1] = (uint8_t)folder.size();
    memcpy(vm_base + out + 2, folder.c_str(), folder.size() + 1);
    if (count)
        vm_write64(count, 0x102);
}
void readEntries(ppu_context *ctx) {
    const uint32_t fd = ctx->gpr[3], out = ctx->gpr[4], bytes = ctx->gpr[5], count = ctx->gpr[6];
    std::lock_guard lock(cursorMutex);
    if (fd >= FS_MAX || !fd_dir(fd) || !cursors[fd].entries)
        return cellFsGetDirectoryEntries(ctx);
    auto &cursor = cursors[fd];
    const uint64_t limit = ppu_vm_size ? ppu_vm_size : 0x100000000ull;
    if (!out || !count || uint64_t(out) + bytes > limit || uint64_t(count) + 4 > limit) {
        ctx->gpr[3] = 0x8001000Du;
        return;
    }
    uint32_t n = 0;
    if (!cursor.synthetic) {
        cellFsGetDirectoryEntries(ctx);
        if (ctx->gpr[3] != CELL_OK)
            return;
        n = vm_read32(count);
    }
    while (n < bytes / 312 && cursor.index < cursor.entries->size()) {
        const auto &entry = cursor.entries->at(cursor.index++);
        const auto pos = out + 312 * n++;
        memset(vm_base + pos, 0, 312);
        write_stat(pos, entry.file ? CELL_FS_S_IFREG | 0444 : CELL_FS_S_IFDIR | 0555,
                   entry.file ? entry.file->size : 0);
        vm_base[pos + 52] = entry.file ? CELL_FS_TYPE_REG : CELL_FS_TYPE_DIR;
        vm_base[pos + 53] = (uint8_t)entry.name.size();
        memcpy(vm_base + pos + 54, entry.name.data(), entry.name.size());
    }
    vm_write32(count, n);
    ctx->gpr[3] = CELL_OK;
}
std::map<std::string, Pack> overlays;
const Pack *lookup(ppu_context *ctx) {
    const auto path = guestPath(ctx);
    std::lock_guard lock(cursorMutex);
    if (!overlays.empty()) {
        auto asset = overlays.find(buzz_mods::archiveKey(path));
        if (asset != overlays.end())
            return &asset->second;
    }
    if (root.empty() || !path.starts_with(root))
        return nullptr;
    auto it = packs.find(path.substr(root.size()));
    if (it == packs.end())
        return nullptr;
    std::error_code ec;
    return fs::exists(path.substr(1), ec) || ec ? nullptr : &it->second;
}
void statPack(ppu_context *ctx) {
    const auto *pack = lookup(ctx);
    if (!pack)
        return cellFsStat(ctx);
    if (ctx->gpr[4])
        write_stat((uint32_t)ctx->gpr[4], CELL_FS_S_IFREG | 0444, pack->size);
    ctx->gpr[3] = CELL_OK;
}
void openPackOrFallback(ppu_context *ctx, void (*fallback)(ppu_context *)) {
    const auto *pack = lookup(ctx);
    if (!pack)
        return fallback(ctx);
    if (ctx->gpr[4] & (3 | CELL_FS_O_CREAT | CELL_FS_O_APPEND | CELL_FS_O_TRUNC)) {
        ctx->gpr[3] = (uint64_t)(int64_t)CELL_FS_EINVAL;
        return;
    }
#ifdef _WIN32
    FILE *f = nullptr;
    HANDLE handle = CreateFileW(pack->source.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE,
                                nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle != INVALID_HANDLE_VALUE) {
        const int stream = _open_osfhandle(reinterpret_cast<intptr_t>(handle), _O_BINARY | _O_RDONLY);
        if (stream == -1)
            CloseHandle(handle);
        else if (!(f = _fdopen(stream, "rb")))
            _close(stream);
    }
#else
    FILE *f = fopen(pack->source.c_str(), "rb");
#endif
    if (!f) {
        ctx->gpr[3] = (uint64_t)(int64_t)CELL_FS_ENOENT;
        return;
    }
    int fd = fd_alloc_file(f);
    if (fd < 0) {
        fclose(f);
        ctx->gpr[3] = (uint64_t)(int64_t)CELL_FS_EMFILE;
        return;
    }
    g_fd_usm[fd] = 0;
    if (ctx->gpr[5])
        vm_write32((uint32_t)ctx->gpr[5], fd);
    fprintf(stderr, "[packs] Open %s\n", pack->name.c_str());
    ctx->gpr[3] = CELL_OK;
}
void openPack(ppu_context *ctx) { openPackOrFallback(ctx, cellFsOpen); }
void openUpdate(ppu_context *ctx) {
    if (!buzz_mods::updateArchive(buzz_mods::archiveKey(guestPath(ctx))))
        return cellFsSdataOpen(ctx);
    openPackOrFallback(ctx, cellFsSdataOpen);
}
} // namespace

// Desktop POSIX builds bypass static destructors via _Exit.
extern "C" void buzz_cleanup_question_packs() {
    std::lock_guard lock(cursorMutex);
    copies.clear();
    mergedAssets.clear();
}

extern "C" void buzz_register_question_packs() {
    try {
        const fs::path dir = "../QuestionPacks";
        buzz_mods::load();
        const auto resolve = [](const std::string &name, const buzz_mods::Sources &paths) {
            auto copy = std::make_unique<WorkingCopy>(name);
            const auto base = buzz_mods::updateArchive(name)
                ? buzz_mods::updatePath(name.substr(0, 9)) / (name.substr(10) + ".dec")
                : fs::u8path(ppu_vfs_root) / "PS3_GAME/USRDIR/GAME" / name;
            std::vector<buzz_mods::Patch> patches;
            for (const auto &id : buzz_mods::order)
                for (const auto &patch : buzz_mods::catalog.at(id).patches)
                    if (patch.archive == name) patches.push_back(patch);
            std::set<fs::path> sparse;
            for (const auto &id : buzz_mods::order) {
                const auto &set = buzz_mods::catalog.at(id).resources;
                if (set.files.count(name)) sparse.insert(set.dir / name);
            }
            const bool newBank = name.starts_with("CHRSND") && !fs::exists(base);
            if (newBank && paths.size()==1 && patches.empty() && sparse.count(paths.front()))
                return paths.front();
            buzz_mods::merge::combine<Archive>(newBank ? fs::path{} : base, paths, copy->path, patches, sparse);
            const auto result = copy->path;
            mergedAssets.push_back(std::move(copy));
            fprintf(stderr, "[mods] Merged %zu sources for %s\n", paths.size(), name.c_str());
            return result;
        };
        for (const auto &[name, source] : buzz_mods::overlays(resolve))
            overlays.emplace(name, Pack{source, "", name, fs::file_size(source), 0, ""});
        const auto game = buzz_mods::gameTarget(".");
        const std::string updatedScripts = game.edition ? std::string(game.edition->title) + "_GLOBALSCRIPTS.SDAT" : "";
        for (const auto &name : {updatedScripts, std::string("GLOBALSCRIPTS.PAK")}) {
            auto it=overlays.find(name);
            if (it==overlays.end()) continue;
            Archive scripts(it->second.source);
            if (unzLocateFile(scripts.zip,"Global/SCRIPTS/characterlist.clu",2)!=UNZ_OK ||
                unzOpenCurrentFile(scripts.zip)!=UNZ_OK) continue;
            unsigned char code[8192];
            int n=unzReadCurrentFile(scripts.zip,code,sizeof code);
            if (unzCloseCurrentFile(scripts.zip)==UNZ_OK && n>0 && profiles.cast.parse(code,n))
                break;
        }
        // The game enumerates voice banks before it ever opens a character.
        // Expose added archives once, leaving existing disc entries in place.
        for (const auto &[name, pack] : overlays) {
            if (!name.starts_with("CHRSND")) continue;
            std::error_code ec;
            if (fs::exists(fs::u8path(ppu_vfs_root) / "PS3_GAME/USRDIR/GAME" / name, ec) || ec)
                continue;
            for (const auto *path : {"/dev_bdvd/PS3_GAME/USRDIR/GAME", "/app_home/USRDIR/GAME",
                                     "/app_home/GAME", "/GAME", "GAME"})
                directories[path].push_back({name, &pack});
        }
        if (fs::is_directory(fs::symlink_status(dir)))
            discover(dir);
    } catch (const std::exception &e) {
        fprintf(stderr, "[packs] Cannot scan QuestionPacks: %s\n", e.what());
    }
    if (loose.empty() && overlays.empty())
        return;
    // Register before cellFs. Ordinary paths still go to the shared handlers.
    ps3_hle_register_ctx(ps3_compute_nid("cellFsOpendir"), "cellFsOpendir", openDirectory);
    ps3_hle_register_ctx(ps3_compute_nid("cellFsReaddir"), "cellFsReaddir", readDirectory);
    ps3_hle_register_ctx(ps3_compute_nid("cellFsGetDirectoryEntries"), "cellFsGetDirectoryEntries",
                         readEntries);
    ps3_hle_register_ctx(ps3_compute_nid("cellFsSdataOpen"), "cellFsSdataOpen", openUpdate);
    ps3_hle_register_ctx(ps3_compute_nid("cellFsOpen"), "cellFsOpen", openPack);
    ps3_hle_register_ctx(ps3_compute_nid("cellFsStat"), "cellFsStat", statPack);
}
#else
extern "C" void buzz_register_question_packs() {}
extern "C" void buzz_cleanup_question_packs() {}
#endif
