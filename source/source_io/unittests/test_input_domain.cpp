#include "source_io/module_parameter/input_domain.h"
#include "source_io/module_parameter/input_parameter.h"

#include <gtest/gtest.h>
#include <stdexcept>

TEST(InputDomain, UndeclaredDomainKeepsLegacyValidation)
{
    const ModuleIO::InputDomain domain;
    const ModuleIO::InputValues input;
    EXPECT_TRUE(domain.empty());
    EXPECT_TRUE(domain.format_choices().empty());
    EXPECT_TRUE(domain.validate_explicit("legacy", {"any", "tokens"}).empty());
    EXPECT_TRUE(domain.validate_resolved("legacy", input).empty());
}

TEST(InputDomain, RejectsInvalidSchema)
{
    ModuleIO::InputDomain domain;
    EXPECT_THROW(domain.set_choices({}), std::invalid_argument);
    EXPECT_THROW(domain.set_choices({"1", "2", "1"}), std::invalid_argument);
    domain.set_choices({"1"});
    EXPECT_THROW(domain.validate_schema("unbound", {}), std::invalid_argument);
}

TEST(InputDomain, ParsesCompleteScalarIntegers)
{
    ModuleIO::InputDomain domain;
    domain.bind(ModuleIO::AvailabilityValueKind::Integer, [](const Parameter&) { return ModuleIO::InputValue(1); });
    domain.set_choices({"1", "2", "4"});
    for (const std::string token : {"1", "2", "4", "+2", "02"})
    {
        EXPECT_TRUE(domain.validate_explicit("nspin", {token}).empty()) << token;
    }
    for (const std::vector<std::string> tokens : {
             std::vector<std::string>{}, {""}, {"3"}, {"-1"}, {"2abc"}, {"2.0"}, {"2e0"},
             {"999999999999999999999999"}, {"2", "4"}})
    {
        const std::string error = domain.validate_explicit("nspin", tokens);
        EXPECT_NE(error.find("INPUT requirement not satisfied for 'nspin'"), std::string::npos);
        EXPECT_NE(error.find("Expected one Integer from {1, 2, 4}"), std::string::npos);
        EXPECT_NE(error.find("input-main.html#nspin"), std::string::npos);
    }
}

TEST(InputDomain, ValuesAreReadFromTypedBindingWithoutMutation)
{
    Input_para input;
    ModuleIO::InputDomain domain;
    domain.bind(ModuleIO::AvailabilityValueKind::Integer, [&input](const Parameter&) { return ModuleIO::InputValue(input.gga_grad); });
    domain.set_choices({"-1", "0", "2"});
    const ModuleIO::InputDomain copy = domain;
    for (const int value : {-1, 0, 2})
    {
        input.gga_grad = value;
        EXPECT_TRUE(copy.validate_resolved("gga_grad", {{"gga_grad", ModuleIO::InputValue(input.gga_grad)}}).empty());
        EXPECT_EQ(input.gga_grad, value);
    }
    input.gga_grad = 1;
    const std::string error = copy.validate_resolved("gga_grad", {{"gga_grad", ModuleIO::InputValue(input.gga_grad)}});
    EXPECT_NE(error.find("gga_grad = 1 (resolved)"), std::string::npos);
    EXPECT_NE(error.find("input-main.html#gga-grad"), std::string::npos);
    EXPECT_EQ(input.gga_grad, 1);
    EXPECT_EQ(copy.choices(), (std::vector<std::string>{"-1", "0", "2"}));
    EXPECT_EQ(copy.format_choices(), "-1, 0, 2");
}

TEST(InputDomain, NumericBoundsAndNonfiniteValues)
{
    ModuleIO::InputDomain domain;
    domain.bind(ModuleIO::AvailabilityValueKind::Real, [](const Parameter&) { return ModuleIO::InputValue(0.5); });
    domain.set_rule("value>=0 and value<1");
    for (const std::string token : {"0", "0.5", "5e-1", "-0"})
    {
        EXPECT_TRUE(domain.validate_explicit("weight", {token}).empty());
    }
    for (const std::string token : {"-0.1", "1", "nan", "inf", "-inf", "1e999", "0.5garbage", "null"})
    {
        EXPECT_FALSE(domain.validate_explicit("weight", {token}).empty()) << token;
    }
}

