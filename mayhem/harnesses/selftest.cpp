// Known-answer checks against SatDump's file loaders, on data files upstream ships in resources/.
// Prints one "PASS <name>" / "FAIL <name>: <why>" line per check; mayhem/test.sh counts them.
#include "common/map/shapefile.h"
#include "handlers/vector/dbf_file/dbf_file.h"
#include "image/image.h"
#include "image/io.h"
#include "logger.h"
#include <cstdio>
#include <exception>
#include <fstream>
#include <functional>
#include <string>

static int failures = 0;

static void check(const char *name, std::function<std::string()> fn)
{
    std::string why;
    try
    {
        why = fn();
    }
    catch (std::exception &e)
    {
        why = std::string("exception: ") + e.what();
    }
    if (why.empty())
        printf("PASS %s\n", name);
    else
    {
        printf("FAIL %s: %s\n", name, why.c_str());
        failures++;
    }
}

int main(int argc, char **argv)
{
    initLogger();
    std::string res = argc > 1 ? argv[1] : "resources";

    check("png_load_dimensions", [&]() -> std::string {
        satdump::image::Image img;
        satdump::image::load_img(img, res + "/lut/WXtoImg-HVC-1.png");
        if (img.width() != 256 || img.height() != 256 || img.channels() != 3)
            return "got " + std::to_string(img.width()) + "x" + std::to_string(img.height()) + "x" + std::to_string(img.channels());
        return "";
    });

    check("png_save_load_roundtrip", [&]() -> std::string {
        satdump::image::Image img(8, 7, 5, 1);
        for (size_t i = 0; i < 35; i++)
            img.set(i, (i * 37) & 0xff);
        std::string p = std::string(getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp") + "/satdump_selftest.png";
        satdump::image::save_img(img, p);
        satdump::image::Image back;
        satdump::image::load_img(back, p);
        if (back.width() != 7 || back.height() != 5)
            return "bad dimensions after roundtrip";
        for (size_t i = 0; i < 35; i++)
            if (back.get(i) != (int)((i * 37) & 0xff))
                return "pixel " + std::to_string(i) + " = " + std::to_string(back.get(i));
        return "";
    });

    check("shapefile_coastline_polylines", [&]() -> std::string {
        std::ifstream f(res + "/maps/ne_10m_coastline.shp", std::ios::binary);
        shapefile::Shapefile shp(f);
        if (shp.polyline_records.size() != 4133)
            return "got " + std::to_string(shp.polyline_records.size()) + " polylines";
        return "";
    });

    check("shapefile_places_points", [&]() -> std::string {
        std::ifstream f(res + "/maps/ne_10m_populated_places_simple.shp", std::ios::binary);
        shapefile::Shapefile shp(f);
        if (shp.point_records.size() != 7342)
            return "got " + std::to_string(shp.point_records.size()) + " points";
        return "";
    });

    check("dbf_places_records", [&]() -> std::string {
        nlohmann::json j = dbf_file::readDbfFile(res + "/maps/ne_10m_populated_places_simple.dbf");
        if (j.size() != 7342)
            return "got " + std::to_string(j.size()) + " records";
        if (j[0]["name"] != "Colonia del Sacramento" || j[0]["adm0name"] != "Uruguay")
            return "record 0 = " + j[0].dump();
        return "";
    });

    return failures ? 1 : 0;
}
