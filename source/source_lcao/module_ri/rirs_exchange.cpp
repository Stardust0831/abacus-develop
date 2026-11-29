#include "rirs_exchange.h"

#include "rirs_gpu.h"
#include "rirs_sampling.h"
#include "source_base/module_external/blas_connector.h"
#include "source_base/parallel_device.h"
#include "source_base/timer.h"

#include <RI/comm/mix/Communicate_Tensors_Map_Judge.h>
#include <RI/global/MPI_Wrapper.h>
#include <RI/ri/RI_Tools.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <set>
#include <string>

namespace RI_RS
{
namespace
{
void sum(std::vector<double> &data, const MPI_Comm &comm)
{
    if (data.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()))
    {
        throw std::overflow_error("RI-RS: collective exceeds the supported MPI count");
    }
    const int count = data.size();
    RI::MPI_Wrapper::mpi_allreduce(data.data(), count, MPI_SUM, comm);
}

void broadcast(std::vector<double> &data, const MPI_Comm &comm)
{
    if (data.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()))
    {
        throw std::overflow_error("RI-RS: broadcast exceeds the supported MPI count");
    }
    const int count = data.size();
    const int root = 0;
    Parallel_Common::bcast_data(data.data(), count, comm, root);
}
} // namespace

std::shared_ptr<Exchange> Exchange::from_environment(
    const MPI_Comm &comm,
    const K_Vectors &kv,
    const Exx_Info_RI &info,
    bool use_gpu,
    bool real_number)
{
    const char *mode_text = std::getenv("ABACUS_RIRS_MODE");
    if (mode_text == nullptr || std::string(mode_text) == "off")
    {
        return std::shared_ptr<Exchange>();
    }
    const std::string mode(mode_text);
    if (mode != "gpu" && mode != "verify")
    {
        throw std::invalid_argument("ABACUS_RIRS_MODE must be off, gpu or verify");
    }
#ifndef __CUDA
    throw std::invalid_argument("RI-RS GPU requires a CUDA build");
#endif
    const bool gamma_mesh = kv.nmp[0] == 1 && kv.nmp[1] == 1 && kv.nmp[2] == 1;
    bool gamma_points = !kv.kvec_d.empty();
    for (const ModuleBase::Vector3<double> &point : kv.kvec_d)
    {
        gamma_points = gamma_points && point.norm() < 1.0e-12;
    }
    const bool screened =
        info.coulomb_param.size() == 1 && info.coulomb_param.count(Conv_Coulomb_Pot_K::Coulomb_Type::Erfc) == 1;
    if (!use_gpu || !real_number || !gamma_mesh || !gamma_points || !screened || info.unfold_hybrid_images)
    {
        throw std::invalid_argument("RI-RS pilot requires GPU EXX, real FP64 Gamma and a screened HSE kernel");
    }
    const char *points_text = std::getenv("ABACUS_RIRS_POINTS");
    if (points_text == nullptr)
    {
        throw std::invalid_argument("RI-RS requires an explicit ABACUS_RIRS_POINTS and grid-accuracy validation");
    }
    std::size_t consumed = 0;
    const int points = std::stoi(points_text, &consumed);
    if (consumed != std::string(points_text).size() || points < 1 || points > 64)
    {
        throw std::invalid_argument("ABACUS_RIRS_POINTS must be an integer from 1 to 64");
    }
    const bool verification = mode == "verify";
    return std::make_shared<Exchange>(comm, verification, points);
}

Exchange::Exchange(const MPI_Comm &comm, bool verify, int points_per_orbital)
    : comm_(comm), verify_(verify), points_per_orbital_(points_per_orbital)
{
    rank_ = RI::MPI_Wrapper::mpi_get_rank(comm_);
    ranks_ = RI::MPI_Wrapper::mpi_get_size(comm_);
}

