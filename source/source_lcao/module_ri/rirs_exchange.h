#ifndef ABACUS_RIRS_EXCHANGE_H
#define ABACUS_RIRS_EXCHANGE_H

#include "rirs_fitting.h"
#include "source_basis/module_ao/orb_atomic_lm.h"
#include "source_cell/klist.h"
#include "source_cell/unitcell.h"
#include "source_hamilt/module_xc/exx_info_ri.h"

#include <RI/global/Tensor.h>
#include <mpi.h>

#include <array>
#include <map>
#include <memory>
#include <stdexcept>
#include <vector>

namespace RI_RS
{
using Cell = std::array<int, 3>;
using AtomCell = std::pair<int, Cell>;
template <typename T>
using TensorMap = std::map<int, std::map<AtomCell, RI::Tensor<T>>>;

class Exchange
{
  public:
    static std::shared_ptr<Exchange> from_environment(
        const MPI_Comm &comm,
        const K_Vectors &kv,
        const Exx_Info_RI &info,
        bool use_gpu,
        bool real_number);

    Exchange(const MPI_Comm &comm, bool verify, int points_per_orbital);
    void prepare(
        const UnitCell &cell,
        const std::vector<std::vector<std::vector<Numerical_Orbital_Lm>>> &orbitals,
        const std::vector<std::vector<std::vector<Numerical_Orbital_Lm>>> &auxiliary,
        bool derivatives);
    void set_metric(const TensorMap<double> &metric, double threshold);
    void fit(const TensorMap<double> &coefficients, double threshold);
    double calculate(const TensorMap<double> &density, double threshold, TensorMap<double> &exchange) const;
    void compare(const TensorMap<double> &candidate, const TensorMap<double> &reference) const;
    bool verify() const { return verify_; }

    // The production caller is templated; unsupported scalar paths fail explicitly.
    template <typename T>
    void set_metric(const TensorMap<T> &, double)
    {
        throw std::invalid_argument("RI-RS requires real FP64 Gamma coefficients");
    }
    template <typename T>
    void fit(const TensorMap<T> &, double)
    {
        throw std::invalid_argument("RI-RS requires real FP64 Gamma coefficients");
    }
    template <typename T>
    double calculate(const TensorMap<T> &, double, TensorMap<T> &) const
    {
        throw std::invalid_argument("RI-RS requires real FP64 Gamma density matrices");
    }
    template <typename T>
    void compare(const TensorMap<T> &, const TensorMap<T> &) const
    {
        throw std::invalid_argument("RI-RS requires real FP64 Gamma exchange matrices");
    }

  private:
    MPI_Comm comm_;
    const bool verify_;
    const int points_per_orbital_;
    int rank_ = 0;
    int ranks_ = 1;
    int first_ = 0;
    int count_ = 0;
    ProductGrid grid_;
    std::vector<int> ao_offsets_;
    std::vector<int> auxiliary_offsets_;
    std::vector<double> metric_;
    std::vector<double> interaction_;

    TensorMap<double> fold_unique(const TensorMap<double> &matrix, double threshold) const;
    std::vector<double> gather_matrix(const TensorMap<double> &matrix, double threshold) const;
};
} // namespace RI_RS
#endif
