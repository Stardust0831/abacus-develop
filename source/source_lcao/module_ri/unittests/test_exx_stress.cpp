#include "../exx_stress.h"
#include "source_base/parallel_global.h"

#include <RI/physics/Exx.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <complex>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <valarray>
#include <vector>

namespace
{
int process_count = 1;
int process_rank = 0;

template <typename T>
using Engine = RI::Exx<int, int, 3, T>;
template <typename T>
using Map = Exx_Stress::TensorMap<T>;
using Cell = Exx_Stress::Cell;
using Key = std::pair<int, Exx_Stress::AtomCell>;

const Exx_Stress::AtomPositions positions{{0, {0.1, 0.2, 0.3}}, {1, {0.45, -0.2, 0.9}}};
const Exx_Stress::Lattice lattice{{{2.0, 0.25, 0.0}, {0.5, 3.0, 0.75}, {0.125, 0.25, 4.0}}};

const std::array<Key, 6> keys{{{0, {0, {1, 0, 0}}}, {0, {0, {3, 0, 0}}}, {0, {1, {0, 1, -1}}}, {1, {0, {0, -1, 1}}},
    {0, {0, {0, 0, 0}}}, {1, {1, {2, 0, 0}}}}};
// Independent displacements for the skew lattice below, before periodic folding.
const std::array<std::array<double, 3>, 6> displacements{{{2.0, 0.25, 0.0}, {6.0, 0.75, 0.0}, {0.725, 2.35, -2.65},
    {-0.725, -2.35, 2.65}, {0.0, 0.0, 0.0}, {4.0, 0.5, 0.0}}};

template <typename T>
T value(const double real)
{
    return T(real);
}

template <>
std::complex<double> value(const double real)
{
    return {real, -0.375 * real};
}

template <typename T>
void initialize(Engine<T> &engine)
{
    const Cell period{2, 1, 1};
    engine.set_parallel(MPI_COMM_WORLD, positions, lattice, period);
}

template <typename T>
std::array<Map<T>, 3> derivatives(const RI::Shape_Vector &shape, const int generation)
{
    std::array<Map<T>, 3> result;
    const int providers = std::min(process_count, 2);
    for (int axis = 0; axis < 3; ++axis)
    {
        // Exercise an empty direction, including replacement of old nonempty packs.
        if (axis == generation % 3)
        {
            continue;
        }
        for (std::size_t index = 0; index < keys.size(); ++index)
        {
            const int provider = index % providers;
            if (provider != process_rank || (generation == 2 && index == 3))
            {
                continue;
            }
            RI::Tensor<T> tensor(shape);
            const std::size_t count = shape.get_shape_all();
            for (std::size_t element = 0; element < count; ++element)
            {
                const double coefficient = 0.07 * (axis + 1) * generation + 0.005 * element;
                tensor.ptr()[element] = value<T>(coefficient);
            }
            result[axis][keys[index].first][keys[index].second] = tensor;
        }
    }
    return result;
}

template <typename T>
std::array<std::array<Map<T>, 3>, 3> materialize_reference(const std::array<Map<T>, 3> &input)
{
    std::array<std::array<Map<T>, 3>, 3> result;
    for (int first = 0; first < 3; ++first)
    {
        for (int second = 0; second < 3; ++second)
        {
            for (std::size_t index = 0; index < keys.size(); ++index)
            {
                const typename Map<T>::const_iterator atom = input[first].find(keys[index].first);
                if (atom == input[first].end())
                {
                    continue;
                }
                const typename Map<T>::mapped_type::const_iterator entry = atom->second.find(keys[index].second);
                if (entry == atom->second.end())
                {
                    continue;
                }
                const T distance = displacements[index][second];
                result[first][second][keys[index].first][keys[index].second] = entry->second * distance;
            }
        }
    }
    return result;
}

template <typename T>
void expect_maps_equal(const Map<T> &expected, const Map<T> &actual)
{
    ASSERT_EQ(expected.size(), actual.size());
    for (const typename Map<T>::value_type &atom : expected)
    {
        const typename Map<T>::const_iterator actual_atom = actual.find(atom.first);
        ASSERT_NE(actual_atom, actual.end());
        ASSERT_EQ(atom.second.size(), actual_atom->second.size());
        for (const typename Map<T>::mapped_type::value_type &entry : atom.second)
        {
            const typename Map<T>::mapped_type::const_iterator actual_entry = actual_atom->second.find(entry.first);
            ASSERT_NE(actual_entry, actual_atom->second.end());
            ASSERT_EQ(entry.second.shape.size(), actual_entry->second.shape.size());
            for (std::size_t axis = 0; axis < entry.second.shape.size(); ++axis)
            {
                ASSERT_EQ(entry.second.shape[axis], actual_entry->second.shape[axis]);
            }
            const std::size_t count = entry.second.shape.get_shape_all();
            for (std::size_t element = 0; element < count; ++element)
            {
                const double error = std::abs(entry.second.ptr()[element] - actual_entry->second.ptr()[element]);
                EXPECT_LE(error, 1e-12);
            }
        }
    }
}

template <typename T>
void install_electronic_inputs(Engine<T> &engine)
{
    Map<T> cs;
    Map<T> vs;
    Map<T> ds;
    if (process_rank == 0)
    {
        for (int left = 0; left < 2; ++left)
        {
            for (int right = 0; right < 2; ++right)
            {
                for (int image = 0; image < 2; ++image)
                {
                    const Exx_Stress::AtomCell key{right, {image, 0, 0}};
                    RI::Tensor<T> c({2, 2, 2});
                    RI::Tensor<T> v({2, 2});
                    RI::Tensor<T> d({2, 2});
                    *c.data = value<T>(0.3);
                    *v.data = value<T>(0.5);
                    *d.data = value<T>(0.2);
                    cs[left][key] = c;
                    vs[left][key] = v;
                    ds[left][key] = d;
                }
            }
        }
    }
    engine.set_Cs(cs, 0.0);
    engine.set_Vs(vs, 0.0);
    engine.set_Ds(ds, 0.0);
}

template <typename T>
void compare_registration()
{
    Engine<T> reference;
    Engine<T> candidate;
    initialize(reference);
    initialize(candidate);
    install_electronic_inputs(reference);
    install_electronic_inputs(candidate);
    const RI::Shape_Vector c_shape{2, 2, 2};
    const RI::Shape_Vector v_shape{2, 2};
    for (int generation = 1; generation <= 2; ++generation)
    {
        const std::array<Map<T>, 3> dc = derivatives<T>(c_shape, generation);
        const std::array<Map<T>, 3> dv = derivatives<T>(v_shape, generation);
        const std::array<std::array<Map<T>, 3>, 3> dcr = materialize_reference(dc);
        const std::array<std::array<Map<T>, 3>, 3> dvr = materialize_reference(dv);
        // Some image contributions are individually below this threshold but
        // survive only after image folding and inter-rank accumulation.
        const double threshold = 0.5;
        reference.set_dCRs(dcr, threshold);
        reference.set_dVRs(dvr, threshold);
        Exx_Stress::set_dCRs(candidate, dc, positions, lattice, threshold);
        Exx_Stress::set_dVRs(candidate, dv, positions, lattice, threshold);
        EXPECT_TRUE(candidate.flag_finish.dCRs);
        EXPECT_TRUE(candidate.flag_finish.dVRs);
        EXPECT_EQ(reference.lri.data_ab_name, candidate.lri.data_ab_name);
        ASSERT_EQ(reference.lri.data_pool.size(), candidate.lri.data_pool.size());
        for (const typename std::map<std::string, RI::Data_Pack<int, Cell, T>>::value_type &pack :
            reference.lri.data_pool)
        {
            SCOPED_TRACE(pack.first);
            const RI::Data_Pack<int, Cell, T> &actual = candidate.lri.data_pool.at(pack.first);
            expect_maps_equal(pack.second.Ds_ab, actual.Ds_ab);
            EXPECT_EQ(pack.second.index_Ds_ab, actual.index_Ds_ab);
        }
        // Read the installed tensors through the unchanged LibRI contraction.
        reference.cal_stress();
        candidate.cal_stress();
        double stress_norm = 0.0;
        for (int index = 0; index < 9; ++index)
        {
            const T expected = reference.stress.ptr()[index];
            const double error = std::abs(expected - candidate.stress.ptr()[index]);
            const double tolerance = 1e-11 * (1.0 + std::abs(expected));
            EXPECT_LE(error, tolerance);
            stress_norm += std::abs(expected);
        }
        EXPECT_GT(stress_norm, 0.0);
        // Registration must not scale the input derivatives in place.
        const std::array<Map<T>, 3> original = derivatives<T>(c_shape, generation);
        for (int axis = 0; axis < 3; ++axis)
        {
            expect_maps_equal(original[axis], dc[axis]);
        }
    }
    // Clearing a family must replace every old component, not leave stale packs.
    const std::array<Map<T>, 3> empty;
    Exx_Stress::set_dCRs(candidate, empty, positions, lattice, 0.0);
    Exx_Stress::set_dVRs(candidate, empty, positions, lattice, 0.0);
    for (const typename std::map<std::string, RI::Data_Pack<int, Cell, T>>::value_type &pack : candidate.lri.data_pool)
    {
        if (pack.first.find("dCRs_") == 0 || pack.first.find("dVRs_") == 0)
        {
            EXPECT_TRUE(pack.second.Ds_ab.empty());
        }
    }
}
} // namespace