void Exchange::prepare(
    const UnitCell &cell,
    const std::vector<std::vector<std::vector<Numerical_Orbital_Lm>>> &orbitals,
    const std::vector<std::vector<std::vector<Numerical_Orbital_Lm>>> &auxiliary,
    bool derivatives)
{
    ModuleBase::timer::start("RI_RS", "prepare");
    if (derivatives)
    {
        throw std::invalid_argument("RI-RS pilot has no force/stress derivatives; use energy-only SCF");
    }
    const int offset_size = cell.nat + 1;
    ao_offsets_.assign(offset_size, 0);
    auxiliary_offsets_.assign(offset_size, 0);
    for (int atom = 0; atom < cell.nat; ++atom)
    {
        const int type = cell.iat2it[atom];
        ao_offsets_[atom + 1] = ao_offsets_[atom] + cell.atoms[type].nw;
        int naux = 0;
        for (std::size_t l = 0; l < auxiliary[type].size(); ++l)
        {
            naux += (2 * l + 1) * auxiliary[type][l].size();
        }
        auxiliary_offsets_[atom + 1] = auxiliary_offsets_[atom] + naux;
    }
    // Every rank must contract the same point columns, even when pivot choices
    // or the numerical rank are sensitive to roundoff near linear dependence.
    grid_ = ProductGrid();
    if (rank_ == 0)
    {
        grid_ = sample_periodic_orbitals(cell, orbitals, points_per_orbital_);
    }
    RI::MPI_Wrapper::mpi_allreduce(grid_.nao, MPI_MAX, comm_);
    int ngrid = grid_.selected.size();
    RI::MPI_Wrapper::mpi_allreduce(ngrid, MPI_MAX, comm_);
    if (rank_ != 0)
    {
        grid_.selected.assign(ngrid, 0);
        const std::size_t sample_size = static_cast<std::size_t>(grid_.nao) * ngrid;
        grid_.orbitals.resize(sample_size);
    }
    // Only rank 0 contributes indices; the existing integer reduction wrapper
    // distributes this small metadata vector on the EXX communicator.
    RI::MPI_Wrapper::mpi_allreduce(grid_.selected.data(), ngrid, MPI_SUM, comm_);
    broadcast(grid_.orbitals, comm_);
    first_ = ngrid * rank_ / ranks_;
    count_ = ngrid * (rank_ + 1) / ranks_ - first_;
    if (rank_ == 0)
    {
        std::cout << "RI_RS_GRID nao=" << grid_.nao << " naux=" << auxiliary_offsets_.back() << " ngrid=" << ngrid
                  << " ranks=" << ranks_ << " verify=" << verify_ << std::endl;
    }
    ModuleBase::timer::end("RI_RS", "prepare");
}

TensorMap<double> Exchange::fold_unique(const TensorMap<double> &matrix, double threshold) const
{
    // Match LibRI: fold periodic images, sum distributed contributions, then screen
    // entire atom-pair blocks using their maximum absolute element.
    const Cell period{{1, 1, 1}};
    const Cell gamma{{0, 0, 0}};
    const TensorMap<double> folded = RI::RI_Tools::cal_period(matrix, period);
    std::set<int> rows;
    std::set<AtomCell> columns;
    const int atoms = ao_offsets_.size() - 1;
    for (int a = 0; a < atoms; ++a)
    {
        if (a % ranks_ == rank_)
        {
            rows.insert(a);
        }
        const AtomCell key(a, gamma);
        columns.insert(key);
    }
    TensorMap<double> unique = RI::Communicate_Tensors_Map_Judge::comm_map2(comm_, folded, rows, columns);
    for (std::pair<const int, std::map<AtomCell, RI::Tensor<double>>> &row : unique)
    {
        for (std::map<AtomCell, RI::Tensor<double>>::iterator block = row.second.begin(); block != row.second.end();)
        {
            const double maximum_order = std::numeric_limits<double>::max();
            if (block->second.norm(maximum_order) <= threshold)
            {
                block = row.second.erase(block);
            }
            else
            {
                ++block;
            }
        }
    }
    return unique;
}

