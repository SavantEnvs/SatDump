// Runs one SatDump pipeline on the fuzz input, the way `satdump pipeline <id> <level> <in> <out>`
// does (src-core/core/cli/pipeline.cpp: getPipelineFromID(id).run(input, output, params, level)).
// FUZZ_PIPELINE / FUZZ_LEVEL are set per target in mayhem/build.sh.
//
// State kept across inputs, on purpose: the loaded plugins, the pipeline list and the config db,
// all read-only after initSatDump() (no TLE/IERS downloads: tle_do_update_on_init is off and the
// task scheduler is stopped). Each input gets a fresh output directory, removed afterwards.
#include "core/config.h"
#include "core/plugin.h"
#include "init.h"
#include "logger.h"
#include "pipeline/pipeline.h"
#include "satdump_vars.h"
#include "utils/task_scheduler.h"
#include "satdump_fuzz_env.h"
#include <cstdint>
#include <exception>
#include <filesystem>

#ifndef FUZZ_PIPELINE
#error FUZZ_PIPELINE must be defined
#endif

static satdump::pipeline::Pipeline *g_pipeline;
static std::string g_input, g_output;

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
    // initSatDump starts a background task scheduler (periodic IERS/TLE downloads). Replace it with
    // a fresh one whose thread is never started, so no download thread races the pipeline, while
    // modules that register/unregister tasks per run (goes_lrit_data_decoder's DCP updater) still
    // find a scheduler.
    satdump::taskScheduler = std::make_shared<satdump::TaskScheduler>();

    // gk2a_lrit_data_decoder (module_gk2a_lrit_data_decoder.cpp process()) downloads the COMS key
    // zip from web.archive.org on every run unless user_path/gk2a_keys.bin exists; offline that
    // blocks ~6 s per input in connect(). Give it a small key table in the module's own format
    // (u16 BE count, then u16 BE index + 8-byte key), so the key-loading and decryption paths run.
    if (std::string(FUZZ_PIPELINE) == "gk2a_lrit")
    {
        static const uint8_t keys[] = {0x00, 0x04,
                                       0x00, 0x01, 0x01, 0x23, 0x45, 0x67, 0x89, 0xab, 0xcd, 0xef,
                                       0x00, 0x02, 0xfe, 0xdc, 0xba, 0x98, 0x76, 0x54, 0x32, 0x10,
                                       0x00, 0x03, 0x13, 0x57, 0x9b, 0xdf, 0x02, 0x46, 0x8a, 0xce,
                                       0x00, 0x04, 0x0f, 0x1e, 0x2d, 0x3c, 0x4b, 0x5a, 0x69, 0x78};
        std::filesystem::create_directories(satdump::user_path);
        satdump_fuzz_write(satdump::user_path + "/gk2a_keys.bin", keys, sizeof(keys));
    }

#ifdef FUZZ_NO_AUTOPROCESS
    // Skip the products-processing stage that Pipeline::run starts after the last step when
    // dataset.json exists (src-core/pipeline/pipeline_run.cpp, satdump_cfg.shouldAutoprocessProducts()),
    // the same as a user turning off "auto_process_products" in the SatDump settings. For the
    // pipelines built with it (mayhem/build.sh) that stage is a thin-plate-spline georeference fit
    // (ProductsProcessorModule -> VizGeorefSpline2D::solve) costing seconds per input, which starved
    // the instrument readers it follows. Those readers (and the product files they write) still run.
    satdump::satdump_cfg.main_cfg["satdump_general"]["auto_process_products"]["value"] = false;
#endif

    g_pipeline = new satdump::pipeline::Pipeline(satdump::pipeline::getPipelineFromID(FUZZ_PIPELINE));
    g_input = scratch + "/input.bin";
    g_output = scratch + "/out";
    return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    satdump_fuzz_write(g_input, data, size);
    std::error_code ec;
    std::filesystem::remove_all(g_output, ec);
    std::filesystem::create_directories(g_output);
    try
    {
        nlohmann::json params;
        g_pipeline->run(g_input, g_output, params, FUZZ_LEVEL);
    }
    catch (std::exception &)
    {
        // The CLI reports these as "Error running command"; not a defect.
    }
    std::filesystem::remove_all(g_output, ec);
    return 0;
}