TEST(ExxStress, RealRegistrationAndContraction) { compare_registration<double>(); }

TEST(ExxStress, ComplexRegistrationAndContraction) { compare_registration<std::complex<double>>(); }

TEST(ExxStress, FailedReplacementLeavesFamilyIncomplete)
{
    if (process_count != 1)
    {
        GTEST_SKIP() << "The injected exception must not interrupt inter-rank collectives.";
    }
    Engine<double> engine;
    initialize(engine);
    RI::Tensor<double> tensor({2, 2, 2});
    *tensor.data = 1.0;
    const Exx_Stress::AtomCell key{1, {0, 1, -1}};
    const Map<double> input{{0, {{key, tensor}}}};
    const std::array<Map<double>, 3> axes{{input, input, input}};
    Exx_Stress::set_dCRs(engine, axes, positions, lattice, 0.0);
    int visited = 0;
    engine.lri.filter_funcs[RI::Label::ab::a] = [&visited](const RI::Tensor<double> &, double)
    {
        ++visited;
        if (visited == 3)
        {
            throw std::runtime_error("injected registration failure");
        }
        return true;
    };
    EXPECT_THROW(Exx_Stress::set_dCRs(engine, axes, positions, lattice, 0.0), std::runtime_error);
    EXPECT_FALSE(engine.flag_finish.dCRs);
    EXPECT_EQ(visited, 3);
}