void Exchange::set_metric(const TensorMap<double> &raw_metric, double threshold)
{
    ModuleBase::timer::start("RI_RS", "set_metric");
    const TensorMap<double> metric = fold_unique(raw_metric, threshold);
    const int naux = auxiliary_offsets_.back();
    const std::size_t metric_size = static_cast<std::size_t>(naux) * naux;
    metric_.assign(metric_size, 0.0);
    for (const std::pair<const int, std::map<AtomCell, RI::Tensor<double>>> &row : metric)
    {
        for (const std::pair<const AtomCell, RI::Tensor<double>> &block : row.second)
        {
            const int a = row.first;
            const int b = block.first.first;
            const RI::Tensor<double> &tensor = block.second;
            for (std::size_t p = 0; p < tensor.shape[0]; ++p)
            {
                for (std::size_t q = 0; q < tensor.shape[1]; ++q)
                {
                    const int i = auxiliary_offsets_[a] + p;
                    const int j = auxiliary_offsets_[b] + q;
                    metric_[i + static_cast<std::size_t>(naux) * j] += tensor(p, q);
                }
            }
        }
    }
    sum(metric_, comm_);
    ModuleBase::timer::end("RI_RS", "set_metric");
}

void Exchange::fit(const TensorMap<double> &raw_coefficients, double threshold)
{
    ModuleBase::timer::start("RI_RS", "fit");
    const TensorMap<double> coefficients = fold_unique(raw_coefficients, threshold);
    const int naux = auxiliary_offsets_.back();
    const int ngrid = grid_.selected.size();
    const std::size_t projection_size = static_cast<std::size_t>(naux) * ngrid;
    std::vector<double> projection(projection_size, 0.0);
    const char normal = 'N';
    const char transpose = 'T';
    const double two = 2.0;
    const double zero = 0.0;
    for (const std::pair<const int, std::map<AtomCell, RI::Tensor<double>>> &row : coefficients)
    {
        for (const std::pair<const AtomCell, RI::Tensor<double>> &block : row.second)
        {
            const int a = row.first;
            const int b = block.first.first;
            const RI::Tensor<double> &tensor = block.second;
            const int pcount = tensor.shape[0];
            const int na = tensor.shape[1];
            const int nb = tensor.shape[2];
            const int pairs = na * nb;
            const std::size_t product_size = static_cast<std::size_t>(pairs) * ngrid;
            std::vector<double> products(product_size);
            for (int l = 0; l < ngrid; ++l)
            {
                for (int mu = 0; mu < na; ++mu)
                {
                    for (int nu = 0; nu < nb; ++nu)
                    {
                        const double left =
                            grid_.orbitals[ao_offsets_[a] + mu + static_cast<std::size_t>(grid_.nao) * l];
                        const double right =
                            grid_.orbitals[ao_offsets_[b] + nu + static_cast<std::size_t>(grid_.nao) * l];
                        products[mu * nb + nu + static_cast<std::size_t>(pairs) * l] = left * right;
                    }
                }
            }
            // Project C + transpose(C) onto the symmetric sampled orbital products.
            const std::size_t projected_size = static_cast<std::size_t>(pcount) * ngrid;
            std::vector<double> projected(projected_size);
            dgemm_(
                &transpose, &normal, &pcount, &ngrid, &pairs, &two, tensor.ptr(), &pairs, products.data(), &pairs,
                &zero, projected.data(), &pcount);
            for (int l = 0; l < ngrid; ++l)
            {
                for (int p = 0; p < pcount; ++p)
                {
                    projection[auxiliary_offsets_[a] + p + static_cast<std::size_t>(naux) * l] +=
                        projected[p + static_cast<std::size_t>(pcount) * l];
                }
            }
        }
    }
    sum(projection, comm_);
    int retained_rank = 0;
    const double cutoff = 1.0e-11;
    std::vector<double> fitted;
    if (rank_ == 0)
    {
        fitted = fit_coefficients(grid_, naux, projection, cutoff, retained_rank);
    }
    else
    {
        fitted.resize(projection.size());
    }
    broadcast(fitted, comm_);
    RI::MPI_Wrapper::mpi_allreduce(retained_rank, MPI_MAX, comm_);
    interaction_ = interaction_rows(naux, ngrid, first_, count_, fitted, metric_);
    std::vector<double>().swap(metric_);
    if (rank_ == 0)
    {
        std::cout << "RI_RS_FIT rank=" << retained_rank << " ngrid=" << ngrid << " cutoff=" << cutoff << std::endl;
    }
    ModuleBase::timer::end("RI_RS", "fit");
}

