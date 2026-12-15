// Loads a SatDump product file the way the GUI's product viewer and `satdump` processing do
// (src-core/products/product.cpp: satdump::products::loadProduct(path)): the CBOR in product.cbor is
// decoded, then the registered loader for its "type" (image, punctiform, plugin types) reads the
// fields it needs, including the image files it names relative to the product directory.
//
// State kept across inputs, on purpose: the loaded plugins and the product-loader registry, both
// read-only after initSatDump(). Each input is written to the same scratch product.cbor, the only
// file in that directory, so a product can only refer to its own file or to files outside scratch.
#include "core/plugin.h"
#include "init.h"
#include "logger.h"
#include "products/product.h"
#include "satdump_vars.h"
#include "utils/task_scheduler.h"
#include "satdump_fuzz_env.h"
#include <cstdint>
#include <exception>
#include <filesystem>

static std::string g_dir, g_file;

extern "C" int LLVMFuzzerInitialize(int *, char ***)
{
    std::string scratch = satdump_fuzz_scratch();
    setenv("HOME", scratch.c_str(), 1);
    satdump::RESPATH = SATDUMP_FUZZ_SRC "/";
    satdump::LIBPATH = SATDUMP_FUZZ_SRC FUZZ_LIBDIR;
    satdump::tle_do_update_on_init = false;

    initLogger();
    logger->set_level(slog::LOG_OFF);
    satdump::initSatDump();
    completeLoggerInit();
    logger->set_level(slog::LOG_OFF);
    satdump::taskScheduler = std::make_shared<satdump::TaskScheduler>(); // stopped: no downloads

    g_dir = scratch + "/product";
    std::filesystem::create_directories(g_dir);
    g_file = g_dir + "/product.cbor";
    return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    satdump_fuzz_write(g_file, data, size);
    try
    {
        std::shared_ptr<satdump::products::Product> p = satdump::products::loadProduct(g_dir);
    }
    catch (std::exception &)
    {
        // Bad CBOR / missing fields: the viewer reports these as load errors; not a defect.
    }
    return 0;
}