TEST(ExxStress, ReleasesRejectedComponentBeforeBuildingNext)
{
    if (process_count != 1)
    {
        GTEST_SKIP() << "The ownership observer needs the serial no-copy registration path.";
    }
    Engine<double> engine;
    initialize(engine);
    RI::Tensor<double> tensor({2, 2, 2});
    *tensor.data = 1.0;
    const Exx_Stress::AtomCell key{1, {0, 1, -1}};
    const Map<double> input{{0, {{key, tensor}}}};
    const std::array<Map<double>, 3> axes{{input, input, input}};
    std::vector<std::weak_ptr<std::valarray<double>>> observed;
    const std::function<bool(const RI::Tensor<double> &, double)> reject = [&observed](
                                                                               const RI::Tensor<double> &block, double)
    {
        std::size_t alive = 0;
        bool seen = false;
        for (const std::weak_ptr<std::valarray<double>> &previous : observed)
        {
            const std::shared_ptr<std::valarray<double>> owner = previous.lock();
            if (owner)
            {
                ++alive;
                seen = seen || owner == block.data;
            }
        }
        if (!seen)
        {
            EXPECT_EQ(alive, 0U);
            observed.push_back(block.data);
        }
        return false;
    };
    engine.lri.filter_funcs[RI::Label::ab::a] = reject;
    engine.lri.filter_funcs[RI::Label::ab::b] = reject;
    Exx_Stress::set_dCRs(engine, axes, positions, lattice, 0.0);
    EXPECT_EQ(observed.size(), 9U);
    for (const std::weak_ptr<std::valarray<double>> &previous : observed)
    {
        EXPECT_TRUE(previous.expired());
    }
}

int main(int argc, char **argv)
{
    int threads = 1;
    Parallel_Global::read_pal_param(argc, argv, process_count, threads, process_rank);
    POOL_WORLD = MPI_COMM_NULL;
    KP_WORLD = MPI_COMM_NULL;
    INT_BGROUP = MPI_COMM_NULL;
    BP_WORLD = MPI_COMM_NULL;
    GRID_WORLD = MPI_COMM_NULL;
    DIAG_WORLD = MPI_COMM_NULL;
    ::testing::InitGoogleTest(&argc, argv);
    const int result = RUN_ALL_TESTS();
    Parallel_Global::finalize_mpi();
    return result;
}
