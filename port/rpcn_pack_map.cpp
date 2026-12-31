// Normalize a Studio archive in a private scratch directory for comparison.
// Reuse the game's relocation codec, including IDs inside sound/film resources.
#include "question_pack_relocate.h"
#include <filesystem>
#ifdef _WIN32
#include "iowin32.h"
int wmain(int argc, wchar_t** argv) {
#else
int main(int argc, char** argv) {
#endif
    namespace fs = std::filesystem;
    if (argc != 6 || fs::exists(argv[2])) return 2;
    try {
        const auto lang = fs::path(argv[3]).string();
        auto from = std::stoul(argv[4]), to = std::stoul(argv[5]);
        relocation::require(from>100 && from<=9999 && to>100 && to<=9999 && lang.size()==3);
#ifdef _WIN32
        zlib_filefunc64_def io{};
        fill_win32_filefunc64W(&io);
        auto zip=unzOpen2_64(argv[1],&io);
#else
        auto zip=unzOpen64(argv[1]);
#endif
        relocation::require(zip!=nullptr);
        const auto name=lang+"/SCRIPTS/GENERATED/questioncategories.clu";
        unz_file_info64 info{};
        relocation::require(unzLocateFile(zip,name.c_str(),1)==UNZ_OK &&
            unzGetCurrentFileInfo64(zip,&info,nullptr,0,nullptr,0,nullptr,0)==UNZ_OK &&
            info.uncompressed_size<=16*1024*1024);
        relocation::Mapping mapping{unsigned(from),unsigned(to),{},{}};
        unsigned next=500;
        for(auto id:relocation::Chunk(relocation::metadata(zip,unsigned(info.uncompressed_size))).categories(from))
            mapping.cats.emplace(id,next++);
        relocation::copyArchive(zip,mapping,argv[2]);
        unzClose(zip);
        return 0;
    } catch (...) { return 1; }
}
