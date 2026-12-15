// satdump::image::load_img on the fuzz input: the in-memory overload (PNG/JPEG/J2K/QOI sniffing)
// and the file overload (adds PBM/TIFF) on the same bytes.
#include "image/image.h"
#include "image/io.h"
#include "logger.h"
#include "satdump_fuzz_env.h"
#include <cstdint>
#include <exception>
#include <vector>

extern "C" int LLVMFuzzerInitialize(int *, char ***)
{
    initLogger(); // the loaders log through the global logger
    logger->set_level(slog::LOG_OFF);
    return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    if (size > 0x7fffffff) // load_img takes an int size
        return -1;
    // load_img(buffer, size) reads the 4-byte format signature buffer[0..3] before it looks at size
    // (src-core/image/io.cpp): its contract is a whole encoded image, so shorter inputs only go
    // through the file overload below, which reads the signature with an ifstream.
    if (size >= 4)
    {
        std::vector<uint8_t> buf(data, data + size);
        try
        {
            satdump::image::Image img;
            satdump::image::load_img(img, buf.data(), (int)buf.size());
        }
        catch (std::exception &)
        {
        }
    }
    static std::string path = satdump_fuzz_scratch() + "/input.img";
    satdump_fuzz_write(path, data, size);
    try
    {
        satdump::image::Image img;
        satdump::image::load_img(img, path);
    }
    catch (std::exception &)
    {
    }
    return 0;
}
