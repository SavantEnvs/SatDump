// `satdump prodisc <file>` (plugins/firstparty_support/cli/discover.cpp) on a single file: wraps it
// in a FolderFileIteratorItem and calls firstparty::parseFirstPartyInfo, which runs every registered
// first-party product detector (the plugins' testFile functions) over the file's name and payload.
//
// Built in the xRIT tree (mayhem/build/xrit, see mayhem/build.sh), whose plugins include firstparty_support.
// State kept across inputs, on purpose: the loaded plugins and the detector registry, read-only after
// initSatDump(). Each input is written to the same scratch file.
#include "core/plugin.h"
#include "init.h"
#include "logger.h"
#include "product_info.h"
#include "satdump_vars.h"
#include "utils/task_scheduler.h"
#include "utils/file/folder_file_iterators.h"
#include "satdump_fuzz_env.h"
#include <cstdint>
#include <exception>

static std::string g_input;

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

    g_input = scratch + "/input.bin";
    return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    satdump_fuzz_write(g_input, data, size);
    try
    {
        std::shared_ptr<satdump::utils::FilesIteratorItem> f = std::make_shared<satdump::utils::FolderFileIteratorItem>(g_input);
        satdump::firstparty::FirstPartyProductInfo info = satdump::firstparty::parseFirstPartyInfo(f);
        (void)info;
    }
    catch (std::exception &)
    {
    }
    return 0;
}
