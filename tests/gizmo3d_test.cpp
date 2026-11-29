#include "fried/editor/gizmo3d.h"

#include <doctest/doctest.h>

#include <cmath>

using namespace fried::editor;

namespace
{
    Viewport3D lookingAtTheOrigin(double distance, double yaw = 0, double pitch = 0)
    {
        Viewport3D viewport;
        viewport.setFrameSize(1280, 720);
        viewport.set(0, 0, 0, distance, yaw, pitch);
        return viewport;
    }

    std::pair<double, double> at(const Viewport3D &viewport, const Vec3 &point)
    {
        auto projected = viewport.project(point[0], point[1], point[2]);
        REQUIRE(projected.has_value());
        return *projected;
    }

    Vec3 operator*(const Vec3 &vector, double factor)
    {
        return {vector[0] * factor, vector[1] * factor, vector[2] * factor};
    }
}

TEST_CASE("the angles of a rotation come back from its matrix, and a turn about an axis turns as the engine does")
{
    for (Vec3 angles : {Vec3{0, 0, 0}, Vec3{30, 45, 60}, Vec3{-70, 120, -20}, Vec3{10, -170, 5}})
    {
        Vec3 back = Rotation3D::toAngles(Rotation3D::toMatrix(angles));
        auto again = Rotation3D::toMatrix(back);
        auto first = Rotation3D::toMatrix(angles);
        for (int cell = 0; cell < 9; ++cell)
        {
            CHECK(again[cell] == doctest::Approx(first[cell]).epsilon(1e-9));
        }
    }

    auto aboutY = Rotation3D::about({0, 1, 0}, 90);
    auto engineY = Rotation3D::toMatrix({0, 90, 0});
    auto aboutX = Rotation3D::about({1, 0, 0}, 30);
    auto engineX = Rotation3D::toMatrix({30, 0, 0});
    auto aboutZ = Rotation3D::about({0, 0, 1}, -40);
    auto engineZ = Rotation3D::toMatrix({0, 0, -40});
    for (int cell = 0; cell < 9; ++cell)
    {
        CHECK(aboutY[cell] == doctest::Approx(engineY[cell]).epsilon(1e-9));
        CHECK(aboutX[cell] == doctest::Approx(engineX[cell]).epsilon(1e-9));
        CHECK(aboutZ[cell] == doctest::Approx(engineZ[cell]).epsilon(1e-9));
    }
}

TEST_CASE("a ray through the middle of the frame goes along where the camera looks, and a pixel is as large as the distance makes it")
{
    Viewport3D viewport = lookingAtTheOrigin(10, 90, 0);
    Vec3 origin, direction;
    viewport.ray(640, 360, origin.data(), direction.data());
    CHECK(origin[0] == doctest::Approx(-10));
    CHECK(direction[0] == doctest::Approx(1));
    CHECK(direction[2] == doctest::Approx(0).epsilon(1e-9));

    double near = viewport.unitsPerPixel(-5, 0, 0);
    double far = viewport.unitsPerPixel(5, 0, 0);
    CHECK(far == doctest::Approx(near * 3));
    CHECK(viewport.unitsPerPixel(-20, 0, 0) == 0);
}

TEST_CASE("the gizmo is as long on the frame at any distance and from any side")
{
    Gizmo3DFrame frame;
    for (double distance : {2.0, 10.0, 80.0})
    {
        for (double yaw : {0.0, 40.0, 90.0})
        {
            Viewport3D viewport = lookingAtTheOrigin(distance, yaw, 25);
            auto shapes = Gizmo3D::shapes(viewport, frame, GizmoMode::Move);
            REQUIRE_FALSE(shapes.empty());
            double longest = 0;
            for (const Gizmo3DShape &shape : shapes)
            {
                if (shape.m_handle.m_kind == Handle3D::Kind::MoveAxis)
                {
                    REQUIRE_FALSE(shape.m_segments.empty());
                    const auto &segment = shape.m_segments[0];
                    longest = std::max(longest, std::hypot(segment.m_toX - segment.m_fromX, segment.m_toY - segment.m_fromY));
                }
            }
            CHECK(longest > Gizmo3D::s_size * 0.55);
            CHECK(longest < Gizmo3D::s_size * 1.2);
        }
    }
}

