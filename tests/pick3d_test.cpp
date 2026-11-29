#include "doctest/doctest.h"

#include "fried/editor/pick3d.h"

#include <cmath>

using namespace fried::editor;

namespace
{
    Viewport3D lookingDown()
    {
        Viewport3D view;
        view.setFrameSize(200, 100);
        view.set(0, 0, 0, 10, 0, 30);
        return view;
    }

    ObjectBounds3D boxAt(const char *id, double x, double y, double z, std::array<double, 6> box)
    {
        ObjectBounds3D object;
        object.m_id = id;
        object.m_worldX = x;
        object.m_worldY = y;
        object.m_worldZ = z;
        object.m_hasBox = true;
        object.m_box = box;
        return object;
    }

    bool always(const std::string &) { return true; }

    std::pair<double, double> frameOf(const Viewport3D &view, double x, double y, double z)
    {
        auto point = view.project(x, y, z);
        REQUIRE(point.has_value());
        return *point;
    }
}

TEST_CASE("a box over a big floor is picked where it is, and the floor everywhere else")
{
    Viewport3D view = lookingDown();
    ObjectBounds3D floor = boxAt("floor", 0, 0, -3, {-50, 0, -50, 50, 0, 50});
    ObjectBounds3D crate = boxAt("crate", 0, 0.5, 0, {-0.5, -0.5, -0.5, 0.5, 0.5, 0.5});
    std::vector<ObjectBounds3D> objects = {floor, crate};

    auto onCrate = frameOf(view, 0, 1, 0);
    CHECK(pick3D(view, objects, onCrate.first, onCrate.second, always) == "crate");

    auto onFloor = frameOf(view, 6, 0, 0);
    CHECK(pick3D(view, objects, onFloor.first, onFloor.second, always) == "floor");

    objects = {crate, floor};
    CHECK(pick3D(view, objects, onCrate.first, onCrate.second, always) == "crate");
}

TEST_CASE("of two boxes on the same ray the nearer is picked")
{
    Viewport3D view = lookingDown();
    std::vector<ObjectBounds3D> objects = {boxAt("low", 0, 0.5, 0, {-0.5, -0.5, -0.5, 0.5, 0.5, 0.5}), boxAt("high", 0, 2.5, 0, {-0.5, -0.5, -0.5, 0.5, 0.5, 0.5})};
    auto centre = frameOf(view, 0, 2.5, 0);
    CHECK(pick3D(view, objects, centre.first, centre.second, always) == "high");
}

TEST_CASE("a box that is turned is hit by its own shape and not by the box around it")
{
    Viewport3D view = lookingDown();
    ObjectBounds3D turned = boxAt("turned", 0, 0, 0, {-1, -1, -1, 1, 1, 1});
    double quarter = std::sqrt(0.5);
    turned.m_turn = {quarter, 0, quarter, 0, 1, 0, -quarter, 0, quarter};
    std::vector<ObjectBounds3D> objects = {turned};

    auto tip = frameOf(view, 1.35, 1, 0);
    CHECK(pick3D(view, objects, tip.first, tip.second, always) == "turned");

    auto corner = frameOf(view, 0.95, 1, 0.95);
    CHECK_FALSE(pick3D(view, objects, corner.first, corner.second, always).has_value());
}

TEST_CASE("an object without a mesh is its marker, and is picked when it is nearer than the floor")
{
    Viewport3D view = lookingDown();
    ObjectBounds3D floor = boxAt("floor", 0, 0, 0, {-50, 0, -50, 50, 0, 50});
    ObjectBounds3D light;
    light.m_id = "light";
    light.m_worldY = 2;
    auto marker = frameOf(view, 0, 2, 0);
    light.m_x = marker.first - 8;
    light.m_y = marker.second - 8;
    light.m_width = 16;
    light.m_height = 16;
    std::vector<ObjectBounds3D> objects = {floor, light};

    CHECK(pick3D(view, objects, marker.first, marker.second, always) == "light");
    CHECK(pick3D(view, objects, marker.first + 40, marker.second, always) == "floor");
}

TEST_CASE("a locked object is passed over and the one behind it is picked")
{
    Viewport3D view = lookingDown();
    std::vector<ObjectBounds3D> objects = {boxAt("floor", 0, 0, 0, {-50, 0, -50, 50, 0, 50}), boxAt("crate", 0, 0.5, 0, {-0.5, -0.5, -0.5, 0.5, 0.5, 0.5})};
    auto onCrate = frameOf(view, 0, 1, 0);
    CHECK(pick3D(view, objects, onCrate.first, onCrate.second, [](const std::string &id) { return id != "crate"; }) == "floor");
}

TEST_CASE("from inside a box the ray leaves through its far side")
{
    ObjectBounds3D room = boxAt("room", 0, 0, 0, {-5, -5, -5, 5, 5, 5});
    const double origin[3] = {0, 0, 0};
    const double direction[3] = {0, 0, 1};
    auto distance = rayHitsBox(origin, direction, room);
    REQUIRE(distance.has_value());
    CHECK(*distance == doctest::Approx(5));
}
