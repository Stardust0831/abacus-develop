#include "source_io/module_parameter/input_default.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <limits>
#include <stdexcept>

namespace
{
using ModuleIO::DefaultExpression;
using ModuleIO::DefaultNode;
using ModuleIO::DefaultStage;
using ModuleIO::InputValue;
using ModuleIO::InputValues;
using ModuleIO::resolve_input_defaults;

DefaultNode node(const std::string& name, const DefaultStage stage, const InputValue& value)
{
    DefaultNode result;
    result.name = name;
    result.kind = value.kind;
    result.defaults.set(stage, value);
    return result;
}

TEST(InputDefaultTest, ResolvesLayersAndLocalDependenciesIndependentOfRegistrationOrder)
{
    const InputValue choice(2);
    const InputValue zero(0.0);
    const InputValue base(0.4);
    const DefaultNode selector = node("selector", DefaultStage::Calculation, choice);
    DefaultNode first = node("first", DefaultStage::Numerical, zero);
    DefaultNode second = node("second", DefaultStage::Numerical, zero);
    const DefaultExpression selected = DefaultExpression::value(base);
    const DefaultExpression derived = DefaultExpression::scaled("first", 4.0);
    first.defaults.add_case("selector==2", selected);
    second.defaults.set(DefaultStage::Numerical, derived);
    std::vector<DefaultNode> nodes = {second, first, selector};
    const InputValues supplied;
    const InputValues values = resolve_input_defaults(nodes, supplied);
    EXPECT_DOUBLE_EQ(values.at("second").numbers[0], 1.6);
    std::reverse(nodes.begin(), nodes.end());
    const InputValues reversed = resolve_input_defaults(nodes, supplied);
    EXPECT_EQ(values.at("second").format(), reversed.at("second").format());
}

TEST(InputDefaultTest, ExplicitZeroFalseAndNegativeAreFixedRoots)
{
    const InputValue real(2.0);
    const InputValue boolean(true);
    const DefaultNode a = node("a", DefaultStage::Numerical, real);
    const DefaultNode b = node("b", DefaultStage::Calculation, boolean);
    const DefaultNode c = node("c", DefaultStage::Numerical, real);
    const std::vector<DefaultNode> nodes = {a, b, c};
    const InputValues supplied = {{"a", InputValue(0.0)}, {"b", InputValue(false)}, {"c", InputValue(-7.0)}};
    const InputValues values = resolve_input_defaults(nodes, supplied);
    EXPECT_DOUBLE_EQ(values.at("a").numbers[0], 0.0);
    EXPECT_DOUBLE_EQ(values.at("b").numbers[0], 0.0);
    EXPECT_DOUBLE_EQ(values.at("c").numbers[0], -7.0);
}

TEST(InputDefaultTest, PresenceSelectsDependencyDirectionWithoutArtificialCycle)
{
    const InputValue fifty(50.0);
    const InputValue zero(0.0);
    DefaultNode wfc = node("wfc", DefaultStage::Numerical, fifty);
    DefaultNode rho = node("rho", DefaultStage::Numerical, zero);
    const DefaultExpression reverse = DefaultExpression::scaled("rho", 0.25);
    const DefaultExpression forward = DefaultExpression::scaled("wfc", 4.0);
    wfc.defaults.add_supplied_case("rho", reverse);
    rho.defaults.set(DefaultStage::Numerical, forward);
    const std::vector<DefaultNode> nodes = {rho, wfc};
    const InputValues omitted;
    const InputValues defaults = resolve_input_defaults(nodes, omitted);
    EXPECT_DOUBLE_EQ(defaults.at("rho").numbers[0], 200.0);
    const InputValues supplied = {{"rho", InputValue(320.0)}};
    const InputValues values = resolve_input_defaults(nodes, supplied);
    EXPECT_DOUBLE_EQ(values.at("wfc").numbers[0], 80.0);
}

TEST(InputDefaultTest, RequirementsAreResolvedAtTheirTargetBeforeConsumers)
{
    const InputValue one(1);
    const InputValue hundred(100);
    const DefaultNode selector = node("selector", DefaultStage::Method, one);
    DefaultNode target = node("target", DefaultStage::Numerical, hundred);
    DefaultNode consumer = node("consumer", DefaultStage::Numerical, hundred);
    const DefaultExpression reference = DefaultExpression::scaled("target", 1.0);
    consumer.defaults.set(DefaultStage::Numerical, reference);
    ModuleIO::InputRequirement rule;
    rule.when = ModuleIO::parse_availability("selector==1");
    rule.require = ModuleIO::parse_availability("target==2");
    rule.resolve_defaults = true;
    target.defaults.add_requirement("selector", rule, "target", target.kind);
    const std::vector<DefaultNode> nodes = {consumer, target, selector};
    const InputValues supplied;
    const InputValues values = resolve_input_defaults(nodes, supplied);
    EXPECT_DOUBLE_EQ(values.at("consumer").numbers[0], 2.0);
    EXPECT_NE(target.defaults.format().find("required by selector"), std::string::npos);
}

TEST(InputDefaultTest, RejectsConflictingRequirements)
{
    const InputValue one(1);
    DefaultNode target = node("target", DefaultStage::Numerical, one);
    ModuleIO::InputRequirement rule;
    rule.require = ModuleIO::parse_availability("target==2");
    rule.resolve_defaults = true;
    target.defaults.add_requirement("first", rule, "target", target.kind);
    rule.require = ModuleIO::parse_availability("target==3");
    target.defaults.add_requirement("second", rule, "target", target.kind);
    const std::vector<DefaultNode> nodes = {target};
    const InputValues supplied;
    EXPECT_THROW(resolve_input_defaults(nodes, supplied), std::invalid_argument);
}

TEST(InputDefaultTest, RejectsCyclesAndAmbiguousCases)
{
    const InputValue real(1.0);
    DefaultNode a = node("a", DefaultStage::Numerical, real);
    DefaultNode b = node("b", DefaultStage::Numerical, real);
    const DefaultExpression ref_a = DefaultExpression::scaled("a", 1.0);
    const DefaultExpression ref_b = DefaultExpression::scaled("b", 1.0);
    a.defaults.set(DefaultStage::Numerical, ref_b);
    b.defaults.set(DefaultStage::Numerical, ref_a);
    const std::vector<DefaultNode> cycle = {a, b};
    const InputValues supplied;
    EXPECT_THROW(resolve_input_defaults(cycle, supplied), std::invalid_argument);
    b.defaults.set(DefaultStage::Numerical, real);
    const DefaultExpression literal = DefaultExpression::value(real);
    a.defaults.add_case("b>0", literal);
    a.defaults.add_case("b==1", literal);
    const std::vector<DefaultNode> ambiguous = {a, b};
    EXPECT_THROW(resolve_input_defaults(ambiguous, supplied), std::invalid_argument);
}

TEST(InputDefaultTest, RejectsUnknownAndLaterLayerDependencies)
{
    const InputValue real(1.0);
    DefaultNode a = node("a", DefaultStage::Calculation, real);
    const DefaultNode b = node("b", DefaultStage::Numerical, real);
    const DefaultExpression ref = DefaultExpression::scaled("b", 1.0);
    a.defaults.set(DefaultStage::Calculation, ref);
    const InputValues supplied;
    const std::vector<DefaultNode> later = {a, b};
    EXPECT_THROW(resolve_input_defaults(later, supplied), std::invalid_argument);
    const std::vector<DefaultNode> missing = {a};
    EXPECT_THROW(resolve_input_defaults(missing, supplied), std::invalid_argument);
}

TEST(InputDefaultTest, RejectsNonfiniteAndFractionalIntegerResults)
{
    const InputValue integer(3);
    const DefaultNode a = node("a", DefaultStage::Numerical, integer);
    DefaultNode b = node("b", DefaultStage::Numerical, integer);
    const DefaultExpression half = DefaultExpression::scaled("a", 0.5);
    b.defaults.set(DefaultStage::Numerical, half);
    const std::vector<DefaultNode> fractional = {a, b};
    const InputValues supplied;
    EXPECT_THROW(resolve_input_defaults(fractional, supplied), std::invalid_argument);
    const double huge = std::numeric_limits<double>::max();
    const InputValue large(huge);
    DefaultNode x = node("x", DefaultStage::Numerical, large);
    DefaultNode y = node("y", DefaultStage::Numerical, large);
    const DefaultExpression twice = DefaultExpression::scaled("x", 2.0);
    y.defaults.set(DefaultStage::Numerical, twice);
    const std::vector<DefaultNode> overflow = {x, y};
    EXPECT_THROW(resolve_input_defaults(overflow, supplied), std::invalid_argument);
}
TEST(InputDefaultTest, FormulaCouplingAndShortCircuit)
{
    const InputValue timestep(1.0);
    const InputValue count(4);
    DefaultNode md = node("md", DefaultStage::Numerical, timestep);
    DefaultNode td = node("td", DefaultStage::Numerical, timestep);
    const DefaultNode steps = node("steps", DefaultStage::Calculation, count);
    const DefaultExpression forward = DefaultExpression::formula("md / steps");
    const DefaultExpression reverse = DefaultExpression::formula("td * steps");
    td.defaults.set(DefaultStage::Numerical, forward);
    md.defaults.add_supplied_case("td", reverse);
    const std::vector<DefaultNode> nodes = {td, md, steps};
    const InputValues omitted;
    const InputValues defaults = resolve_input_defaults(nodes, omitted);
    EXPECT_DOUBLE_EQ(defaults.at("td").numbers[0], 0.25);
    const InputValues supplied = {{"td", InputValue(0.02)}};
    const InputValues values = resolve_input_defaults(nodes, supplied);
    EXPECT_DOUBLE_EQ(values.at("md").numbers[0], 0.08);
    const DefaultExpression inactive = DefaultExpression::formula("select(steps == 4, 0.5, 1 / 0)");
    td.defaults.set(DefaultStage::Numerical, inactive);
    const std::vector<DefaultNode> guarded = {td, md, steps};
    const InputValues guarded_values = resolve_input_defaults(guarded, omitted);
    EXPECT_DOUBLE_EQ(guarded_values.at("td").numbers[0], 0.5);
}

TEST(InputDefaultTest, TypedStructureContextAndVectorCardinality)
{
    const InputValue empty(std::vector<int>{});
    DefaultNode list = node("list", DefaultStage::Structure, empty);
    const DefaultExpression fill = DefaultExpression::formula("repeat(-1, context_species)");
    const DefaultExpression size = DefaultExpression::formula("context_species");
    list.defaults.set(DefaultStage::Structure, fill);
    list.defaults.shape(size, false);
    const std::vector<DefaultNode> nodes = {list};
    const InputValues omitted;
    ModuleIO::DefaultContext context;
    context.structure_ready = true;
    context.species = 3;
    const InputValues values = resolve_input_defaults(nodes, omitted, context, DefaultStage::Structure);
    EXPECT_EQ(values.at("list").numbers, std::vector<double>({-1, -1, -1}));
    const InputValues supplied = {{"list", InputValue(std::vector<int>{0, -1})}};
    EXPECT_THROW(resolve_input_defaults(nodes, supplied, context, DefaultStage::Structure), std::invalid_argument);
    const InputValues early = resolve_input_defaults(nodes, omitted, context, DefaultStage::Numerical);
    EXPECT_TRUE(early.empty());
}

TEST(InputDefaultTest, AutomaticIsDeclaredAndDoesNotEraseOtherExplicitValues)
{
    const InputValue storage(1);
    DefaultNode processes = node("processes", DefaultStage::Numerical, storage);
    const InputValue automatic(0);
    processes.defaults.automatic(automatic);
    const DefaultExpression actual = DefaultExpression::formula("context_processes");
    processes.defaults.set(DefaultStage::Numerical, actual);
    const std::vector<DefaultNode> nodes = {processes};
    ModuleIO::DefaultContext context;
    context.processes = 8;
    const InputValues supplied = {{"processes", InputValue(0)}};
    const InputValues values = resolve_input_defaults(nodes, supplied, context, DefaultStage::Numerical);
    EXPECT_EQ(values.at("processes").numbers[0], 8);
    const InputValues negative = {{"processes", InputValue(-1)}};
    const InputValues explicit_values = resolve_input_defaults(nodes, negative, context, DefaultStage::Numerical);
    EXPECT_EQ(explicit_values.at("processes").numbers[0], -1);
}
} // namespace