TEST_CASE("an axis that points at the camera is short but the gizmo stays whole, and one behind the camera makes none")
{
    Gizmo3DFrame frame;
    Viewport3D viewport = lookingAtTheOrigin(10, 0, 0);
    auto shapes = Gizmo3D::shapes(viewport, frame, GizmoMode::Move);
    int axes = 0;
    for (const Gizmo3DShape &shape : shapes)
    {
        axes += shape.m_handle.m_kind == Handle3D::Kind::MoveAxis ? 1 : 0;
    }
    CHECK(axes == 3);

    frame.m_anchor = {0, 0, -30};
    CHECK(Gizmo3D::shapes(viewport, frame, GizmoMode::Move).empty());
}

TEST_CASE("the handles a mode shows are what a click picks")
{
    Gizmo3DFrame frame;
    Viewport3D viewport = lookingAtTheOrigin(10, 30, 20);
    double length = Gizmo3D::s_size * viewport.unitsPerPixel(0, 0, 0);

    auto move = Gizmo3D::shapes(viewport, frame, GizmoMode::Move);
    auto onX = at(viewport, frame.m_parentAxes[0] * (length * 0.6));
    auto hit = Gizmo3D::hit(move, onX.first, onX.second);
    REQUIRE(hit.has_value());
    CHECK(hit->m_kind == Handle3D::Kind::MoveAxis);
    CHECK(hit->m_axis == 0);
    auto center = at(viewport, {0, 0, 0});
    hit = Gizmo3D::hit(move, center.first, center.second);
    REQUIRE(hit.has_value());
    CHECK(hit->m_kind == Handle3D::Kind::MoveView);
    CHECK_FALSE(Gizmo3D::hit(move, 5, 5).has_value());
    CHECK_FALSE(Gizmo3D::draw(move, std::nullopt).empty());

    auto rotate = Gizmo3D::shapes(viewport, frame, GizmoMode::Rotate);
    bool hasRing = false;
    for (const Gizmo3DShape &shape : rotate)
    {
        hasRing = hasRing || shape.m_handle.m_kind == Handle3D::Kind::RotateAxis;
    }
    CHECK(hasRing);

    auto scale = Gizmo3D::shapes(viewport, frame, GizmoMode::Scale);
    auto tip = at(viewport, frame.m_ownAxes[1] * (length * 0.9));
    hit = Gizmo3D::hit(scale, tip.first, tip.second);
    REQUIRE(hit.has_value());
    CHECK(hit->m_kind == Handle3D::Kind::ScaleAxis);
    CHECK(hit->m_axis == 1);
}

TEST_CASE("of two plane squares over the same point the one nearer the camera is picked, in any order")
{
    auto square = [](int axis, double depth) {
        Gizmo3DShape shape;
        shape.m_handle = {Handle3D::Kind::MovePlane, axis};
        shape.m_polygons.push_back({{100, 100}, {200, 100}, {200, 200}, {100, 200}});
        shape.m_depth = depth;
        return shape;
    };
    auto behind = square(0, 5);
    auto front = square(2, -5);
    auto hit = Gizmo3D::hit({behind, front}, 150, 150);
    REQUIRE(hit.has_value());
    CHECK(hit->m_axis == 2);
    hit = Gizmo3D::hit({front, behind}, 150, 150);
    REQUIRE(hit.has_value());
    CHECK(hit->m_axis == 2);
}

