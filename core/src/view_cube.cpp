#include "fried/editor/view_cube.h"

#include <cmath>

namespace fried::editor
{
    namespace
    {
        constexpr double s_degrees = 3.14159265358979323846 / 180.0;
        constexpr unsigned int s_fill = 0xd8c8ccd4;
        constexpr unsigned int s_edge = 0xff2a2d33;
        constexpr unsigned int s_text = 0xff20232a;

        struct FaceInfo
        {
            ViewFace m_face;
            std::array<double, 3> m_normal;
            const char *m_label;
        };

        const FaceInfo s_faceInfos[] = {{ViewFace::Right, {1, 0, 0}, "Right"}, {ViewFace::Left, {-1, 0, 0}, "Left"},   {ViewFace::Top, {0, 1, 0}, "Top"},
                                        {ViewFace::Bottom, {0, -1, 0}, "Bottom"}, {ViewFace::Back, {0, 0, 1}, "Back"}, {ViewFace::Front, {0, 0, -1}, "Front"}};

        double cross(double ax, double ay, double bx, double by)
        {
            return ax * by - ay * bx;
        }
    }

    std::vector<ViewCubeFace> ViewCube::faces(const Viewport3D &camera)
    {
        double forward[3], right[3], up[3];
        camera.axes(forward, right, up);
        double centerX = camera.frameWidth() - s_margin - s_halfEdge * 1.8;
        double centerY = s_margin + s_halfEdge * 1.8;

        std::vector<ViewCubeFace> list;
        for (const FaceInfo &info : s_faceInfos)
        {
            const std::array<double, 3> &n = info.m_normal;
            if (n[0] * forward[0] + n[1] * forward[1] + n[2] * forward[2] >= 0)
            {
                continue;
            }
            int axis = n[0] != 0 ? 0 : (n[1] != 0 ? 1 : 2);
            int a = (axis + 1) % 3;
            int b = (axis + 2) % 3;
            static const double s_round[4][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
            ViewCubeFace face;
            face.m_face = info.m_face;
            face.m_label = info.m_label;
            for (int corner = 0; corner < 4; ++corner)
            {
                double v[3];
                v[axis] = n[axis];
                v[a] = s_round[corner][0];
                v[b] = s_round[corner][1];
                double x = v[0] * right[0] + v[1] * right[1] + v[2] * right[2];
                double y = v[0] * up[0] + v[1] * up[1] + v[2] * up[2];
                face.m_corners[corner] = {centerX + x * s_halfEdge, centerY - y * s_halfEdge};
            }
            list.push_back(face);
        }
        return list;
    }

    std::optional<ViewFace> ViewCube::hit(const std::vector<ViewCubeFace> &faces, double frameX, double frameY)
    {
        for (const ViewCubeFace &face : faces)
        {
            bool isPositive = false;
            bool isNegative = false;
            for (int corner = 0; corner < 4; ++corner)
            {
                const auto &from = face.m_corners[corner];
                const auto &to = face.m_corners[(corner + 1) % 4];
                double side = cross(to.first - from.first, to.second - from.second, frameX - from.first, frameY - from.second);
                isPositive = isPositive || side > 0;
                isNegative = isNegative || side < 0;
            }
            if (!(isPositive && isNegative))
            {
                return face.m_face;
            }
        }
        return std::nullopt;
    }

    DrawList ViewCube::draw(const std::vector<ViewCubeFace> &faces)
    {
        DrawList list;
        for (const ViewCubeFace &face : faces)
        {
            const auto &c = face.m_corners;
            DrawCommand first;
            first.m_kind = DrawCommand::Kind::FilledTriangle;
            first.m_rgba = s_fill;
            first.m_x = c[0].first;
            first.m_y = c[0].second;
            first.m_x2 = c[1].first;
            first.m_y2 = c[1].second;
            first.m_x3 = c[2].first;
            first.m_y3 = c[2].second;
            list.push_back(first);
            DrawCommand second = first;
            second.m_x2 = c[2].first;
            second.m_y2 = c[2].second;
            second.m_x3 = c[3].first;
            second.m_y3 = c[3].second;
            list.push_back(second);

            for (int corner = 0; corner < 4; ++corner)
            {
                const auto &from = c[corner];
                const auto &to = c[(corner + 1) % 4];
                DrawCommand line;
                line.m_kind = DrawCommand::Kind::Line;
                line.m_x = from.first;
                line.m_y = from.second;
                line.m_width = to.first - from.first;
                line.m_height = to.second - from.second;
                line.m_rgba = s_edge;
                list.push_back(line);
            }

            DrawCommand text;
            text.m_kind = DrawCommand::Kind::Text;
            text.m_x = (c[0].first + c[1].first + c[2].first + c[3].first) / 4;
            text.m_y = (c[0].second + c[1].second + c[2].second + c[3].second) / 4;
            text.m_rgba = s_text;
            text.m_text = face.m_label;
            list.push_back(text);
        }
        return list;
    }

    void ViewCube::snap(Viewport3D &camera, ViewFace face)
    {
        std::array<double, 3> forward = {0, 0, 0};
        for (const FaceInfo &info : s_faceInfos)
        {
            if (info.m_face == face)
            {
                forward = {-info.m_normal[0], -info.m_normal[1], -info.m_normal[2]};
            }
        }
        double yaw = camera.rotationY();
        if (forward[0] != 0 || forward[2] != 0)
        {
            yaw = std::atan2(forward[0], forward[2]) / s_degrees;
        }
        double pitch = std::asin(-forward[1]) / s_degrees;
        camera.set(camera.targetX(), camera.targetY(), camera.targetZ(), camera.distance(), yaw, pitch);
    }
}
