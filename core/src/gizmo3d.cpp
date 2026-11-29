#include "fried/editor/gizmo3d.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace fried::editor
{
    namespace
    {
        constexpr double s_pi = 3.14159265358979323846;
        constexpr double s_radians = s_pi / 180.0;
        constexpr double s_degrees = 180.0 / s_pi;
        constexpr unsigned int s_axisColors[3] = {0xffe05050, 0xff50d060, 0xff5090ff};
        constexpr unsigned int s_viewColor = 0xffe0e0e0;
        constexpr unsigned int s_activeColor = 0xffffd24a;
        constexpr int s_ringSteps = 48;
        constexpr double s_axisTolerance = 7;
        constexpr double s_planeInside = 2.5;
        constexpr double s_markerBonus = 3;
        constexpr double s_axisThickness = 3.0;
        constexpr double s_ringThickness = 2.5;

        Vec3 add(const Vec3 &a, const Vec3 &b)
        {
            return {a[0] + b[0], a[1] + b[1], a[2] + b[2]};
        }

        Vec3 sub(const Vec3 &a, const Vec3 &b)
        {
            return {a[0] - b[0], a[1] - b[1], a[2] - b[2]};
        }

        Vec3 scaled(const Vec3 &a, double factor)
        {
            return {a[0] * factor, a[1] * factor, a[2] * factor};
        }

        double dot(const Vec3 &a, const Vec3 &b)
        {
            return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
        }

        Vec3 cross(const Vec3 &a, const Vec3 &b)
        {
            return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
        }

        double lengthOf(const Vec3 &a)
        {
            return std::sqrt(dot(a, a));
        }

        Vec3 normalized(const Vec3 &a)
        {
            double length = lengthOf(a);
            return length > 1e-12 ? scaled(a, 1.0 / length) : Vec3{0, 0, 0};
        }

        Vec3 column(const std::array<double, 9> &matrix, int index)
        {
            return {matrix[index], matrix[3 + index], matrix[6 + index]};
        }

        double roundTo(double value, double step)
        {
            return std::round(value / step) * step;
        }

        struct Ray
        {
            Vec3 m_origin;
            Vec3 m_direction;
        };

        Ray rayOf(const Viewport3D &viewport, double frameX, double frameY)
        {
            Ray ray;
            viewport.ray(frameX, frameY, ray.m_origin.data(), ray.m_direction.data());
            return ray;
        }

        Vec3 forwardOf(const Viewport3D &viewport)
        {
            Vec3 forward, right, up;
            viewport.axes(forward.data(), right.data(), up.data());
            return forward;
        }

        // Where along a line through a point the pointer's ray comes closest to it, or nothing when they run within about ten degrees of each other, where a small move of the pointer would be a large one on the line.
        std::optional<double> alongLine(const Vec3 &point, const Vec3 &direction, const Ray &ray)
        {
            Vec3 offset = sub(point, ray.m_origin);
            double b = dot(direction, ray.m_direction);
            double denominator = 1.0 - b * b;
            if (denominator < 0.03)
            {
                return std::nullopt;
            }
            return (b * dot(ray.m_direction, offset) - dot(direction, offset)) / denominator;
        }

        std::optional<Vec3> onPlane(const Vec3 &point, const Vec3 &normal, const Ray &ray)
        {
            double facing = dot(normal, ray.m_direction);
            if (std::abs(facing) < 1e-4)
            {
                return std::nullopt;
            }
            double distance = dot(normal, sub(point, ray.m_origin)) / facing;
            return add(ray.m_origin, scaled(ray.m_direction, distance));
        }

        double angleIn(const Vec3 &around, const Vec3 &basisA, const Vec3 &basisB, const Vec3 &anchor, const Vec3 &point)
        {
            Vec3 from = sub(point, anchor);
            return std::atan2(dot(from, basisB), dot(from, basisA));
        }

        void basisOf(const Vec3 &axis, Vec3 *a, Vec3 *b)
        {
            Vec3 helper = std::abs(axis[1]) < 0.9 ? Vec3{0, 1, 0} : Vec3{1, 0, 0};
            *a = normalized(cross(helper, axis));
            *b = cross(axis, *a);
        }

        double distanceToSegment(double x, double y, const Gizmo3DShape::Segment &segment)
        {
            double lineX = segment.m_toX - segment.m_fromX;
            double lineY = segment.m_toY - segment.m_fromY;
            double length = lineX * lineX + lineY * lineY;
            double along = length > 0 ? std::clamp(((x - segment.m_fromX) * lineX + (y - segment.m_fromY) * lineY) / length, 0.0, 1.0) : 0.0;
            return std::hypot(x - (segment.m_fromX + lineX * along), y - (segment.m_fromY + lineY * along));
        }

        bool isInside(double x, double y, const std::vector<std::pair<double, double>> &polygon)
        {
            bool isIn = false;
            for (size_t i = 0, j = polygon.size() - 1; i < polygon.size(); j = i++)
            {
                bool isAcross = (polygon[i].second > y) != (polygon[j].second > y);
                if (isAcross && x < (polygon[j].first - polygon[i].first) * (y - polygon[i].second) / (polygon[j].second - polygon[i].second) + polygon[i].first)
                {
                    isIn = !isIn;
                }
            }
            return isIn;
        }

        unsigned int withAlpha(unsigned int color, unsigned int alpha)
        {
            return (color & 0x00ffffff) | (alpha << 24);
        }
    }

    std::array<double, 9> Rotation3D::toMatrix(const Vec3 &degrees)
    {
        double sinX = std::sin(degrees[0] * s_radians), cosX = std::cos(degrees[0] * s_radians);
        double sinY = std::sin(degrees[1] * s_radians), cosY = std::cos(degrees[1] * s_radians);
        double sinZ = std::sin(degrees[2] * s_radians), cosZ = std::cos(degrees[2] * s_radians);
        return {cosY * cosZ + sinY * sinX * sinZ,
                sinY * sinX * cosZ - cosY * sinZ,
                sinY * cosX,
                cosX * sinZ,
                cosX * cosZ,
                -sinX,
                cosY * sinX * sinZ - sinY * cosZ,
                sinY * sinZ + cosY * sinX * cosZ,
                cosY * cosX};
    }

    Vec3 Rotation3D::toAngles(const std::array<double, 9> &m)
    {
        double sinX = std::clamp(-m[5], -1.0, 1.0);
        Vec3 angles;
        angles[0] = std::asin(sinX) * s_degrees;
        if (std::abs(sinX) < 0.9999999)
        {
            angles[1] = std::atan2(m[2], m[8]) * s_degrees;
            angles[2] = std::atan2(m[3], m[4]) * s_degrees;
        }
        else
        {
            angles[1] = std::atan2(-m[6], m[0]) * s_degrees;
            angles[2] = 0;
        }
        return angles;
    }

    std::array<double, 9> Rotation3D::about(const Vec3 &axis, double degrees)
    {
        double c = std::cos(degrees * s_radians), s = std::sin(degrees * s_radians), t = 1 - c;
        double x = axis[0], y = axis[1], z = axis[2];
        return {c + x * x * t, x * y * t - z * s, x * z * t + y * s, x * y * t + z * s, c + y * y * t, y * z * t - x * s, x * z * t - y * s, y * z * t + x * s, c + z * z * t};
    }

    std::array<double, 9> Rotation3D::multiply(const std::array<double, 9> &a, const std::array<double, 9> &b)
    {
        std::array<double, 9> out;
        for (int row = 0; row < 3; ++row)
        {
            for (int column = 0; column < 3; ++column)
            {
                out[row * 3 + column] = a[row * 3] * b[column] + a[row * 3 + 1] * b[3 + column] + a[row * 3 + 2] * b[6 + column];
            }
        }
        return out;
    }

    Gizmo3DFrame Gizmo3DFrame::of(const ObjectBounds3D &bounds, bool isAtPivot)
    {
        Gizmo3DFrame frame;
        frame.m_anchor = isAtPivot ? Vec3{bounds.m_worldX, bounds.m_worldY, bounds.m_worldZ} : Vec3{bounds.m_centerX, bounds.m_centerY, bounds.m_centerZ};
        for (int axis = 0; axis < 3; ++axis)
        {
            frame.m_parentAxes[axis] = normalized(column(bounds.m_parentTurn, axis));
            frame.m_ownAxes[axis] = normalized(column(bounds.m_turn, axis));
            frame.m_fieldLength[axis] = std::max(1e-6, std::abs(bounds.m_parentScale[axis]));
        }
        return frame;
    }

    std::vector<Gizmo3DShape> Gizmo3D::shapes(const Viewport3D &viewport, const Gizmo3DFrame &frame, GizmoMode mode)
    {
        using Kind = Handle3D::Kind;
        std::vector<Gizmo3DShape> list;
        const Vec3 &anchor = frame.m_anchor;
        double units = viewport.unitsPerPixel(anchor[0], anchor[1], anchor[2]);
        if (units <= 0)
        {
            return list;
        }
        double length = s_size * units;
        Vec3 forward = forwardOf(viewport);

        auto project = [&viewport](const Vec3 &point) { return viewport.project(point[0], point[1], point[2]); };
        auto addSegment = [&viewport](Gizmo3DShape &shape, const Vec3 &from, const Vec3 &to, bool isFar) {
            DrawList cut;
            viewport.addLine(cut, from[0], from[1], from[2], to[0], to[1], to[2], 0);
            for (const DrawCommand &line : cut)
            {
                shape.m_segments.push_back({line.m_x, line.m_y, line.m_x + line.m_width, line.m_y + line.m_height, isFar});
            }
        };
        auto polygonOf = [&project](std::initializer_list<Vec3> corners) {
            std::vector<std::pair<double, double>> polygon;
            for (const Vec3 &corner : corners)
            {
                std::optional<std::pair<double, double>> at = project(corner);
                if (!at)
                {
                    return std::vector<std::pair<double, double>>();
                }
                polygon.push_back(*at);
            }
            return polygon;
        };
        auto marker = [&](Gizmo3DShape &shape, const Vec3 &point, double halfSize) {
            if (std::optional<std::pair<double, double>> at = project(point))
            {
                shape.m_markers.push_back({at->first, at->second, halfSize});
            }
        };
        auto ring = [&](Gizmo3DShape &shape, const Vec3 &a, const Vec3 &b, double radius, bool isDimmed) {
            Vec3 previous = add(anchor, scaled(a, radius));
            for (int step = 1; step <= s_ringSteps; ++step)
            {
                double angle = 2 * s_pi * step / s_ringSteps;
                Vec3 next = add(anchor, add(scaled(a, std::cos(angle) * radius), scaled(b, std::sin(angle) * radius)));
                Vec3 middle = scaled(add(previous, next), 0.5);
                addSegment(shape, previous, next, isDimmed && dot(sub(middle, anchor), forward) > 0);
                previous = next;
            }
        };

        if (mode == GizmoMode::Move)
        {
            for (int normal = 0; normal < 3; ++normal)
            {
                int a = (normal + 1) % 3, b = (normal + 2) % 3;
                const Vec3 &ua = frame.m_parentAxes[a];
                const Vec3 &ub = frame.m_parentAxes[b];
                double towardA = dot(ua, forward) > 0 ? -1 : 1;
                double towardB = dot(ub, forward) > 0 ? -1 : 1;
                auto corner = [&](double alongA, double alongB) { return add(anchor, add(scaled(ua, alongA * towardA * length), scaled(ub, alongB * towardB * length))); };
                Gizmo3DShape shape;
                shape.m_handle = {Kind::MovePlane, normal};
                shape.m_color = s_axisColors[normal];
                shape.m_fill = withAlpha(s_axisColors[normal], 0x66);
                shape.m_depth = dot(sub(corner(0.15, 0.15), anchor), forward);
                shape.m_polygons.push_back(polygonOf({corner(0, 0), corner(0.3, 0), corner(0.3, 0.3), corner(0, 0.3)}));
                if (shape.m_polygons.back().empty())
                {
                    continue;
                }
                addSegment(shape, corner(0, 0), corner(0.3, 0), false);
                addSegment(shape, corner(0.3, 0), corner(0.3, 0.3), false);
                addSegment(shape, corner(0.3, 0.3), corner(0, 0.3), false);
                addSegment(shape, corner(0, 0.3), corner(0, 0), false);
                list.push_back(shape);
            }
            for (int axis = 0; axis < 3; ++axis)
            {
                const Vec3 &direction = frame.m_parentAxes[axis];
                Gizmo3DShape shape;
                shape.m_handle = {Kind::MoveAxis, axis};
                shape.m_color = shape.m_fill = s_axisColors[axis];
                Vec3 tip = add(anchor, scaled(direction, length));
                addSegment(shape, anchor, tip, false);
                Vec3 side = normalized(cross(direction, forward));
                Vec3 baseCenter = add(anchor, scaled(direction, length * 0.78));
                std::vector<std::pair<double, double>> cone = polygonOf({tip, add(baseCenter, scaled(side, length * 0.07)), sub(baseCenter, scaled(side, length * 0.07))});
                if (!cone.empty())
                {
                    shape.m_polygons.push_back(cone);
                }
                list.push_back(shape);
            }
            Gizmo3DShape center;
            center.m_handle = {Kind::MoveView, 0};
            center.m_color = center.m_fill = s_viewColor;
            marker(center, anchor, 5);
            list.push_back(center);
        }
        else if (mode == GizmoMode::Rotate)
        {
            for (int axis = 0; axis < 3; ++axis)
            {
                Gizmo3DShape shape;
                shape.m_handle = {Kind::RotateAxis, axis};
                shape.m_color = shape.m_fill = s_axisColors[axis];
                ring(shape, frame.m_parentAxes[(axis + 1) % 3], frame.m_parentAxes[(axis + 2) % 3], length * 0.85, true);
                list.push_back(shape);
            }
            Vec3 right, up, ignored;
            viewport.axes(ignored.data(), right.data(), up.data());
            Gizmo3DShape view;
            view.m_handle = {Kind::RotateView, 0};
            view.m_color = view.m_fill = s_viewColor;
            ring(view, right, up, length * 1.05, false);
            list.push_back(view);
        }
        else
        {
            Gizmo3DShape uniform;
            uniform.m_handle = {Kind::ScaleUniform, 0};
            uniform.m_color = uniform.m_fill = s_viewColor;
            marker(uniform, anchor, 8);
            list.push_back(uniform);
            for (int axis = 0; axis < 3; ++axis)
            {
                Gizmo3DShape shape;
                shape.m_handle = {Kind::ScaleAxis, axis};
                shape.m_color = shape.m_fill = s_axisColors[axis];
                Vec3 tip = add(anchor, scaled(frame.m_ownAxes[axis], length * 0.9));
                addSegment(shape, anchor, tip, false);
                marker(shape, tip, 6);
                list.push_back(shape);
            }
        }
        return list;
    }

    std::optional<Handle3D> Gizmo3D::hit(const std::vector<Gizmo3DShape> &shapes, double frameX, double frameY)
    {
        std::optional<Handle3D> found;
        double nearest = std::numeric_limits<double>::max();
        double nearestDepth = 0;
        for (const Gizmo3DShape &shape : shapes)
        {
            double distance = std::numeric_limits<double>::max();
            for (const Gizmo3DShape::Segment &segment : shape.m_segments)
            {
                double toSegment = distanceToSegment(frameX, frameY, segment);
                bool isPlane = shape.m_handle.m_kind == Handle3D::Kind::MovePlane;
                if (!isPlane && !segment.m_isFar && toSegment <= s_axisTolerance)
                {
                    distance = std::min(distance, toSegment);
                }
            }
            for (const Gizmo3DShape::Marker &marker : shape.m_markers)
            {
                double toMarker = std::max(std::abs(frameX - marker.m_x), std::abs(frameY - marker.m_y));
                if (toMarker <= marker.m_halfSize + s_markerBonus)
                {
                    distance = std::min(distance, std::max(0.0, toMarker - marker.m_halfSize) - s_markerBonus);
                }
            }
            for (const std::vector<std::pair<double, double>> &polygon : shape.m_polygons)
            {
                if (isInside(frameX, frameY, polygon))
                {
                    distance = std::min(distance, shape.m_handle.m_kind == Handle3D::Kind::MovePlane ? s_planeInside : 0.0);
                }
            }
            if (distance < nearest || (distance == nearest && distance < std::numeric_limits<double>::max() && shape.m_depth < nearestDepth))
            {
                nearest = distance;
                nearestDepth = shape.m_depth;
                found = shape.m_handle;
            }
        }
        return found;
    }

    DrawList Gizmo3D::draw(const std::vector<Gizmo3DShape> &shapes, const std::optional<Handle3D> &active)
    {
        DrawList list;
        for (const Gizmo3DShape &shape : shapes)
        {
            bool isActive = active && *active == shape.m_handle;
            unsigned int color = isActive ? s_activeColor : shape.m_color;
            unsigned int fill = isActive ? withAlpha(s_activeColor, shape.m_handle.m_kind == Handle3D::Kind::MovePlane ? 0xa0 : 0xff) : shape.m_fill;
            bool isRing = shape.m_handle.m_kind == Handle3D::Kind::RotateAxis || shape.m_handle.m_kind == Handle3D::Kind::RotateView;
            for (const std::vector<std::pair<double, double>> &polygon : shape.m_polygons)
            {
                for (size_t corner = 2; corner < polygon.size(); ++corner)
                {
                    DrawCommand triangle;
                    triangle.m_kind = DrawCommand::Kind::FilledTriangle;
                    triangle.m_x = polygon[0].first;
                    triangle.m_y = polygon[0].second;
                    triangle.m_x2 = polygon[corner - 1].first;
                    triangle.m_y2 = polygon[corner - 1].second;
                    triangle.m_x3 = polygon[corner].first;
                    triangle.m_y3 = polygon[corner].second;
                    triangle.m_rgba = fill;
                    list.push_back(triangle);
                }
            }
            for (const Gizmo3DShape::Segment &segment : shape.m_segments)
            {
                DrawCommand line;
                line.m_kind = DrawCommand::Kind::Line;
                line.m_x = segment.m_fromX;
                line.m_y = segment.m_fromY;
                line.m_width = segment.m_toX - segment.m_fromX;
                line.m_height = segment.m_toY - segment.m_fromY;
                line.m_rgba = segment.m_isFar ? withAlpha(color, 0x50) : color;
                line.m_thickness = isRing ? s_ringThickness : s_axisThickness;
                list.push_back(line);
            }
            for (const Gizmo3DShape::Marker &marker : shape.m_markers)
            {
                DrawCommand square;
                square.m_kind = DrawCommand::Kind::FilledRect;
                square.m_x = marker.m_x - marker.m_halfSize;
                square.m_y = marker.m_y - marker.m_halfSize;
                square.m_width = square.m_height = marker.m_halfSize * 2;
                square.m_rgba = fill;
                list.push_back(square);
            }
        }
        return list;
    }

    Gizmo3DDrag::Gizmo3DDrag(const Handle3D &handle, const Viewport3D &viewport, const Gizmo3DFrame &frame, const Transform3DValues &start, double frameX, double frameY)
        : m_handle(handle), m_frame(frame), m_start(start)
    {
        using Kind = Handle3D::Kind;
        Ray ray = rayOf(viewport, frameX, frameY);
        Vec3 forward = forwardOf(viewport);
        const Vec3 &anchor = frame.m_anchor;
        switch (handle.m_kind)
        {
        case Kind::MoveAxis:
            m_startT = alongLine(anchor, frame.m_parentAxes[handle.m_axis], ray).value_or(0.0);
            break;
        case Kind::ScaleAxis:
            m_startT = alongLine(anchor, frame.m_ownAxes[handle.m_axis], ray).value_or(0.0);
            break;
        case Kind::MovePlane:
            m_planeNormal = frame.m_parentAxes[handle.m_axis];
            m_startPoint = onPlane(anchor, m_planeNormal, ray).value_or(anchor);
            break;
        case Kind::MoveView:
        case Kind::ScaleUniform:
            m_planeNormal = forward;
            m_startPoint = onPlane(anchor, m_planeNormal, ray).value_or(anchor);
            break;
        case Kind::RotateAxis:
        case Kind::RotateView:
            m_rotationAxis = handle.m_kind == Kind::RotateAxis ? frame.m_parentAxes[handle.m_axis] : forward;
            basisOf(m_rotationAxis, &m_basisA, &m_basisB);
            m_startPoint = onPlane(anchor, m_rotationAxis, ray).value_or(add(anchor, m_basisA));
            m_startAngle = angleIn(m_rotationAxis, m_basisA, m_basisB, anchor, m_startPoint);
            break;
        }
    }

    std::map<std::string, double> Gizmo3DDrag::turned(const Gizmo3DFrame &frame, const Vec3 &worldAxis, const Transform3DValues &start, double degrees)
    {
        static const char *const rotationFields[3] = {"rotationX", "rotationY", "rotationZ"};
        // The axis in the parent's space, where the node's own turn is.
        Vec3 axis = {dot(worldAxis, frame.m_parentAxes[0]), dot(worldAxis, frame.m_parentAxes[1]), dot(worldAxis, frame.m_parentAxes[2])};
        Vec3 angles = Rotation3D::toAngles(Rotation3D::multiply(Rotation3D::about(normalized(axis), degrees), Rotation3D::toMatrix(start.m_rotation)));
        std::map<std::string, double> fields;
        for (int field = 0; field < 3; ++field)
        {
            fields[rotationFields[field]] = roundTo(angles[field], 0.01);
        }
        return fields;
    }

    std::map<std::string, double> Gizmo3DDrag::update(const Viewport3D &viewport, double frameX, double frameY, double angleStep) const
    {
        using Kind = Handle3D::Kind;
        static const char *const positionFields[3] = {"x", "y", "z"};
        static const char *const scaleFields[3] = {"scaleX", "scaleY", "scaleZ"};

        std::map<std::string, double> fields;
        Ray ray = rayOf(viewport, frameX, frameY);
        const Vec3 &anchor = m_frame.m_anchor;
        switch (m_handle.m_kind)
        {
        case Kind::MoveAxis:
        {
            std::optional<double> along = alongLine(anchor, m_frame.m_parentAxes[m_handle.m_axis], ray);
            if (along)
            {
                int axis = m_handle.m_axis;
                fields[positionFields[axis]] = roundTo(m_start.m_position[axis] + (*along - m_startT) / m_frame.m_fieldLength[axis], 0.01);
            }
            break;
        }
        case Kind::MovePlane:
        case Kind::MoveView:
        {
            std::optional<Vec3> point = onPlane(anchor, m_planeNormal, ray);
            if (point)
            {
                Vec3 moved = sub(*point, m_startPoint);
                for (int axis = 0; axis < 3; ++axis)
                {
                    bool isOnPlane = m_handle.m_kind == Kind::MoveView || axis != m_handle.m_axis;
                    if (isOnPlane)
                    {
                        fields[positionFields[axis]] = roundTo(m_start.m_position[axis] + dot(moved, m_frame.m_parentAxes[axis]) / m_frame.m_fieldLength[axis], 0.01);
                    }
                }
            }
            break;
        }
        case Kind::RotateAxis:
        case Kind::RotateView:
        {
            std::optional<Vec3> point = onPlane(anchor, m_rotationAxis, ray);
            if (point)
            {
                double degrees = (angleIn(m_rotationAxis, m_basisA, m_basisB, anchor, *point) - m_startAngle) * s_degrees;
                degrees = std::remainder(degrees, 360.0);
                if (angleStep > 0)
                {
                    degrees = roundTo(degrees, angleStep);
                }
                fields = turned(m_frame, m_rotationAxis, m_start, degrees);
            }
            break;
        }
        case Kind::ScaleAxis:
        {
            std::optional<double> along = alongLine(anchor, m_frame.m_ownAxes[m_handle.m_axis], ray);
            if (along && std::abs(m_startT) > 1e-6)
            {
                int axis = m_handle.m_axis;
                fields[scaleFields[axis]] = roundTo(m_start.m_scale[axis] * (*along / m_startT), 0.01);
            }
            break;
        }
        case Kind::ScaleUniform:
        {
            std::optional<Vec3> point = onPlane(anchor, m_planeNormal, ray);
            double startDistance = lengthOf(sub(m_startPoint, anchor));
            if (point && startDistance > 1e-6)
            {
                double ratio = lengthOf(sub(*point, anchor)) / startDistance;
                for (int axis = 0; axis < 3; ++axis)
                {
                    fields[scaleFields[axis]] = roundTo(m_start.m_scale[axis] * ratio, 0.01);
                }
            }
            break;
        }
        }
        return fields;
    }
}
