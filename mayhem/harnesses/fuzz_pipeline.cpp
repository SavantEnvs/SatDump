// Runs one SatDump pipeline on the fuzz input, the way `satdump pipeline <id> <level> <in> <out>`
// does (src-core/core/cli/pipeline.cpp: getPipelineFromID(id).run(input, output, params, level)).
// FUZZ_PIPELINE / FUZZ_LEVEL are set per target in mayhem/build.sh.
//
// State kept across inputs, on purpose: the loaded plugins, the pipeline list and the config db,
// all read-only after initSatDump() (no TLE/IERS downloads: tle_do_update_on_init is off and the
// task scheduler is stopped). Each input gets a fresh output directory, removed afterwards.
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
