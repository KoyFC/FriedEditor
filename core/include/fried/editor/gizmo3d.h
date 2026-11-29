#pragma once

#include "fried/editor/gizmo.h"
#include "fried/editor/viewport3d.h"

#include <array>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace fried::editor
{
    using Vec3 = std::array<double, 3>;

    // The engine's rotations, in degrees in Unity's order: a vector is turned about z, then x, then y. A matrix is 3x3, in rows.
    struct Rotation3D
    {
        static std::array<double, 9> toMatrix(const Vec3 &degrees);
        // The angles of a matrix toMatrix could have made. Looking straight up or down leaves y and z the same turn, so z is taken as 0.
        static Vec3 toAngles(const std::array<double, 9> &matrix);
        // The turn about a unit axis by an angle, the same way round as toMatrix turns.
        static std::array<double, 9> about(const Vec3 &axis, double degrees);
        static std::array<double, 9> multiply(const std::array<double, 9> &a, const std::array<double, 9> &b);
    };

    // What a Transform3D holds: the position and scale are in the space of its parent.
    struct Transform3DValues
    {
        Vec3 m_position = {0, 0, 0};
        Vec3 m_rotation = {0, 0, 0};
        Vec3 m_scale = {1, 1, 1};
    };

    // Where the gizmo of a Node3D stands in the world and which way its axes go.
    struct Gizmo3DFrame
    {
        Vec3 m_anchor = {0, 0, 0};
        // The unit directions the node's x, y and z move along, which are its parent's axes, and how long one unit of each is.
        std::array<Vec3, 3> m_parentAxes = {{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}};
        Vec3 m_fieldLength = {1, 1, 1};
        // The unit directions of the node's own axes, which its scale stretches along.
        std::array<Vec3, 3> m_ownAxes = {{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}};

        // At the node's origin, or in the middle of its mesh.
        static Gizmo3DFrame of(const ObjectBounds3D &bounds, bool isAtPivot);
    };

    struct Handle3D
    {
        enum class Kind
        {
            MoveAxis,
            MovePlane,
            MoveView,
            RotateAxis,
            RotateView,
            ScaleAxis,
            ScaleUniform
        };

        Kind m_kind = Kind::MoveAxis;
        // The axis of an arrow or a ring, or the one a plane square is across.
        int m_axis = 0;

        bool operator==(const Handle3D &other) const { return m_kind == other.m_kind && m_axis == other.m_axis; }
    };

    // One handle as it lands on the frame, which is what it is drawn and hit from.
    struct Gizmo3DShape
    {
        struct Segment
        {
            double m_fromX, m_fromY, m_toX, m_toY;
            // The far half of a ring, shown fainter and not grabbed.
            bool m_isFar;
        };
        struct Marker
        {
            double m_x, m_y, m_halfSize;
        };

        Handle3D m_handle;
        unsigned int m_color = 0xffffffff;
        unsigned int m_fill = 0xffffffff;
        std::vector<Segment> m_segments;
        std::vector<std::vector<std::pair<double, double>>> m_polygons;
        std::vector<Marker> m_markers;
        // How far the shape is behind the anchor along the view, which settles which of two shapes that cover the same point is picked.
        double m_depth = 0;
    };

    // The handles of a mode on the selected Node3D. They are as large on the frame wherever the node is, and are made in the world and projected, so an axis that points at the camera is short, as it is.
    class Gizmo3D
    {
    public:
        // The length of an axis on the frame, in its pixels.
        static constexpr double s_size = 90;

        static std::vector<Gizmo3DShape> shapes(const Viewport3D &viewport, const Gizmo3DFrame &frame, GizmoMode mode);
        static std::optional<Handle3D> hit(const std::vector<Gizmo3DShape> &shapes, double frameX, double frameY);
        static DrawList draw(const std::vector<Gizmo3DShape> &shapes, const std::optional<Handle3D> &active);
    };

    // One drag of a handle, from where the pointer went down. The pointer is a ray into the world, and what it does to the node is measured on the axis or the plane of the handle.
    class Gizmo3DDrag
    {
    public:
        Gizmo3DDrag(const Handle3D &handle, const Viewport3D &viewport, const Gizmo3DFrame &frame, const Transform3DValues &start, double frameX, double frameY);

        // The Transform fields that change for the pointer where it is now, or none when it is where the handle cannot be measured. A rotation snaps to the step of degrees when there is one.
        std::map<std::string, double> update(const Viewport3D &viewport, double frameX, double frameY, double angleStep = 0) const;

        const Handle3D &handle() const { return m_handle; }

        // The rotation fields of a node turned by an angle about an axis of the world, from the turn it started with.
        static std::map<std::string, double> turned(const Gizmo3DFrame &frame, const Vec3 &worldAxis, const Transform3DValues &start, double degrees);

    private:
        Handle3D m_handle;
        Gizmo3DFrame m_frame;
        Transform3DValues m_start;
        Vec3 m_planeNormal = {0, 0, 1};
        Vec3 m_startPoint = {0, 0, 0};
        double m_startT = 0;
        double m_startAngle = 0;
        Vec3 m_rotationAxis = {0, 0, 1};
        Vec3 m_basisA = {1, 0, 0};
        Vec3 m_basisB = {0, 1, 0};
    };
}