TEST(InputDomain, BooleanAliasesAndExactCardinality)
{
    ModuleIO::InputDomain domain;
    domain.bind(ModuleIO::AvailabilityValueKind::Boolean, [](const Parameter&) { return ModuleIO::InputValue(false); });
    domain.scalar();
    for (const std::string token : {"true", "FALSE", "0", "1", "Y", "n", "on", "off", ".true.", ".FALSE."})
    {
        EXPECT_TRUE(domain.validate_explicit("flag", {token}).empty());
    }
    EXPECT_FALSE(domain.validate_explicit("flag", {"2"}).empty());
    EXPECT_FALSE(domain.validate_explicit("flag", {"true", "false"}).empty());
}

TEST(InputDomain, SharedConditionsAndDependencyDiagnostics)
{
    const ModuleIO::InputValues values = {
        {"nspin", ModuleIO::InputValue(2)}, {"noncolin", ModuleIO::InputValue(true)},
        {"basis_type", ModuleIO::InputValue(std::string("pw"))},
        {"directions", ModuleIO::InputValue(std::vector<int>{0, 2})},
        {"threshold", ModuleIO::InputValue(0.5)}};
    for (const std::string predicate : {"nspin in [1, 2, 4]", "threshold>0 and threshold<=0.5",
                                       "basis_type!=lcao", "directions contains 2",
                                       "nspin==4 or noncolin==true"})
    {
        const auto expression = ModuleIO::parse_availability(predicate);
        EXPECT_TRUE(ModuleIO::evaluate_input_condition(expression, values)) << predicate;
    }
    ModuleIO::InputDomain domain;
    domain.add_requirement("noncolin==true", "nspin==4");
    const auto error = domain.validate_requirements("nspin", values);
    EXPECT_NE(error.find("noncolin = true (resolved)"), std::string::npos);
    EXPECT_NE(error.find("nspin = 2 (resolved)"), std::string::npos);
    EXPECT_NE(error.find("nspin = 4"), std::string::npos);
    EXPECT_NE(error.find("input-main.html#nspin"), std::string::npos);
    EXPECT_THROW(domain.validate_schema("nspin", {}), std::invalid_argument);
}

TEST(InputDomain, InternalUnsetValueIsNotAPublicChoice)
{
    ModuleIO::InputDomain domain;
    domain.bind(ModuleIO::AvailabilityValueKind::Integer, [](const Parameter&) { return ModuleIO::InputValue(1); });
    domain.set_choices({"1", "2"});
    EXPECT_FALSE(domain.validate_explicit("criterion", {"-1"}).empty());
    const ModuleIO::InputValues unset = {{"criterion", ModuleIO::InputValue(-1)}};
    const ModuleIO::InputValues resolved = {{"criterion", ModuleIO::InputValue(2)}};
    EXPECT_FALSE(domain.validate_resolved("criterion", unset).empty());
    EXPECT_TRUE(domain.validate_resolved("criterion", resolved).empty());
}

TEST(InputDomain, RejectsNonfiniteRuleLiteralsAndVectorScalarComparisons)
{
    ModuleIO::InputDomain domain;
    domain.add_requirement("threshold>nan", "flag==true");
    const std::map<std::string, ModuleIO::AvailabilityValueKind> types = {
        {"threshold", ModuleIO::AvailabilityValueKind::Real},
        {"flag", ModuleIO::AvailabilityValueKind::Boolean},
        {"axes", ModuleIO::AvailabilityValueKind::IntegerVector}};
    EXPECT_THROW(domain.validate_schema("bad_threshold", types), std::invalid_argument);
    ModuleIO::InputDomain vector_domain;
    vector_domain.add_requirement("axes==1", "flag==true");
    EXPECT_THROW(vector_domain.validate_schema("bad_vector", types), std::invalid_argument);
}