std::vector<double> Exchange::gather_matrix(const TensorMap<double> &matrix, double threshold) const
{
    const int nao = grid_.nao;
    const std::size_t matrix_size = static_cast<std::size_t>(nao) * nao;
    std::vector<double> dense(matrix_size, 0.0);
    for (const std::pair<const int, std::map<AtomCell, RI::Tensor<double>>> &row : matrix)
    {
        for (const std::pair<const AtomCell, RI::Tensor<double>> &block : row.second)
        {
            const RI::Tensor<double> &tensor = block.second;
            const double maximum_order = std::numeric_limits<double>::max();
            if (tensor.norm(maximum_order) <= threshold)
            {
                continue;
            }
            for (std::size_t mu = 0; mu < tensor.shape[0]; ++mu)
            {
                for (std::size_t nu = 0; nu < tensor.shape[1]; ++nu)
                {
                    const int i = ao_offsets_[row.first] + mu;
                    const int j = ao_offsets_[block.first.first] + nu;
                    dense[i + static_cast<std::size_t>(nao) * j] += tensor(mu, nu);
                }
            }
        }
    }
    sum(dense, comm_);
    return dense;
}

double Exchange::calculate(const TensorMap<double> &density, double threshold, TensorMap<double> &exchange) const
{
    ModuleBase::timer::start("RI_RS", "calculate");
    const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
    const int nao = grid_.nao;
    const int ngrid = grid_.selected.size();
    const std::vector<double> dense = gather_matrix(density, threshold);
    std::vector<double> result;
#ifdef __CUDA
    result = exchange_gpu(nao, ngrid, first_, count_, grid_.orbitals, interaction_, dense);
#else
    throw std::runtime_error("RI-RS GPU contraction is unavailable in this build");
#endif
    sum(result, comm_);
    const std::vector<double> full_density = gather_matrix(density, 0.0);
    double energy = 0.0;
    for (std::size_t i = 0; i < dense.size(); ++i)
    {
        energy += full_density[i] * result[i];
    }
    exchange.clear();
    const Cell gamma{{0, 0, 0}};
    const int atoms = ao_offsets_.size() - 1;
    for (int a = rank_; a < atoms; a += ranks_)
    {
        for (int b = 0; b < atoms; ++b)
        {
            const std::size_t na = ao_offsets_[a + 1] - ao_offsets_[a];
            const std::size_t nb = ao_offsets_[b + 1] - ao_offsets_[b];
            RI::Tensor<double> tensor({na, nb});
            for (std::size_t mu = 0; mu < na; ++mu)
            {
                for (std::size_t nu = 0; nu < nb; ++nu)
                {
                    const int i = ao_offsets_[a] + mu;
                    const int j = ao_offsets_[b] + nu;
                    tensor(mu, nu) = result[i + static_cast<std::size_t>(nao) * j];
                }
            }
            const AtomCell key(b, gamma);
            exchange[a][key] = std::move(tensor);
        }
    }
    const std::chrono::steady_clock::time_point end = std::chrono::steady_clock::now();
    const double seconds = std::chrono::duration<double>(end - start).count();
    if (rank_ == 0)
    {
        std::cout << "RI_RS_GPU ngrid=" << ngrid << " ranks=" << ranks_ << " seconds=" << seconds
                  << " contraction_energy=" << energy << std::endl;
    }
    ModuleBase::timer::end("RI_RS", "calculate");
    return energy;
}

void Exchange::compare(const TensorMap<double> &candidate, const TensorMap<double> &reference) const
{
    const std::vector<double> left = gather_matrix(candidate, 0.0);
    const std::vector<double> right = gather_matrix(reference, 0.0);
    double maximum = 0.0;
    double error2 = 0.0;
    double norm2 = 0.0;
    for (std::size_t i = 0; i < left.size(); ++i)
    {
        const double delta = left[i] - right[i];
        maximum = std::max(maximum, std::abs(delta));
        error2 += delta * delta;
        norm2 += right[i] * right[i];
    }
    const double safe_norm = std::max(norm2, 1.0e-30);
    const double relative2 = error2 / safe_norm;
    const double relative = std::sqrt(relative2);
    if (rank_ == 0)
    {
        std::cout << "RI_RS_VERIFY max_abs_H=" << maximum << " relative_frobenius_H=" << relative << std::endl;
    }
    if (!std::isfinite(relative))
    {
        throw std::runtime_error("RI-RS: nonfinite exchange validation error");
    }
}
} // namespace RI_RS
