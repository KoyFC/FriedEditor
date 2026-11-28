#include "fried/editor/view_cube.h"

#include <doctest/doctest.h>

#include <cmath>

using namespace fried::editor;

namespace
{
    Viewport3D camera(double yaw, double pitch)
    {
        Viewport3D view;
        view.setFrameSize(640, 360);
        view.set(1, 2, 3, 10, yaw, pitch);
        return view;
    }
}

TEST_CASE("the cube shows only the faces that look at the camera")
{
    auto faces = ViewCube::faces(camera(0, 0));
    REQUIRE(faces.size() == 1);
    CHECK(faces[0].m_face == ViewFace::Front);

    CHECK(ViewCube::faces(camera(30, 25)).size() == 3);
}

TEST_CASE("clicking a face snaps the camera to look at the target from that side")
{
    struct Case
    {
        ViewFace m_face;
        double m_x, m_y, m_z;
    };
    const Case cases[] = {{ViewFace::Front, 0, 0, -1}, {ViewFace::Back, 0, 0, 1},  {ViewFace::Right, 1, 0, 0},
                          {ViewFace::Left, -1, 0, 0},  {ViewFace::Top, 0, 1, 0},   {ViewFace::Bottom, 0, -1, 0}};
    for (const Case &c : cases)
    {
        Viewport3D view = camera(40, 30);
        ViewCube::snap(view, c.m_face);
        CHECK(view.targetX() == doctest::Approx(1));
        CHECK(view.distance() == doctest::Approx(10));
        CHECK(std::abs(view.x() - (1 + c.m_x * 10)) < 0.3);
        CHECK(std::abs(view.y() - (2 + c.m_y * 10)) < 0.3);
        CHECK(std::abs(view.z() - (3 + c.m_z * 10)) < 0.3);
    }
}

TEST_CASE("a click on the middle of a drawn face finds that face")
{
    Viewport3D view = camera(30, 25);
    auto faces = ViewCube::faces(view);
    for (const ViewCubeFace &face : faces)
    {
        double x = 0, y = 0;
        for (const auto &corner : face.m_corners)
        {
            x += corner.first / 4;
            y += corner.second / 4;
        }
        auto found = ViewCube::hit(faces, x, y);
        REQUIRE(found.has_value());
        CHECK(*found == face.m_face);
    }
    CHECK_FALSE(ViewCube::hit(faces, 5, 340).has_value());
}
