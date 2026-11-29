#include "rirs_sampling.h"

#include "source_base/ylm.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>

namespace RI_RS
{
namespace
{
using Point = ModuleBase::Vector3<double>;

double dot(const Point &left, const Point &right) { return left.x * right.x + left.y * right.y + left.z * right.z; }

Point cross(const Point &left, const Point &right)
{
    const double x = left.y * right.z - left.z * right.y;
    const double y = left.z * right.x - left.x * right.z;
    const double z = left.x * right.y - left.y * right.x;
    return Point(x, y, z);
}

double halton(int index, int base)
{
    double value = 0.0;
    double scale = 1.0;
    while (index > 0)
    {
        scale /= base;
        value += scale * (index % base);
        index /= base;
    }
    return value;
}

double radial_value(const Numerical_Orbital_Lm &orbital, double radius)
{
    if (radius >= orbital.getRcut())
    {
        return 0.0;
    }
    const double dr = orbital.getDruniform();
    const double position = radius / dr;
    const int ip = static_cast<int>(position);
    if (ip + 1 >= orbital.getNruniform())
    {
        throw std::runtime_error("RI-RS: radial sample lies beyond the interpolation table");
    }
    const double dx = position - ip;
    const double dx2 = dx * dx;
    const double dx3 = dx2 * dx;
    const double c3 = 3.0 * dx2 - 2.0 * dx3;
    const double c1 = 1.0 - c3;
    const double c2 = (dx - 2.0 * dx2 + dx3) * dr;
    const double c4 = (dx3 - dx2) * dr;
    return c1 * orbital.psi_uniform[ip] + c2 * orbital.dpsi_uniform[ip] + c3 * orbital.psi_uniform[ip + 1] +
           c4 * orbital.dpsi_uniform[ip + 1];
}
} // namespace

ProductGrid sample_periodic_orbitals(
    const UnitCell &cell, const std::vector<std::vector<std::vector<Numerical_Orbital_Lm>>> &orbitals,
    int points_per_orbital)
{
    const Point a1 = cell.a1 * cell.lat0;
    const Point a2 = cell.a2 * cell.lat0;
    const Point a3 = cell.a3 * cell.lat0;
    const Point cross23 = cross(a2, a3);
    const double volume = dot(a1, cross23);
    if (std::abs(volume) < 1.0e-12 || points_per_orbital <= 0)
    {
        throw std::invalid_argument("RI-RS: invalid lattice or grid size");
    }
    const Point cross31 = cross(a3, a1);
    const Point cross12 = cross(a1, a2);
    const double inverse_volume = 1.0 / volume;
    const std::array<Point, 3> reciprocal{
        {cross23 * inverse_volume, cross31 * inverse_volume, cross12 * inverse_volume}};
    const int offset_size = cell.nat + 1;
    std::vector<int> offsets(offset_size, 0);
    std::vector<double> cutoffs(cell.ntype, 0.0);
    for (int atom = 0; atom < cell.nat; ++atom)
    {
        const int type = cell.iat2it[atom];
        offsets[atom + 1] = offsets[atom] + cell.atoms[type].nw;
    }
    for (int type = 0; type < cell.ntype; ++type)
    {
        for (const std::vector<Numerical_Orbital_Lm> &channel : orbitals[type])
        {
            for (const Numerical_Orbital_Lm &orbital : channel)
            {
                cutoffs[type] = std::max(cutoffs[type], orbital.getRcut());
            }
        }
    }
    const int nao = offsets.back();
    std::vector<Point> points;
    const double pi = std::acos(-1.0);
    const double angle_increment = pi * (3.0 - std::sqrt(5.0));
    const int shells = 24;
    const int directions = 38;
    for (int atom = 0; atom < cell.nat; ++atom)
    {
        const int type = cell.iat2it[atom];
        const int index = cell.iat2ia[atom];
        const Point centre = cell.atoms[type].tau[index] * cell.lat0;
        for (int shell = 0; shell < shells; ++shell)
        {
            const double t = (shell + 0.5) / shells;
            const double radius = cutoffs[type] * t * t;
            for (int direction = 0; direction < directions; ++direction)
            {
                const double z = 1.0 - 2.0 * (direction + 0.5) / directions;
                const double transverse2 = 1.0 - z * z;
                const double transverse = std::sqrt(transverse2);
                const double angle = angle_increment * direction + 0.17 * shell;
                const double x = radius * transverse * std::cos(angle);
                const double y = radius * transverse * std::sin(angle);
                const double rz = radius * z;
                const Point displacement(x, y, rz);
                const Point point = centre + displacement;
                points.push_back(point);
            }
        }
    }
    for (int i = 1; i <= 16 * nao; ++i)
    {
        const double f1 = halton(i, 2);
        const double f2 = halton(i, 3);
        const double f3 = halton(i, 5);
        const Point point = a1 * f1 + a2 * f2 + a3 * f3;
        points.push_back(point);
    }
    const std::size_t sample_size = static_cast<std::size_t>(nao) * points.size();
    std::vector<double> values(sample_size, 0.0);
    for (std::size_t point = 0; point < points.size(); ++point)
    {
        for (int atom = 0; atom < cell.nat; ++atom)
        {
            const int type = cell.iat2it[atom];
            const int index = cell.iat2ia[atom];
            const Atom &species = cell.atoms[type];
            const Point centre = species.tau[index] * cell.lat0;
            const Point delta = points[point] - centre;
            std::array<int, 3> lower;
            std::array<int, 3> upper;
            for (int axis = 0; axis < 3; ++axis)
            {
                const double fraction = dot(delta, reciprocal[axis]);
                const double extent = cutoffs[type] * reciprocal[axis].norm();
                const double first_image = fraction - extent;
                const double last_image = fraction + extent;
                lower[axis] = static_cast<int>(std::floor(first_image));
                upper[axis] = static_cast<int>(std::ceil(last_image));
            }
            const int nangular = (species.nwl + 1) * (species.nwl + 1);
            std::vector<double> harmonics(nangular);
            for (int x = lower[0]; x <= upper[0]; ++x)
            {
                for (int y = lower[1]; y <= upper[1]; ++y)
                {
                    for (int z = lower[2]; z <= upper[2]; ++z)
                    {
                        const double tx = x;
                        const double ty = y;
                        const double tz = z;
                        const Point displacement = delta - a1 * tx - a2 * ty - a3 * tz;
                        const double radius = displacement.norm();
                        if (radius >= cutoffs[type])
                        {
                            continue;
                        }
                        const double denominator = std::max(radius, 1.0e-12);
                        const double ux = displacement.x / denominator;
                        const double uy = displacement.y / denominator;
                        const double uz = displacement.z / denominator;
                        ModuleBase::Ylm::sph_harm(species.nwl, ux, uy, uz, harmonics);
                        for (int iw = 0; iw < species.nw; ++iw)
                        {
                            const Numerical_Orbital_Lm &radial = orbitals[type][species.iw2l[iw]][species.iw2n[iw]];
                            const double sample = radial_value(radial, radius);
                            values[offsets[atom] + iw + static_cast<std::size_t>(nao) * point] +=
                                sample * harmonics[species.iw2_ylm[iw]];
                        }
                    }
                }
            }
        }
    }
    const int pair_dimension = nao * (nao + 1) / 2;
    const int requested_points = points_per_orbital * nao;
    const int max_points = std::min(requested_points, pair_dimension);
    const double threshold = 1.0e-12;
    return select_product_grid(nao, values, max_points, threshold);
}
} // namespace RI_RS