TEST_CASE("the plane squares stand on the side of the camera, and a press near the far corner of one never picks another square")
{
    Gizmo3DFrame frame;
    for (double yaw : {30.0, 120.0, 210.0, -60.0})
    {
        for (double pitch : {25.0, -35.0})
        {
            Viewport3D viewport = lookingAtTheOrigin(10, yaw, pitch);
            auto move = Gizmo3D::shapes(viewport, frame, GizmoMode::Move);
            for (const Gizmo3DShape &shape : move)
            {
                if (shape.m_handle.m_kind != Handle3D::Kind::MovePlane)
                {
                    continue;
                }
                CHECK(shape.m_depth <= 1e-9);
                double x = 0, y = 0, left = 1e9, right = -1e9, top = 1e9, bottom = -1e9;
                for (const auto &corner : shape.m_polygons[0])
                {
                    x += corner.first / 4;
                    y += corner.second / 4;
                    left = std::min(left, corner.first);
                    right = std::max(right, corner.first);
                    top = std::min(top, corner.second);
                    bottom = std::max(bottom, corner.second);
                }
                if (right - left < 24 || bottom - top < 24)
                {
                    continue;
                }
                x += (shape.m_polygons[0][2].first - x) * 0.7;
                y += (shape.m_polygons[0][2].second - y) * 0.7;
                auto hit = Gizmo3D::hit(move, x, y);
                REQUIRE(hit.has_value());
                if (hit->m_kind == Handle3D::Kind::MovePlane)
                {
                    CHECK(hit->m_axis == shape.m_handle.m_axis);
                }
            }
        }
    }
}

TEST_CASE("the middle of the mesh or the origin is where the gizmo stands, and the parent's turn and scale are its axes")
{
    ObjectBounds3D bounds;
    bounds.m_worldX = 1;
    bounds.m_worldY = 2;
    bounds.m_worldZ = 3;
    bounds.m_centerX = 4;
    bounds.m_centerY = 5;
    bounds.m_centerZ = 6;
    bounds.m_parentTurn = {0, 1, 0, 1, 0, 0, 0, 0, 1};
    bounds.m_parentScale = {2, 3, 4};

    Gizmo3DFrame center = Gizmo3DFrame::of(bounds, false);
    CHECK(center.m_anchor == Vec3{4, 5, 6});
    Gizmo3DFrame pivot = Gizmo3DFrame::of(bounds, true);
    CHECK(pivot.m_anchor == Vec3{1, 2, 3});
    CHECK(pivot.m_parentAxes[0] == Vec3{0, 1, 0});
    CHECK(pivot.m_parentAxes[1] == Vec3{1, 0, 0});
    CHECK(pivot.m_fieldLength == Vec3{2, 3, 4});
}

TEST_CASE("dragging an arrow moves the field by the world distance along its axis, however the camera looks")
{
    for (double yaw : {0.0, 50.0})
    {
        Gizmo3DFrame frame;
        frame.m_parentAxes = {{{0, 1, 0}, {1, 0, 0}, {0, 0, 1}}};
        frame.m_fieldLength = {2, 1, 1};
        Viewport3D viewport = lookingAtTheOrigin(10, yaw, 30);
        Transform3DValues start;
        start.m_position = {1, 0, 0};

        Handle3D handle{Handle3D::Kind::MoveAxis, 0};
        auto from = at(viewport, frame.m_parentAxes[0] * 1.0);
        auto to = at(viewport, frame.m_parentAxes[0] * 5.0);
        Gizmo3DDrag drag(handle, viewport, frame, start, from.first, from.second);
        auto fields = drag.update(viewport, to.first, to.second);
        REQUIRE(fields.count("x") == 1);
        CHECK(fields["x"] == doctest::Approx(1 + 4.0 / 2).epsilon(0.001));
        CHECK(fields.size() == 1);
    }
}

TEST_CASE("dragging a plane square moves two fields, and the center square moves along the view")
{
    Gizmo3DFrame frame;
    Viewport3D viewport = lookingAtTheOrigin(10, 0, 0);
    Transform3DValues start;

    Gizmo3DDrag plane({Handle3D::Kind::MovePlane, 2}, viewport, frame, start, at(viewport, {0, 0, 0}).first, at(viewport, {0, 0, 0}).second);
    auto fields = plane.update(viewport, at(viewport, {2, 3, 0}).first, at(viewport, {2, 3, 0}).second);
    CHECK(fields["x"] == doctest::Approx(2).epsilon(0.001));
    CHECK(fields["y"] == doctest::Approx(3).epsilon(0.001));
    CHECK(fields.count("z") == 0);

    Gizmo3DDrag view({Handle3D::Kind::MoveView, 0}, viewport, frame, start, at(viewport, {0, 0, 0}).first, at(viewport, {0, 0, 0}).second);
    fields = view.update(viewport, at(viewport, {-1, 1, 0}).first, at(viewport, {-1, 1, 0}).second);
    CHECK(fields["x"] == doctest::Approx(-1).epsilon(0.001));
    CHECK(fields["y"] == doctest::Approx(1).epsilon(0.001));
    CHECK(fields["z"] == doctest::Approx(0).epsilon(0.001));
}

