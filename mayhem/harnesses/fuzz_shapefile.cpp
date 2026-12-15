// The two parsers SatDump's ShapefileHandler runs on a vector file the user opens
// (src-core/handlers/vector/shapefile_handler.cpp): shapefile::Shapefile(std::istream&) on the .shp,
// and dbf_file::readDbfFile(path) on the matching .dbf. The handler itself also needs the GUI
// config db, so the harness calls the two parsers it calls. FUZZ_DBF selects the .dbf parser.
#include "common/map/shapefile.h"
#include "handlers/vector/dbf_file/dbf_file.h"
#include "logger.h"
#include "satdump_fuzz_env.h"
#include <cstdint>
#include <exception>
#include <fstream>

extern "C" int LLVMFuzzerInitialize(int *, char ***)
{
    initLogger(); // the loaders log through the global logger
    logger->set_level(slog::LOG_OFF);
    return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
#ifdef FUZZ_DBF
    static std::string path = satdump_fuzz_scratch() + "/input.dbf";
    satdump_fuzz_write(path, data, size);
    try
    {
        nlohmann::json j = dbf_file::readDbfFile(path);
        (void)j.dump();
    }
    catch (std::exception &)
    {
    }
#else
    static std::string path = satdump_fuzz_scratch() + "/input.shp";
    satdump_fuzz_write(path, data, size);
    try
    {
        std::ifstream f(path, std::ios::binary);
        shapefile::Shapefile shp(f);
    }
    catch (std::exception &)
    {
    }
#endif
    return 0;
}
