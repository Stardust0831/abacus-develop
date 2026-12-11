#include "source_io/module_parameter/input_default_atomic.h"

#include <gtest/gtest.h>
#include <stdexcept>

TEST(InputAtomicDefaultTest, ElectronCountUsesValenceOrExplicitBaseBeforeAdjustment)
{
    EXPECT_DOUBLE_EQ(ModuleIO::resolve_electron_count(0, 0, 8), 8);
    EXPECT_DOUBLE_EQ(ModuleIO::resolve_electron_count(0, -1, 8), 7);
    EXPECT_DOUBLE_EQ(ModuleIO::resolve_electron_count(5.5, -0.5, 8), 5);
    EXPECT_THROW(ModuleIO::resolve_electron_count(0, -9, 8), std::invalid_argument);
}

TEST(InputAtomicDefaultTest, SpinAndBandHeuristicsUseTypedAtomicFacts)
{
    EXPECT_DOUBLE_EQ(ModuleIO::resolve_spin_imbalance(0, 2, 3), 3);
    EXPECT_DOUBLE_EQ(ModuleIO::resolve_spin_imbalance(-2, 2, 3), -2);
    EXPECT_DOUBLE_EQ(ModuleIO::resolve_spin_imbalance(0, 1, 3), 0);
    const std::string ks = "ksdft";
    const std::string sdft = "sdft";
    const std::string pw = "pw";
    const std::string lcao = "lcao";
    EXPECT_EQ(ModuleIO::resolve_band_count(0, 8, 0, ks, false, 1, pw, 0), 14);
    EXPECT_EQ(ModuleIO::resolve_band_count(0, 8, 0, ks, false, 1, lcao, 10), 10);
    EXPECT_EQ(ModuleIO::resolve_band_count(0, 8, -2, ks, false, 2, pw, 0), 16);
    EXPECT_EQ(ModuleIO::resolve_band_count(0, 8, 0, ks, true, 4, pw, 0), 28);
    EXPECT_EQ(ModuleIO::resolve_band_count(0, 8, 0, sdft, false, 1, pw, 0), 0);
    EXPECT_EQ(ModuleIO::resolve_band_count(7, 8, 0, ks, false, 1, pw, 0), 7);
    // Retain the historical integer-electron heuristic for fractional charge.
    EXPECT_EQ(ModuleIO::resolve_band_count(0, 8.9, 0, ks, false, 1, pw, 0), 14);
    EXPECT_EQ(ModuleIO::resolve_band_count(0, 8.9, 2.3, ks, false, 2, pw, 0), 16);
}

TEST(InputAtomicDefaultTest, AtomicDeclarationStaysPendingUntilFactsAreSupplied)
{
    ModuleIO::DefaultNode electrons;
    electrons.name = "nelec";
    electrons.kind = ModuleIO::AvailabilityValueKind::Real;
    electrons.defaults = ModuleIO::electron_count_default();
    ModuleIO::DefaultNode delta;
    delta.name = "nelec_delta";
    delta.kind = ModuleIO::AvailabilityValueKind::Real;
    const ModuleIO::InputValue neutral(0.0);
    delta.defaults.set(ModuleIO::DefaultStage::Calculation, neutral);
    const std::vector<ModuleIO::DefaultNode> nodes = {electrons, delta};
    const ModuleIO::InputValues supplied;
    ModuleIO::DefaultContext context;
    const ModuleIO::InputValues pending = ModuleIO::resolve_input_defaults(nodes, supplied, context,
                                                                          ModuleIO::DefaultStage::Numerical);
    EXPECT_EQ(pending.at("nelec").format(), "0");
    EXPECT_THROW(ModuleIO::resolve_input_defaults(nodes, supplied, context, ModuleIO::DefaultStage::Atomic),
                 std::exception);
    context.atomic.ready = true;
    context.atomic.valence_electrons = 8;
    const ModuleIO::InputValues complete = ModuleIO::resolve_input_defaults(nodes, supplied, context,
                                                                           ModuleIO::DefaultStage::Atomic);
    EXPECT_EQ(complete.at("nelec").format(), "8");
}
