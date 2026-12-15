// Shared setup for the SatDump harnesses: a private scratch dir under $TMPDIR (also used as $HOME,
// since initSatDump keeps its sqlite db in $HOME/.config/satdump), and the in-image resource and
// plugin locations (the fuzzing cwd has neither `resources/` nor `plugins/`).
#pragma once
// Build tree whose plugins/ initSatDump() loads (mayhem/build.sh: build/ or the xRIT tree mayhem/build/xrit/).
#ifndef FUZZ_LIBDIR
#define FUZZ_LIBDIR "/build/"
#endif
#include <cstdlib>
#include <cstdio>
#include <fstream>
#include <string>

static std::string satdump_fuzz_scratch()
{
    static std::string dir;
    if (dir.empty())
    {
        const char *t = getenv("TMPDIR");
        std::string tmpl = std::string(t && *t ? t : "/tmp") + "/satdump-fuzz-XXXXXX";
        char *d = mkdtemp(&tmpl[0]);
        if (!d)
        {
            perror("mkdtemp");
            abort();
        }
        dir = d;
    }
    return dir;
}

static void satdump_fuzz_write(const std::string &path, const uint8_t *data, size_t size)
{
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    f.write((const char *)data, size);
}