TEST(InputDomain, RuleDiagnosticNeedsNoCaseSpecificProse)
{
    ModuleIO::InputDomain domain;
    domain.add_requirement("calculation==md", "cal_force==true");
    const ModuleIO::InputValues values = {
        {"calculation", ModuleIO::InputValue(std::string("md"))},
        {"cal_force", ModuleIO::InputValue(false)}};
    const ModuleIO::InputRequests requests = {{"calculation", "md"}, {"cal_force", "0"}};
    const std::string error = domain.validate_requirements("calculation", values, requests);
    const std::string expected =
        "ERROR: INPUT requirement not satisfied for 'calculation'.\n\n"
        "When calculation = md, the following is required:\n"
        "  cal_force = true\n\n"
        "Current settings:\n"
        "  calculation = md (explicitly set in INPUT)\n"
        "  cal_force = 0 (explicitly set in INPUT)\n\n"
        "Documentation:\n"
        "  https://abacus.deepmodeling.com/en/latest/advanced/input_files/input-main.html#calculation\n"
        "  https://abacus.deepmodeling.com/en/latest/advanced/input_files/input-main.html#cal-force\n";
    EXPECT_EQ(error, expected);

    // General requirements need not bind their owner to a scalar value.
    // Only referenced values present in the snapshot should be displayed.
    const std::string unbound = domain.validate_requirements("task", values, requests);
    EXPECT_NE(unbound.find("When calculation = md, the following is required:\n  cal_force = true"), std::string::npos);
    EXPECT_NE(unbound.find("calculation = md (explicitly set in INPUT)"), std::string::npos);
    EXPECT_NE(unbound.find("cal_force = 0 (explicitly set in INPUT)"), std::string::npos);
    EXPECT_EQ(unbound.find("task ="), std::string::npos);
}

TEST(InputDomain, RequirementTemplatePreservesNestedActivation)
{
    ModuleIO::InputDomain domain;
    domain.add_requirement("calculation==md and (esolver_type in [lj, dp] or md_type in [msst, npt])",
                           "cal_stress==true");
    ModuleIO::InputValues values = {
        {"calculation", ModuleIO::InputValue(std::string("md"))},
        {"esolver_type", ModuleIO::InputValue(std::string("dp"))},
        {"md_type", ModuleIO::InputValue(std::string("nve"))},
        {"cal_stress", ModuleIO::InputValue(false)}};
    const std::string error = domain.validate_requirements("calculation", values);
    const std::string explanation =
        "When calculation = md and (esolver_type in [lj, dp] or md_type in [msst, npt]), "
        "the following is required:\n  cal_stress = true";
    EXPECT_NE(error.find(explanation), std::string::npos) << error;
    EXPECT_EQ(error.find("omit"), std::string::npos);
    // Both alternatives independently activate the requirement.
    values["esolver_type"] = ModuleIO::InputValue(std::string("ksdft"));
    EXPECT_TRUE(domain.validate_requirements("calculation", values).empty());
    values["md_type"] = ModuleIO::InputValue(std::string("npt"));
    EXPECT_FALSE(domain.validate_requirements("calculation", values).empty());
    values["cal_stress"] = ModuleIO::InputValue(true);
    EXPECT_TRUE(domain.validate_requirements("calculation", values).empty());
}