TEST_CASE("dragging a ring turns the node about that axis from the turn it has, and snaps to a step")
{
    Gizmo3DFrame frame;
    Viewport3D viewport = lookingAtTheOrigin(10, 0, 0);
    Transform3DValues start;

    Gizmo3DDrag drag({Handle3D::Kind::RotateAxis, 2}, viewport, frame, start, at(viewport, {2, 0, 0}).first, at(viewport, {2, 0, 0}).second);
    auto fields = drag.update(viewport, at(viewport, {0, 2, 0}).first, at(viewport, {0, 2, 0}).second);
    CHECK(fields["rotationZ"] == doctest::Approx(90).epsilon(0.001));
    CHECK(fields["rotationX"] == doctest::Approx(0).epsilon(0.001));

    auto snapped = drag.update(viewport, at(viewport, {2, 1.2, 0}).first, at(viewport, {2, 1.2, 0}).second, 15);
    CHECK(std::fmod(snapped["rotationZ"], 15.0) == doctest::Approx(0).epsilon(0.001));

    Transform3DValues turned;
    turned.m_rotation = {0, 0, 30};
    Gizmo3DDrag again({Handle3D::Kind::RotateAxis, 2}, viewport, frame, turned, at(viewport, {2, 0, 0}).first, at(viewport, {2, 0, 0}).second);
    fields = again.update(viewport, at(viewport, {0, 2, 0}).first, at(viewport, {0, 2, 0}).second);
    CHECK(fields["rotationZ"] == doctest::Approx(120).epsilon(0.001));
}

TEST_CASE("dragging a scale handle multiplies the scale by how far the pointer went, and the center one scales every axis")
{
    Gizmo3DFrame frame;
    Viewport3D viewport = lookingAtTheOrigin(10, 20, 15);
    Transform3DValues start;
    start.m_scale = {2, 1, 1};

    Gizmo3DDrag axis({Handle3D::Kind::ScaleAxis, 0}, viewport, frame, start, at(viewport, {1, 0, 0}).first, at(viewport, {1, 0, 0}).second);
    auto fields = axis.update(viewport, at(viewport, {3, 0, 0}).first, at(viewport, {3, 0, 0}).second);
    CHECK(fields["scaleX"] == doctest::Approx(6).epsilon(0.001));
    CHECK(fields.size() == 1);

    Viewport3D front = lookingAtTheOrigin(10, 0, 0);
    Gizmo3DDrag uniform({Handle3D::Kind::ScaleUniform, 0}, front, frame, start, at(front, {1, 0, 0}).first, at(front, {1, 0, 0}).second);
    fields = uniform.update(front, at(front, {2, 0, 0}).first, at(front, {2, 0, 0}).second);
    CHECK(fields["scaleX"] == doctest::Approx(4).epsilon(0.001));
    CHECK(fields["scaleY"] == doctest::Approx(2).epsilon(0.001));
    CHECK(fields["scaleZ"] == doctest::Approx(2).epsilon(0.001));
}

TEST_CASE("an arrow along the line of sight cannot be measured, so a drag on it changes nothing")
{
    Gizmo3DFrame frame;
    Viewport3D viewport = lookingAtTheOrigin(10, 0, 0);
    Transform3DValues start;
    Gizmo3DDrag drag({Handle3D::Kind::MoveAxis, 2}, viewport, frame, start, 640, 360);
    CHECK(drag.update(viewport, 700, 400).empty());
}
