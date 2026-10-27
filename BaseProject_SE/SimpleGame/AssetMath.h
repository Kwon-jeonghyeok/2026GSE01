#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>

namespace art
{
    struct V3
    {
        float x = 0, y = 0, z = 0;

        V3 operator+(V3 b) const
        {
            return {x + b.x, y + b.y, z + b.z};
        }

        V3 operator-(V3 b) const
        {
            return {x - b.x, y - b.y, z - b.z};
        }

        V3 operator*(float n) const
        {
            return {x * n, y * n, z * n};
        }
    };

    struct Q4
    {
        float x = 0, y = 0, z = 0, w = 1;
    };

    inline Q4 Unit(Q4 q)
    {
        const float length = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
        if (length < 1e-8f)
            return {};
        return {q.x / length, q.y / length, q.z / length, q.w / length};
    }

    inline Q4 Slerp(Q4 a, Q4 b, float t)
    {
        a = Unit(a);
        b = Unit(b);
        float dot = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
        if (dot < 0)
        {
            b = {-b.x, -b.y, -b.z, -b.w};
            dot = -dot;
        }
        if (dot > .9995f)
            return Unit({a.x + (b.x - a.x) * t,
                         a.y + (b.y - a.y) * t,
                         a.z + (b.z - a.z) * t,
                         a.w + (b.w - a.w) * t});
        const float angle = std::acos(std::min(1.f, dot)), sine = std::sin(angle);
        const float x = std::sin((1 - t) * angle) / sine, y = std::sin(t * angle) / sine;
        return {a.x * x + b.x * y, a.y * x + b.y * y, a.z * x + b.z * y, a.w * x + b.w * y};
    }

    inline Q4 Product(Q4 a, Q4 b)
    {
        return Unit({a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
                     a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
                     a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
                     a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z});
    }

    inline Q4 Axis(V3 axis, float angle)
    {
        const float s = std::sin(angle * .5f);
        return {axis.x * s, axis.y * s, axis.z * s, std::cos(angle * .5f)};
    }

    struct M4
    {
        std::array<float, 16> v{{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}};

        M4 operator*(const M4& b) const
        {
            M4 out;
            out.v.fill(0);
            for (int c = 0; c < 4; ++c)
                for (int r = 0; r < 4; ++r)
                    for (int k = 0; k < 4; ++k)
                        out.v[c * 4 + r] += v[k * 4 + r] * b.v[c * 4 + k];
            return out;
        }

        V3 Point(V3 p) const
        {
            return {v[0] * p.x + v[4] * p.y + v[8] * p.z + v[12],
                    v[1] * p.x + v[5] * p.y + v[9] * p.z + v[13],
                    v[2] * p.x + v[6] * p.y + v[10] * p.z + v[14]};
        }

        V3 Normal(V3 n) const
        {
            const float a = v[0], b = v[4], c = v[8], d = v[1], e = v[5], f = v[9], g = v[2],
                        h = v[6], i = v[10];
            const float det = a * (e * i - f * h) - b * (d * i - f * g) + c * (d * h - e * g);
            if (std::abs(det) < 1e-12f)
                throw std::runtime_error("Singular asset transform");
            return {((e * i - f * h) * n.x + (f * g - d * i) * n.y + (d * h - e * g) * n.z) / det,
                    ((c * h - b * i) * n.x + (a * i - c * g) * n.y + (b * g - a * h) * n.z) / det,
                    ((b * f - c * e) * n.x + (c * d - a * f) * n.y + (a * e - b * d) * n.z) / det};
        }
    };

    struct TRS
    {
        V3 position, scale{1, 1, 1};
        Q4 rotation;
    };

    inline M4 Matrix(const TRS& t)
    {
        const Q4 q = Unit(t.rotation);
        const float x = q.x, y = q.y, z = q.z, w = q.w;
        M4 m;
        m.v = {{(1 - 2 * (y * y + z * z)) * t.scale.x,
                2 * (x * y + z * w) * t.scale.x,
                2 * (x * z - y * w) * t.scale.x,
                0,
                2 * (x * y - z * w) * t.scale.y,
                (1 - 2 * (x * x + z * z)) * t.scale.y,
                2 * (y * z + x * w) * t.scale.y,
                0,
                2 * (x * z + y * w) * t.scale.z,
                2 * (y * z - x * w) * t.scale.z,
                (1 - 2 * (x * x + y * y)) * t.scale.z,
                0,
                t.position.x,
                t.position.y,
                t.position.z,
                1}};
        return m;
    }

    inline TRS Blend(const TRS& a, const TRS& b, float t)
    {
        TRS out;
        out.position = a.position * (1 - t) + b.position * t;
        out.scale = a.scale * (1 - t) + b.scale * t;
        out.rotation = Slerp(a.rotation, b.rotation, t);
        return out;
    }
} // namespace art