TEST(InputDomain, RequirementTemplatePreservesLiteralsAndAlternatives)
{
    ModuleIO::InputDomain domain;
    domain.add_requirement("selector==\"x==y\"", "(cal_force==true and cal_stress==true) or nspin==4");
    ModuleIO::InputValues values = {
        {"selector", ModuleIO::InputValue(std::string("x==y"))},
        {"cal_force", ModuleIO::InputValue(true)},
        {"cal_stress", ModuleIO::InputValue(false)},
        {"nspin", ModuleIO::InputValue(2)}};
    const std::string error = domain.validate_requirements("nspin", values);
    const std::string explanation =
        "When selector = \"x==y\", the following is required:\n"
        "  (cal_force = true and cal_stress = true) or nspin = 4";
    EXPECT_NE(error.find(explanation), std::string::npos) << error;
    EXPECT_NE(error.find("nspin = 2 (resolved)"), std::string::npos);
    values["cal_stress"] = ModuleIO::InputValue(true);
    EXPECT_TRUE(domain.validate_requirements("nspin", values).empty());
    values["cal_stress"] = ModuleIO::InputValue(false);
    values["nspin"] = ModuleIO::InputValue(4);
    EXPECT_TRUE(domain.validate_requirements("nspin", values).empty());
}

TEST(InputDomain, RequirementDefaultsUseEqualitiesAndDeclaredAlternatives)
{
    ModuleIO::InputDomain domain;
    domain.require_when("calculation==md", "cal_force==true and cal_stress==true");
    domain.require_when("calculation==md", "symmetry in [0, -1]", {{"symmetry", ModuleIO::InputValue("0")}});
    domain.require_when("calculation==md", "nspin==1 or nspin==2");
    ModuleIO::InputValues values = {
        {"calculation", ModuleIO::InputValue("md")}, {"cal_force", ModuleIO::InputValue(false)},
        {"cal_stress", ModuleIO::InputValue(false)}, {"symmetry", ModuleIO::InputValue("-1")},
        {"nspin", ModuleIO::InputValue(4)}};
    ModuleIO::InputValue resolved;
    const std::vector<ModuleIO::InputRequirement>& rules = domain.requirements();
    ASSERT_TRUE(rules[0].default_for("cal_force", values, resolved));
    EXPECT_EQ(resolved.format(), "true");
    ASSERT_TRUE(rules[0].default_for("cal_stress", values, resolved));
    EXPECT_EQ(resolved.format(), "true");
    EXPECT_FALSE(rules[1].default_for("symmetry", values, resolved));
    values["symmetry"] = ModuleIO::InputValue("1");
    ASSERT_TRUE(rules[1].default_for("symmetry", values, resolved));
    EXPECT_EQ(resolved.format(), "0");
    EXPECT_FALSE(rules[2].default_for("nspin", values, resolved));
    values["calculation"] = ModuleIO::InputValue("scf");
    EXPECT_FALSE(rules[0].default_for("cal_force", values, resolved));
}

TEST(InputDomain, IndexedConditionsUseScalarOperations)
{
    const ModuleIO::InputValues values = {
        {"outputs", ModuleIO::InputValue(std::vector<int>{0, 8})},
        {"weights", ModuleIO::InputValue(std::vector<double>{0.25, 0.75})},
        {"labels", ModuleIO::InputValue(std::vector<std::string>{"up", "down"})}};
    const std::map<std::string, ModuleIO::AvailabilityValueKind> types = {
        {"outputs", ModuleIO::AvailabilityValueKind::IntegerVector},
        {"weights", ModuleIO::AvailabilityValueKind::RealVector},
        {"labels", ModuleIO::AvailabilityValueKind::StringVector}};
    for (const std::string predicate : {"outputs[0] in [0, 2]", "outputs[1]==8",
                                       "weights[1]>0.5", "labels[0]==up", "labels[1]!=up"})
    {
        const ModuleIO::AvailabilityExpr expression = ModuleIO::parse_availability(predicate);
        EXPECT_EQ(expression.to_string(), predicate);
        EXPECT_NO_THROW(ModuleIO::validate_availability_expr("task", expression, types));
        EXPECT_TRUE(ModuleIO::evaluate_input_condition(expression, values));
    }
    const ModuleIO::AvailabilityExpr first = ModuleIO::parse_availability("outputs[0]==8");
    EXPECT_FALSE(ModuleIO::evaluate_input_condition(first, values));
    EXPECT_EQ(ModuleIO::input_references(first), (std::vector<std::string>{"outputs"}));
}

