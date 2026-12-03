#include "catch.hpp"
#include <Serialization/ImageFitSettings.h>
#include <Serialization/Project.h>

using json = nlohmann::json;
using namespace Serialization;

TEST_CASE("Image fit names preserve legacy Cover and target enum values", "[image][targets]")
{
    for (const auto* source : {"9.3.0", "9.5.0", "9.6.0"}) {
        const int cover = ImageFitSettings::Value("cover", source);
        json project = {{"lvglVersion", source}, {"obj", json::array({
            {{"base", json::object()}, {"img", {{"innerAlign", cover}}}}
        })}};
        ImageFitSettings::NormalizeDocument(project);
        CHECK(project["obj"][0]["img"]["imageFit"] == "cover");
        for (const auto* target : {"9.3", "9.5", "9.6", "8.3"}) {
            auto result = project; ImageFitSettings::Target(result, target);
            CHECK(result["obj"][0]["img"]["innerAlign"] == ImageFitSettings::Value("cover", target));
        }
    }
    for (const auto* target : {"9.1", "9.2"}) {
        CHECK_THROWS(ImageFitSettings::Value("contain", target));
        CHECK_THROWS(ImageFitSettings::Value("cover", target));
    }
    CHECK_THROWS(ImageFitSettings::Value("contain_downscale", "9.5"));
    CHECK_THROWS(ImageFitSettings::Value("contain_downscale", "9.3"));
    CHECK(ImageFitSettings::Value("contain_downscale", "8.3") == 14);
    CHECK_THROWS(ImageFitSettings::Value("stretch", "8.3"));
    json blend = {{"img", {{"blendMode", 4}}}};
    CHECK_THROWS(ImageFitSettings::Target(blend, "9.2"));
    CHECK_THROWS(ImageFitSettings::Target(blend, "8.3"));
}

TEST_CASE("Legacy image Cover reloads as Cover on native LVGL9.6", "[image][serialization]")
{
    for (const auto* source : {"9.3.0", "9.5.0"}) {
        json project = {{"formatVersion", 2}, {"lvglVersion", source}, {"canvas", {{"width", 320}, {"height", 240}}},
            {"obj", json::array({{{"oid", 0}, {"par", -1}, {"base", json::object()},
                {"img", {{"srcType", 2}, {"sym", LV_SYMBOL_IMAGE}, {"innerAlign", 14}}}}})}};
        auto loaded = Project::FromJSON(project);
        REQUIRE(loaded.objects.size() == 1);
        CHECK(lv_image_get_inner_align(loaded.objects[0]) == LV_IMAGE_ALIGN_COVER);
        for (auto* object : loaded.objects) lv_obj_delete(object);
    }
}
