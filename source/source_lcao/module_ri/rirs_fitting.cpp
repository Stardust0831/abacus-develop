#include "rirs_fitting.h"

#include "source_base/module_external/blas_connector.h"
#include "source_base/module_external/lapack_connector.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace RI_RS
{
namespace
{
double dot_columns(
    const std::vector<double> &matrix,
    int rows,
    int left,
    int right)
{
    double value = 0.0;
    for (int row = 0; row < rows; ++row)
    {
        value +=
            matrix[row + static_cast<std::size_t>(rows) * left] * matrix[row + static_cast<std::size_t>(rows) * right];
    }
    return value;
}
} // namespace

ProductGrid select_product_grid(
    int nao,
    const std::vector<double> &candidates,
    int max_points,
    double tolerance)
{
    if (nao <= 0 || candidates.empty() || candidates.size() % nao != 0 || max_points <= 0 || tolerance <= 0.0)
    {
        throw std::invalid_argument("RI-RS: invalid product-grid dimensions or tolerance");
    }
    const int ncandidate = candidates.size() / nao;
    const int limit = std::min(max_points, ncandidate);
    std::vector<double> normalized = candidates;
    std::vector<double> residual(ncandidate, 0.0);
    for (int point = 0; point < ncandidate; ++point)
    {
        const double norm2 = dot_columns(normalized, nao, point, point);
        if (!std::isfinite(norm2))
        {
            throw std::invalid_argument("RI-RS: nonfinite orbital sample");
        }
        if (norm2 < 1.0e-24)
        {
            continue;
        }
        const double scale = 1.0 / std::sqrt(norm2);
        for (int mu = 0; mu < nao; ++mu)
        {
            normalized[mu + static_cast<std::size_t>(nao) * point] *= scale;
        }
        residual[point] = 1.0;
    }

    ProductGrid result;
    result.nao = nao;
    const std::size_t factor_size = static_cast<std::size_t>(ncandidate) * limit;
    std::vector<double> factors(factor_size, 0.0);
    std::vector<double> covariance(ncandidate);
    std::vector<double> pivot_factors(limit);
    const char normal = 'N';
    const char transpose = 'T';
    const double one = 1.0;
    const double minus_one = -1.0;
    const double zero = 0.0;
    const int increment = 1;
    for (int column = 0; column < limit; ++column)
    {
        const int pivot = std::max_element(residual.begin(), residual.end()) - residual.begin();
        if (residual[pivot] <= tolerance)
        {
            break;
        }
        const double diagonal = std::sqrt(residual[pivot]);
        result.selected.push_back(pivot);
        const double *selected = normalized.data() + static_cast<std::size_t>(nao) * pivot;
        dgemv_(
            &transpose, &nao, &ncandidate, &one, normalized.data(), &nao, selected, &increment, &zero,
            covariance.data(), &increment);
        for (double &entry : covariance)
        {
            entry *= entry;
        }
        for (int previous = 0; previous < column; ++previous)
        {
            pivot_factors[previous] = factors[pivot + static_cast<std::size_t>(ncandidate) * previous];
        }
        if (column > 0)
        {
            dgemv_(
                &normal, &ncandidate, &column, &minus_one, factors.data(), &ncandidate, pivot_factors.data(),
                &increment, &one, covariance.data(), &increment);
        }
        for (int point = 0; point < ncandidate; ++point)
        {
            const double entry = covariance[point] / diagonal;
            factors[point + static_cast<std::size_t>(ncandidate) * column] = entry;
            const double remaining = residual[point] - entry * entry;
            residual[point] = std::max(0.0, remaining);
        }
        residual[pivot] = 0.0;
        for (int mu = 0; mu < nao; ++mu)
        {
            result.orbitals.push_back(normalized[mu + static_cast<std::size_t>(nao) * pivot]);
        }
    }
    if (result.selected.empty())
    {
        throw std::invalid_argument("RI-RS: all orbital samples vanish");
    }
    return result;
}

std::vector<double> product_gram(const ProductGrid &grid)
{
    const int ngrid = grid.selected.size();
    const std::size_t gram_size = static_cast<std::size_t>(ngrid) * ngrid;
    std::vector<double> gram(gram_size);
    const char normal = 'N';
    const char transpose = 'T';
    const double one = 1.0;
    const double zero = 0.0;
    dgemm_(
        &transpose, &normal, &ngrid, &ngrid, &grid.nao, &one, grid.orbitals.data(), &grid.nao, grid.orbitals.data(),
        &grid.nao, &zero, gram.data(), &ngrid);
    for (double &entry : gram)
    {
        entry *= entry;
    }
    return gram;
}

std::vector<double> fit_coefficients(
    const ProductGrid &grid,
    int naux,
    const std::vector<double> &projection,
    double relative_cutoff,
    int &retained_rank)
{
    const int ngrid = grid.selected.size();
    if (ngrid == 0 || naux <= 0 || projection.size() != static_cast<std::size_t>(naux) * ngrid ||
        relative_cutoff <= 0.0 || relative_cutoff >= 1.0)
    {
        throw std::invalid_argument("RI-RS: invalid fitting dimensions or cutoff");
    }
    std::vector<double> eigenvectors = product_gram(grid);
    std::vector<double> eigenvalues(ngrid);
    const char vectors = 'V';
    const char upper = 'U';
    const int query = -1;
    int info = 0;
    double work_query = 0.0;
    dsyev_(&vectors, &upper, &ngrid, eigenvectors.data(), &ngrid, eigenvalues.data(), &work_query, &query, &info);
    if (info != 0)
    {
        throw std::runtime_error("RI-RS: Gram eigensolver workspace query failed");
    }
    const int lwork = static_cast<int>(work_query);
    std::vector<double> work(lwork);
    dsyev_(&vectors, &upper, &ngrid, eigenvectors.data(), &ngrid, eigenvalues.data(), work.data(), &lwork, &info);
    if (info != 0 || eigenvalues.back() <= 0.0)
    {
        throw std::runtime_error("RI-RS: Gram eigensolver failed");
    }
    const char normal = 'N';
    const char transpose = 'T';
    const double one = 1.0;
    const double zero = 0.0;
    const double threshold = relative_cutoff * eigenvalues.back();
    std::vector<double> transformed(projection.size());
    dgemm_(
        &normal, &normal, &naux, &ngrid, &ngrid, &one, projection.data(), &naux, eigenvectors.data(), &ngrid, &zero,
        transformed.data(), &naux);
    retained_rank = 0;
    for (int column = 0; column < ngrid; ++column)
    {
        double inverse = 0.0;
        if (eigenvalues[column] > threshold)
        {
            inverse = 1.0 / eigenvalues[column];
            ++retained_rank;
        }
        for (int p = 0; p < naux; ++p)
        {
            transformed[p + static_cast<std::size_t>(naux) * column] *= inverse;
        }
    }
    std::vector<double> coefficients(projection.size());
    dgemm_(
        &normal, &transpose, &naux, &ngrid, &ngrid, &one, transformed.data(), &naux, eigenvectors.data(), &ngrid, &zero,
        coefficients.data(), &naux);
    return coefficients;
}

std::vector<double> interaction_rows(
    int naux,
    int ngrid,
    int first,
    int count,
    const std::vector<double> &coefficients,
    const std::vector<double> &metric)
{
    if (naux <= 0 || ngrid <= 0 || first < 0 || count < 0 || first > ngrid || count > ngrid - first ||
        coefficients.size() != static_cast<std::size_t>(naux) * ngrid ||
        metric.size() != static_cast<std::size_t>(naux) * naux)
    {
        throw std::invalid_argument("RI-RS: invalid interaction block");
    }
    const std::size_t result_size = static_cast<std::size_t>(count) * ngrid;
    std::vector<double> result(result_size);
    if (count == 0)
    {
        return result;
    }
    const char normal = 'N';
    const char transpose = 'T';
    const double one = 1.0;
    const double zero = 0.0;
    const std::size_t local_size = static_cast<std::size_t>(naux) * count;
    std::vector<double> intermediate(local_size);
    const double *selected = coefficients.data() + static_cast<std::size_t>(naux) * first;
    dgemm_(
        &transpose, &normal, &naux, &count, &naux, &one, metric.data(), &naux, selected, &naux, &zero,
        intermediate.data(), &naux);
    dgemm_(
        &transpose, &normal, &count, &ngrid, &naux, &one, intermediate.data(), &naux, coefficients.data(), &naux, &zero,
        result.data(), &count);
    return result;
}
} // namespace RI_RS