TEST(InputDomain, RejectsInvalidIndexedConditions)
{
    for (const std::string predicate : {"outputs[-1]==0", "outputs[]==0", "outputs[x]==0",
                                       "outputs[0.5]==0", "outputs[0==0", "outputs[00]==0",
                                       "outputs[999999999999999999999]==0"})
    {
        EXPECT_THROW(ModuleIO::parse_availability(predicate), std::invalid_argument) << predicate;
    }
    const std::map<std::string, ModuleIO::AvailabilityValueKind> types = {
        {"calculation", ModuleIO::AvailabilityValueKind::String},
        {"outputs", ModuleIO::AvailabilityValueKind::IntegerVector}};
    for (const std::string predicate : {"calculation[0]==scf", "outputs[0] contains 1", "outputs[0]==bad"})
    {
        ModuleIO::InputDomain domain;
        domain.require_when("", predicate);
        EXPECT_THROW(domain.validate_schema("task", types), std::invalid_argument) << predicate;
    }
}

TEST(InputDomain, IndexedEqualitiesPreserveOtherComponents)
{
    ModuleIO::InputDomain domain;
    domain.require_when("", "outputs[0]==1 and outputs[2]==2 and weights[0]==0.5 and labels[1]==up");
    const ModuleIO::InputValues values = {
        {"outputs", ModuleIO::InputValue(std::vector<int>{0, 11, 0})},
        {"weights", ModuleIO::InputValue(std::vector<double>{0.25, 0.75})},
        {"labels", ModuleIO::InputValue(std::vector<std::string>{"down", "down"})}};
    const ModuleIO::InputRequirement& rule = domain.requirements().front();
    ModuleIO::InputValue resolved;
    ASSERT_TRUE(rule.default_for("outputs", values, resolved));
    EXPECT_EQ(resolved.numbers, (std::vector<double>{1, 11, 2}));
    ASSERT_TRUE(rule.default_for("weights", values, resolved));
    EXPECT_EQ(resolved.numbers, (std::vector<double>{0.5, 0.75}));
    ASSERT_TRUE(rule.default_for("labels", values, resolved));
    EXPECT_EQ(resolved.strings, (std::vector<std::string>{"down", "up"}));
}

TEST(InputDomain, IndexedMembershipDoesNotInventDefaults)
{
    ModuleIO::InputDomain domain;
    domain.add_choice_requirement("calculation", "get_wf", "", "out_dos[0] in [0, 2]");
    const ModuleIO::InputRequirement& rule = domain.requirements().front();
    for (const int choice : {0, 1, 2})
    {
        const ModuleIO::InputValues values = {
            {"calculation", ModuleIO::InputValue("get_wf")},
            {"out_dos", ModuleIO::InputValue(std::vector<int>{choice, 11})}};
        ModuleIO::InputValue resolved;
        EXPECT_FALSE(rule.default_for("out_dos", values, resolved));
        EXPECT_EQ(rule.satisfied(values), choice != 1);
    }
}

TEST(InputDomain, OutOfRangeIndexReportsRequirementWithoutGrowingArray)
{
    ModuleIO::InputDomain domain;
    domain.require_when("", "out_chg[2]==1");
    const ModuleIO::InputValues values = {{"out_chg", ModuleIO::InputValue(std::vector<int>{0, 3})}};
    ModuleIO::InputValue resolved;
    EXPECT_FALSE(domain.requirements().front().default_for("out_chg", values, resolved));
    EXPECT_EQ(resolved.numbers, (std::vector<double>{0, 3}));
    const std::string error = domain.validate_requirements("task", values);
    EXPECT_NE(error.find("The following is required:\n  out_chg[2] = 1"), std::string::npos);
    EXPECT_NE(error.find("input-main.html#out-chg\n"), std::string::npos);
}
