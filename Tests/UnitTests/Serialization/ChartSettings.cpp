#include "catch.hpp"
#include <Serialization/ChartSettings.h>
#include <Serialization/ProjectDesign.h>
#include <Serialization/ExtendedWidgets.h>
#include <Serialization/Project.h>

using json = nlohmann::json;
using namespace Serialization;

TEST_CASE("Chart names preserve source and destination LVGL semantics", "[chart][targets]")
{
    for (const auto* source : {"8.3.11", "9.1", "9.2", "9.3.0", "9.5.0", "9.6.0"}) {
        const bool modern = ChartSettings::ModernEnums(source);
        for (const auto* name : {"none", "line", "bar", "scatter"}) {
            json document = {{"lvglVersion", source}, {"obj", json::array({
                {{"base", json::object()}, {"chart", {{"type", ChartSettings::Value(name, modern)}}}}
            })}};
            ChartSettings::NormalizeDocument(document);
            REQUIRE(document["obj"][0]["chart"]["chartType"] == name);
            for (const auto* target : {"8.3", "9.1", "9.2", "9.3", "9.5", "9.6"}) {
                auto prepared = document;
                ChartSettings::Target(prepared, target);
                CHECK(prepared["obj"][0]["chart"]["type"] == ChartSettings::Value(name, ChartSettings::ModernEnums(target)));
                CHECK(prepared["obj"][0]["chart"]["chartType"] == name);
            }
        }
    }
    for (const auto* name : {"curve", "stacked"}) {
        CHECK_NOTHROW(ChartSettings::Value(name, true));
        CHECK_THROWS_WITH(ChartSettings::Value(name, false), "Curve and Stacked charts require LVGL 9.5 or later");
    }
    CHECK_THROWS(ChartSettings::Type({{"chartType", "unknown"}}));
    CHECK_THROWS(ChartSettings::Name(42, true));
}

TEST_CASE("Legacy chart source enums materialize correctly on the current LVGL", "[chart][serialization]")
{
    for (const auto* source : {"8.3.11", "9.3.0"}) for (int type : {2, 3}) {
        json document = {{"formatVersion", 2}, {"lvglVersion", source}, {"canvas", {{"width", 320}, {"height", 240}}},
            {"obj", json::array({{{"oid", 0}, {"par", -1}, {"base", json::object()},
                {"chart", {{"type", type}, {"pointCount", 3}}}}})}};
        auto loaded = Project::FromJSON(document);
        REQUIRE(loaded.objects.size() == 1);
        CHECK(lv_chart_get_type(loaded.objects[0]) == (type == 2 ? LV_CHART_TYPE_BAR : LV_CHART_TYPE_SCATTER));
        const auto record = ExtendedWidgets::ToJSON(loaded.objects[0]);
        CHECK(record["chart"]["chartType"] == (type == 2 ? "bar" : "scatter"));
        for (auto* object : loaded.objects) lv_obj_delete(object);
    }
    json multi = {{"lvglVersion", "9.3.0"}, {"screens", json::array({
        {{"obj", json::array({{{"base", json::object()}, {"chart", {{"type", 2}}}}})}}
    })}};
    ChartSettings::NormalizeDocument(multi);
    CHECK(multi["screens"][0]["obj"][0]["chart"]["chartType"] == "bar");
}
