// RI-RS primitives for atom-centered sampling, regularized fitting and exchange contraction.
#ifndef ABACUS_MODULE_RI_RIRS_H
#define ABACUS_MODULE_RI_RIRS_H

#include "source_base/matrix.h"
#include "source_base/vector3.h"

#include <cstddef>
#include <vector>

namespace RIRS
{
using ModuleBase::matrix;
using Point = ModuleBase::Vector3<double>;

struct Shell
{
    double radius; // Positive shell radius in the same units as the center coordinates.
    int coarse;    // Number of points shared by both grids on this shell.
    int extra;     // Number of additional fine-grid points on this shell.
};

struct Grid
{
    std::vector<Point> points; // Fine-grid coordinates, with all coarse points first.
    std::size_t coarse_size;   // Number of coarse points across all shells.
};

// Sample concentric Fibonacci shells around one atom.
Grid sample(const Point& center, const std::vector<Shell>& shells);

// Rows are points, columns are orbitals. Solve Z (G + shift I) = Y
// with an absolute nonnegative diagonal shift. Z is fine x coarse.
matrix fit(const matrix& fine, const matrix& coarse, double shift);

// C = B^T V A, with exact and fitted coefficients B and A (auxiliary x point)
// and a symmetric auxiliary metric V. Both kernels act on point indices.
matrix one_sided(const matrix& cross);
matrix dunlap(const matrix& cross, const matrix& coefficients, const matrix& metric);

// Here X is orbital x point. D and the result are orbital x orbital.
matrix exchange(const matrix& x, const matrix& density, const matrix& kernel);
} // namespace RIRS

#endif
