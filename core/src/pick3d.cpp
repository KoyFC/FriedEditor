#include "fried/editor/pick3d.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace fried::editor
{
    namespace
    {
        constexpr double s_thinnest = 1e-4;
        constexpr double s_thinPadding = 0.01;
        constexpr double s_parallel = 1e-12;
    }

    std::optional<double> rayHitsBox(const double *origin, const double *direction, const ObjectBounds3D &object)
    {
        if (!object.m_hasBox)
        {
            return std::nullopt;
        }
        const double world[3] = {object.m_worldX, object.m_worldY, object.m_worldZ};
        double enter = -std::numeric_limits<double>::max();
        double leave = std::numeric_limits<double>::max();
        for (int axis = 0; axis < 3; ++axis)
        {
            double start = 0;
            double step = 0;
            for (int row = 0; row < 3; ++row)
            {
                start += object.m_turn[row * 3 + axis] * (origin[row] - world[row]);
                step += object.m_turn[row * 3 + axis] * direction[row];
            }
            double low = object.m_box[axis];
            double high = object.m_box[axis + 3];
            if (high - low < s_thinnest)
            {
                low -= s_thinPadding;
                high += s_thinPadding;
            }
            if (std::abs(step) < s_parallel)
            {
                if (start < low || start > high)
                {
                    return std::nullopt;
                }
                continue;
            }
            double near = (low - start) / step;
            double far = (high - start) / step;
            if (near > far)
            {
                std::swap(near, far);
            }
            enter = std::max(enter, near);
            leave = std::min(leave, far);
            if (enter > leave)
            {
                return std::nullopt;
            }
        }
        if (leave < 0)
        {
            return std::nullopt;
        }
        return enter >= 0 ? enter : leave;
    }

    std::optional<std::string> pick3D(const Viewport3D &view, const std::vector<ObjectBounds3D> &objects, double frameX, double frameY,
                                      const std::function<bool(const std::string &)> &isPickable)
    {
        double origin[3];
        double direction[3];
        view.ray(frameX, frameY, origin, direction);
        const ObjectBounds3D *nearest = nullptr;
        double nearestDistance = std::numeric_limits<double>::max();
        for (const ObjectBounds3D &object : objects)
        {
            if (!isPickable(object.m_id))
            {
                continue;
            }
            std::optional<double> distance;
            if (object.m_hasBox)
            {
                distance = rayHitsBox(origin, direction, object);
            }
            else if (frameX >= object.m_x && frameX < object.m_x + object.m_width && frameY >= object.m_y && frameY < object.m_y + object.m_height)
            {
                double along = (object.m_worldX - origin[0]) * direction[0] + (object.m_worldY - origin[1]) * direction[1] + (object.m_worldZ - origin[2]) * direction[2];
                if (along > 0)
                {
                    distance = along;
                }
            }
            if (distance && *distance < nearestDistance)
            {
                nearestDistance = *distance;
                nearest = &object;
            }
        }
        return nearest ? std::optional<std::string>(nearest->m_id) : std::nullopt;
    }
}
