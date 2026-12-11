#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

#include "gmock/gmock.h"
#include "gtest/gtest.h"
#include "source_base/tool_quit.h"
/************************************************
 *  unit test of read_input_test_item.cpp
 ***********************************************/

/**
 * - Tested Functions:
 *   - Item_test:
 *     - read in specific values for some items
 */
#include "source_io/module_parameter/input_item.h"
#include "source_io/module_parameter/parameter.h"
#define private public
#include "source_io/module_parameter/read_input.h"
#undef private

/// @brief Friend helper to mutate Parameter private members in unit tests.
/// @details Parameter grants friend access to TestParameters so the test can
/// modify input/sys fields of a local Parameter instance without
/// `#define private public`. The class must stay at global scope to match the
/// friend declaration in parameter.h; an anonymous-namespace class would not
/// be the friend.
class TestParameters
{
  public:
    static Input_para& input(Parameter& param) { return param.input; }
    static System_para& sys(Parameter& param) { return param.sys; }
};

class InputTest : public testing::Test
{
  protected:
    void read_item(const ModuleIO::Input_Item& item, Parameter& param)
    {
        if (!item.domain.is_tuple()) { item.read_value(item, param); return; }
        try
        {
            const ModuleIO::InputValue parsed = item.domain.parse_tuple(item.str_values);
            ModuleIO::DefaultNode node;
            node.name = item.label;
            node.kind = item.domain.kind();
            node.defaults.set(ModuleIO::DefaultStage::Calculation, item.defaults.partial());
            node.defaults.partial(item.defaults.partial());
            const std::vector<ModuleIO::DefaultNode> nodes = {node};
            const ModuleIO::InputValues supplied = {{item.label, parsed}};
            const ModuleIO::InputValues result = ModuleIO::resolve_input_defaults(nodes, supplied);
            item.domain.assign(param, result.at(item.label));
        }
        catch (const std::exception& error)
        {
            const std::string tokens = ModuleIO::longstring(item.str_values);
            const std::string diagnostic = ModuleIO::input_diagnostic(item.label, tokens, "supplied", error.what());
            ModuleBase::WARNING_QUIT("ReadInput", diagnostic);
        }
    }

    void read_parameters(ModuleIO::ReadInput& reader, Parameter& param)
    {
        read_input_fixture(reader, param, true);
    }

    void read_input_layers(ModuleIO::ReadInput& reader, Parameter& param)
    {
        // Alias declaration tests may select NPZ on a build without CNPY.
        // Check the real text reader before the separate capability validation.
        read_input_fixture(reader, param, false);
    }

    void read_input_fixture(ModuleIO::ReadInput& reader, Parameter& param, const bool validate_capabilities)
    {
        const std::string filename = testing::TempDir() + "abacus_legacy_alias_INPUT";
        std::ofstream input(filename);
        input << "INPUT_PARAMETERS\nntype 1\nbasis_type " << param.inp.basis_type
              << "\nesolver_type " << param.inp.esolver_type << "\ncalculation ";
        if (param.inp.esolver_type == "tddft") { input << "md\nmd_tfirst 300\n"; }
        else { input << param.inp.calculation << "\n"; }
        for (const std::pair<std::string, ModuleIO::Input_Item>& entry : reader.get_input_lists())
        {
            if (!entry.second.str_values.empty() && entry.first != "ntype" && entry.first != "basis_type"
                && entry.first != "esolver_type" && entry.first != "calculation")
            {
                input << entry.first << " " << ModuleIO::longstring(entry.second.str_values) << "\n";
            }
        }
        input.close();
        param.set_pal_param(0, 1, 1);
        reader.clear();
        reader.check_ntype_flag = false;
        if (validate_capabilities) { reader.read_parameters(param, filename); }
        else { EXPECT_TRUE(reader.read_txt_input(param, filename).empty()); }
        std::remove(filename.c_str());
    }

    void check_item(const ModuleIO::Input_Item& item, const Parameter& param)
    {
        ModuleIO::ReadInput schema(-1);
        ModuleIO::InputValues values;
        for (const std::pair<std::string, ModuleIO::Input_Item>& entry : schema.get_input_lists())
        {
            if (entry.second.domain.bound()) { values[entry.first] = entry.second.domain.value(param); }
        }
        std::string error = item.domain.validate_resolved(item.label, values);
        error += item.domain.validate_requirements(item.label, values);
        if (!error.empty()) { ModuleBase::WARNING_QUIT("ReadInput", error); }
        if (item.check_value) { item.check_value(item, param); }
    }

    std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator find_label(
        const std::string& label,
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>& input_lists)
    {
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = std::find_if(
            input_lists.begin(),
            input_lists.end(),
            [&label](const std::pair<std::string, ModuleIO::Input_Item>& item) { return item.first == label; });
        return it;
    }
};

TEST_F(InputTest, PwOnsiteRequiresDoublePrecision)
{
    ModuleIO::ReadInput readinput(0);
    std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator item
        = find_label("precision", readinput.input_lists);
    ASSERT_NE(item, readinput.input_lists.end());

    Parameter param;
    Input_para& inp = TestParameters::input(param);
    inp.basis_type = "pw";
    inp.esolver_type = "ksdft";
    inp.device = "gpu";
    inp.precision = "single";

    inp.dft_plus_u = 1;
    testing::internal::CaptureStdout();
    EXPECT_EXIT(check_item(item->second, param), ::testing::ExitedWithCode(1), "");
    EXPECT_THAT(testing::internal::GetCapturedStdout(), testing::HasSubstr("PW DFT+U requires precision = double"));

    inp.dft_plus_u = 0;
    inp.sc_mag_switch = true;
    testing::internal::CaptureStdout();
    EXPECT_EXIT(check_item(item->second, param), ::testing::ExitedWithCode(1), "");
    EXPECT_THAT(testing::internal::GetCapturedStdout(), testing::HasSubstr("PW DeltaSpin requires precision = double"));

    inp.esolver_type = "tddft";
    testing::internal::CaptureStdout();
    EXPECT_EXIT(check_item(item->second, param), ::testing::ExitedWithCode(1), "");
    EXPECT_THAT(testing::internal::GetCapturedStdout(),
                testing::HasSubstr("PW RT-TDDFT does not support spin constraints at any precision"));

    inp.sc_mag_switch = false;
    inp.dft_plus_u = 1;
    testing::internal::CaptureStdout();
    EXPECT_EXIT(check_item(item->second, param), ::testing::ExitedWithCode(1), "");
    EXPECT_THAT(testing::internal::GetCapturedStdout(),
                testing::HasSubstr("PW RT-TDDFT does not support DFT+U at any precision"));

    inp.precision = "double";
    inp.dft_plus_u = 1;
    check_item(item->second, param);
    inp.dft_plus_u = 0;
    inp.sc_mag_switch = false;
    inp.precision = "single";
    check_item(item->second, param);
}

TEST_F(InputTest, InvalidExplicitDomainDoesNotReachReaders)
{
    ModuleIO::ReadInput reader(0);
    std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator item
        = find_label("nspin", reader.input_lists);
    ASSERT_NE(item, reader.input_lists.end());
    item->second.str_values = {"3"};
    bool read_called = false;
    item->second.read_value = [&read_called](const ModuleIO::Input_Item&, Parameter& input) {
        read_called = true;
        TestParameters::input(input).nspin = 1;
    };
    reader.readvalue_items.push_back(&item->second);
    Parameter input;
    const std::string error = reader.prepare_input(input);
    EXPECT_THAT(error, testing::HasSubstr("supplied '3'"));
    EXPECT_EQ(input.inp.nspin, 1);
    EXPECT_FALSE(read_called);
}

// Requirement permutations are exercised through read_parameters in
// test_input_domain_reader.cpp (CalculationRequirements and BseRequirements).

TEST_F(InputTest, MdThermoFrequencyUsesOnlyOutName)
{
    ModuleIO::ReadInput reader(0);
    EXPECT_NE(find_label("out_thermo_freq", reader.input_lists), reader.input_lists.end());
    EXPECT_EQ(find_label("md_thermo_freq", reader.input_lists), reader.input_lists.end());

    const std::string filename = testing::TempDir() + "abacus_md_thermo_frequency_INPUT";
    {
        std::ofstream input(filename.c_str());
        input << "INPUT_PARAMETERS\nmd_thermo_freq 2\n";
    }
    Parameter param;
    const std::string error = reader.read_txt_input(param, filename);
    EXPECT_THAT(error, testing::HasSubstr("Unknown INPUT parameter 'md_thermo_freq'"));
    std::remove(filename.c_str());
}

TEST_F(InputTest, MatrixOutputOptionsRejectMalformedTokens)
{
    // These options are read as integer vectors, whose domain skips the
    // whole-token validation of the scalar readers, so prepare_input must
    // reject partial tokens and overflowing values before read_value runs.
    auto prepare = [&](const std::string& label, const std::vector<std::string>& tokens) {
        ModuleIO::ReadInput reader(0);
        Parameter param;
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator item = find_label(label, reader.input_lists);
        if (item == reader.input_lists.end())
        {
            return std::string("missing label ") + label;
        }
        item->second.str_values = tokens;
        reader.readvalue_items.push_back(&item->second);
        return reader.prepare_input(param);
    };

    for (const std::vector<std::string>& tokens : {
             std::vector<std::string>{"1junk"},
             std::vector<std::string>{"1", "6junk"},
             std::vector<std::string>{"1", "6", "7"},
             std::vector<std::string>{"99999999999"}})
    {
        const std::string error = prepare("out_dos", tokens);
        EXPECT_THAT(error, testing::HasSubstr("Invalid INPUT parameter 'out_dos'")) << error;
    }
    for (const std::vector<std::string>& tokens : {
             std::vector<std::string>{"maybe"},
             std::vector<std::string>{"1", "8x"},
             std::vector<std::string>{"1", "8", "9"}})
    {
        const std::string error = prepare("out_mat_xc", tokens);
        EXPECT_THAT(error, testing::HasSubstr("Invalid INPUT parameter 'out_mat_xc'")) << error;
    }

    for (const std::vector<std::string>& tokens : {std::vector<std::string>{"1"},
                                                   std::vector<std::string>{"2"},
                                                   std::vector<std::string>{"1", "4"}})
    {
        const std::string error = prepare("out_dos", tokens);
        EXPECT_THAT(error, testing::Not(testing::HasSubstr("out_dos"))) << error;
    }
    for (const std::vector<std::string>& tokens : {
             std::vector<std::string>{"maybe"},
             std::vector<std::string>{"1", "8junk"},
             std::vector<std::string>{"1", "8", "9"},
             std::vector<std::string>{},
             std::vector<std::string>{"1", "999999999999999999999"}})
    {
        const std::string error = prepare("out_mat_p", tokens);
        EXPECT_THAT(error, testing::HasSubstr("Invalid INPUT parameter 'out_mat_p'")) << error;
    }

    for (const std::vector<std::string>& tokens : {std::vector<std::string>{"true"},
                                                   std::vector<std::string>{"1"},
                                                   std::vector<std::string>{"1", "4"}})
    {
        const std::string xc_error = prepare("out_mat_xc", tokens);
        EXPECT_THAT(xc_error, testing::Not(testing::HasSubstr("out_mat_xc"))) << xc_error;
        const std::string p_error = prepare("out_mat_p", tokens);
        EXPECT_THAT(p_error, testing::Not(testing::HasSubstr("out_mat_p"))) << p_error;
    }
}

TEST_F(InputTest, RelaxMethod)
{
    ModuleIO::ReadInput readinput(0);
    readinput.check_ntype_flag = false;
    Parameter param;
    std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("relax_method", readinput.input_lists);

    EXPECT_EQ(TestParameters::input(param).relax_method, "cg");
    EXPECT_EQ(it->second.type, "String");
    EXPECT_EQ(it->second.default_value, "cg");
    for (const std::string method : {"cg", "cg_trad", "bfgs", "bfgs_trad", "sd", "cg_bfgs", "lbfgs"})
    {
        it->second.str_values = {method};
        read_item(it->second, param);
        EXPECT_EQ(TestParameters::input(param).relax_method, method);
        EXPECT_EQ(param.inp.uses_simultaneous_relaxation(), method == "cg");
        it->second.final_value.str("");
        it->second.get_final_value(it->second, param);
        EXPECT_EQ(it->second.final_value.str(), method);
    }

    readinput.readvalue_items.push_back(&it->second);
    const std::string previous_method = param.inp.relax_method;
    for (const std::vector<std::string>& invalid : {
             std::vector<std::string>{},
             std::vector<std::string>{"none"},
             std::vector<std::string>{"cg", "1"},
             std::vector<std::string>{"cg", "2"},
             std::vector<std::string>{"bfgs", "1"},
             std::vector<std::string>{"bfgs", "2"},
             std::vector<std::string>{"sd", "1"},
             std::vector<std::string>{"cg_trad", "1"},
             std::vector<std::string>{"cg", "2", "extra"}})
    {
        it->second.str_values = invalid;
        const std::string error = readinput.prepare_input(param);
        EXPECT_THAT(error, testing::HasSubstr("Invalid INPUT parameter 'relax_method'"));
        EXPECT_THAT(error, testing::HasSubstr("Expected one String from {cg, cg_trad, bfgs, bfgs_trad, sd, cg_bfgs, lbfgs}"));
        EXPECT_THAT(error, testing::HasSubstr("input-main.html#relax-method"));
        EXPECT_EQ(param.inp.relax_method, previous_method);
    }
    EXPECT_EQ(find_label("relax_new", readinput.input_lists), readinput.input_lists.end());
}

TEST_F(InputTest, PccSelectionAndUnsupportedCombinations)
{
    ModuleIO::ReadInput readinput(0);
    Parameter param;
    Input_para& input = TestParameters::input(param);
    input.device = "cpu";
    input.esolver_type = "ksdft";
    input.basis_type = "pw";
    input.calculation = "scf";
    std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("assume_isolated", readinput.input_lists);
    ASSERT_NE(it, readinput.input_lists.end());
    it->second.str_values = {"pcc_0d"};
    read_item(it->second, param);
    EXPECT_EQ(input.assume_isolated, "pcc_0d");
    check_item(it->second, param);
    input.basis_type = "lcao";
    input.calculation = "relax";
    check_item(it->second, param);
    input.imp_sol = 1;
    EXPECT_EXIT(check_item(it->second, param), testing::ExitedWithCode(1), "");
    input.imp_sol = 2;
    input.calculation = "scf";
    input.cal_force = false;
    check_item(it->second, param);
    input.assume_isolated = "pcc_2d";
    check_item(it->second, param);
    input.imp_sol = 0;
    input.assume_isolated = "pcc_0d";
    const Input_para valid = input;

    input.nspin = 4;
    EXPECT_EXIT(check_item(it->second, param), testing::ExitedWithCode(1), "");
    input = valid;
    input.device = "gpu";
    EXPECT_EXIT(check_item(it->second, param), testing::ExitedWithCode(1), "");
    input = valid;
    input.cal_stress = true;
    EXPECT_EXIT(check_item(it->second, param), testing::ExitedWithCode(1), "");
    input = valid;
    input.calculation = "cell-relax";
    EXPECT_EXIT(check_item(it->second, param), testing::ExitedWithCode(1), "");
    input = valid;
    input.assume_isolated = "pcc_2d";
    check_item(it->second, param);
    std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator axis = find_label("pcc_2d_axis", readinput.input_lists);
    ASSERT_NE(axis, readinput.input_lists.end());
    for (int value = 0; value < 3; ++value)
    {
        input.pcc_2d_axis = value;
        check_item(axis->second, param);
    }
    input.pcc_2d_axis = 3;
    EXPECT_EXIT(check_item(axis->second, param), testing::ExitedWithCode(1), "");
    input.assume_isolated = "pcc_invalid";
    EXPECT_EXIT(check_item(it->second, param), testing::ExitedWithCode(1), "");
}

TEST_F(InputTest, RejectInvalidMemSaver)
{
    const std::string filename = testing::TempDir() + "abacus_invalid_mem_saver_INPUT";
    for (const std::string calculation : {"scf", "relax", "nscf"})
    {
        for (const int value : {-1, 1, 2})
        {
            if (calculation == "nscf" && value == 1)
            {
                continue;
            }
            SCOPED_TRACE(calculation);
            SCOPED_TRACE(value);
            {
                std::ofstream input(filename.c_str());
                input << "INPUT_PARAMETERS\ncalculation " << calculation << "\nmem_saver " << value << "\n";
            }
            ModuleIO::ReadInput reader(0);
            reader.check_ntype_flag = false;
            Parameter param;
            testing::internal::CaptureStdout();
            EXPECT_EXIT(reader.read_parameters(param, filename), testing::ExitedWithCode(1), "");
            const std::string diagnostic = testing::internal::GetCapturedStdout();
            const std::string invalid_value = "Invalid INPUT parameter 'mem_saver'";
            EXPECT_THAT(diagnostic, testing::HasSubstr(invalid_value));
            EXPECT_THAT(diagnostic, testing::HasSubstr("input-main.html#mem-saver"));
            if (value == 1)
            {
                EXPECT_THAT(diagnostic, testing::HasSubstr("mem_saver=1"));
                const std::string invalid_mode = "calculation=" + calculation;
                EXPECT_THAT(diagnostic, testing::HasSubstr(invalid_mode));
                EXPECT_THAT(diagnostic, testing::HasSubstr("Requires mem_saver==0"));
            }
            else
            {
                const std::string supplied = "supplied '" + std::to_string(value) + "'";
                EXPECT_THAT(diagnostic, testing::HasSubstr(supplied));
                EXPECT_THAT(diagnostic, testing::HasSubstr("from {0, 1}"));
            }
            EXPECT_EQ(std::remove(filename.c_str()), 0);
        }
    }
}

TEST_F(InputTest, AcceptSupportedMemSaverInputs)
{
    const std::string filename = testing::TempDir() + "abacus_valid_mem_saver_INPUT";
    for (const std::string parameters : {"",
                                         "mem_saver 0\n",
                                         "calculation relax\nmem_saver 0\n",
                                         "calculation nscf\nmem_saver 1\n",
                                         "basis_type lcao\ncalculation nscf\nmem_saver 1\n"})
    {
        SCOPED_TRACE(parameters);
        {
            std::ofstream input(filename.c_str());
            input << "INPUT_PARAMETERS\n" << parameters;
        }
        ModuleIO::ReadInput reader(0);
        reader.check_ntype_flag = false;
        Parameter param;
        reader.read_parameters(param, filename);
        const int expected_value = param.inp.calculation == "nscf" ? 1 : 0;
        EXPECT_EQ(param.inp.mem_saver, expected_value);
        EXPECT_EQ(std::remove(filename.c_str()), 0);
    }
}

TEST_F(InputTest, Item_test)
{
    ModuleIO::ReadInput readinput(0);
    readinput.check_ntype_flag = false;
    Parameter param;

    std::string output = "";

    { // calculation
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("calculation", readinput.input_lists);
        TestParameters::input(param).calculation = "get_pchg";
        TestParameters::input(param).basis_type = "pw";
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));

        TestParameters::input(param).calculation = "gen_bessel";
        TestParameters::input(param).basis_type = "lcao";
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));

        TestParameters::input(param).calculation = "none";
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));

        TestParameters::input(param).calculation = "socket";
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));
    }

    { // socket_driver
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("socket_driver", readinput.input_lists);
        TestParameters::input(param).socket_driver = true;
        TestParameters::input(param).calculation = "nscf";
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));

        TestParameters::input(param).socket_driver = true;
        TestParameters::input(param).calculation = "scf";
        EXPECT_NO_THROW(check_item(it->second, param));
        TestParameters::input(param).socket_driver = false;
    }

    { // esolver_type
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("esolver_type", readinput.input_lists);
        TestParameters::input(param).esolver_type = "none";
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));

        TestParameters::input(param).esolver_type = "dp";
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));

        TestParameters::input(param).esolver_type = "lr";
        TestParameters::input(param).calculation = "scf";
        it = find_label("esolver_type", readinput.input_lists);
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("esolver_type=lr requires calculation=nscf"));
    }
    { // nspin
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("nspin", readinput.input_lists);
        TestParameters::input(param).noncolin = false;
        TestParameters::input(param).nspin = 3;
        output = it->second.domain.validate_resolved(it->first, {{it->first, it->second.domain.value(param)}});
        EXPECT_THAT(output, testing::HasSubstr("Expected one Integer from {1, 2, 4}"));
    }
    { // smearing_method
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("smearing_method", readinput.input_lists);
        TestParameters::input(param).smearing_method = "fix";
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));
    }
    { // kspacing
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("kspacing", readinput.input_lists);
        it->second.str_values = {"1"};
        read_item(it->second, param);
        EXPECT_EQ(TestParameters::input(param).kspacing[0], 1);
        EXPECT_EQ(TestParameters::input(param).kspacing[1], 1);
        EXPECT_EQ(TestParameters::input(param).kspacing[2], 1);
        it->second.str_values = {"1", "2"};
        testing::internal::CaptureStdout();
        EXPECT_EXIT(read_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));

        TestParameters::input(param).kspacing = {0, -1, 1};
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));

        TestParameters::input(param).kspacing = {0, 1, 2};
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));
    }
    { // nbands
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("nbands", readinput.input_lists);
        TestParameters::input(param).nbands = -1;
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));
    }

    { // nelec
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("nelec", readinput.input_lists);
        TestParameters::input(param).nelec = -1;
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));

        TestParameters::input(param).nelec = 100;
        TestParameters::input(param).nbands = 5;
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));
    }
    { // bndpar
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("bndpar", readinput.input_lists);
        TestParameters::input(param).esolver_type = "sdft";
        TestParameters::input(param).bndpar = 1;
        EXPECT_NO_THROW(check_item(it->second, param));
    }
    { // dft_plus_dmft
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("dft_plus_dmft", readinput.input_lists);
        TestParameters::input(param).basis_type = "pw";
        TestParameters::input(param).dft_plus_dmft = true;
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));
    }
    { // mem_saver
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("mem_saver", readinput.input_lists);
        TestParameters::input(param).mem_saver = 1;
        it->second.str_values = {"1"};
        TestParameters::input(param).calculation = "scf";
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");

        TestParameters::input(param).calculation = "relax";
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        EXPECT_EQ(TestParameters::input(param).mem_saver, 1);
    }
    { // gint_precision
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("gint_precision", readinput.input_lists);
        TestParameters::input(param).gint_precision = "invalid";
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));

        TestParameters::input(param).gint_precision = "mix";
        TestParameters::input(param).basis_type = "pw";
        TestParameters::input(param).device = "cpu";
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));
    }



    { // nb2d
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("nb2d", readinput.input_lists);
        TestParameters::input(param).nb2d = -1;
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));
    }




    { // out_pot
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("out_pot", readinput.input_lists);
        TestParameters::input(param).calculation = "scf";
        it->second.str_values = {"1"};
        read_item(it->second, param);
        EXPECT_EQ(TestParameters::input(param).out_pot[0], 1);
        EXPECT_EQ(TestParameters::input(param).out_pot[1], 8);

        it->second.str_values = {"1", "2"};
        read_item(it->second, param);
        EXPECT_EQ(TestParameters::input(param).out_pot[0], 1);
        EXPECT_EQ(TestParameters::input(param).out_pot[1], 2);
    }
    { // out_sol
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("out_sol", readinput.input_lists);
        it->second.str_values = {"1"};
        read_item(it->second, param);
        EXPECT_EQ(TestParameters::input(param).out_sol[0], 1);
        EXPECT_EQ(TestParameters::input(param).out_sol[1], 8);
        it->second.str_values = {"1", "5"};
        read_item(it->second, param);
        EXPECT_EQ(TestParameters::input(param).out_sol[1], 5);

        TestParameters::input(param).imp_sol = 2;
        check_item(it->second, param);
        TestParameters::input(param).imp_sol = 0;
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));
        TestParameters::input(param).imp_sol = 1;
        TestParameters::input(param).out_sol[0] = 2;
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));
        TestParameters::input(param).out_sol[0] = 1;
        TestParameters::input(param).out_sol[1] = 0;
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));
        it->second.str_values = {"x"};
        testing::internal::CaptureStdout();
        EXPECT_EXIT(read_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("Invalid INPUT parameter 'out_sol'"));
        it->second.str_values = {"6junk"};
        testing::internal::CaptureStdout();
        EXPECT_EXIT(read_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("Invalid INPUT parameter 'out_sol'"));
        it->second.str_values = {"1", "8x"};
        testing::internal::CaptureStdout();
        EXPECT_EXIT(read_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("Invalid INPUT parameter 'out_sol'"));
        it->second.str_values = {"1", "8", "3"};
        testing::internal::CaptureStdout();
        EXPECT_EXIT(read_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("Expected token count"));
        TestParameters::input(param).out_sol = {0, 8};
        TestParameters::input(param).imp_sol = 0;
    }

    { // out_ldos
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("out_ldos", readinput.input_lists);
        it->second.str_values = {"1"};
        read_item(it->second, param);
        EXPECT_EQ(TestParameters::input(param).out_ldos[0], 1);
        EXPECT_EQ(TestParameters::input(param).out_ldos[1], 3);

        it->second.str_values = {"2", "2"};
        read_item(it->second, param);
        EXPECT_EQ(TestParameters::input(param).out_ldos[0], 2);
        EXPECT_EQ(TestParameters::input(param).out_ldos[1], 2);

        it->second.str_values = {"1", "2", "3"};
        testing::internal::CaptureStdout();
        EXPECT_EXIT(read_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));

        TestParameters::input(param).out_ldos = {5, 5};
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));
    }
    { // stm_bias
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("stm_bias", readinput.input_lists);
        it->second.str_values = {"2"};
        read_item(it->second, param);
        EXPECT_EQ(TestParameters::input(param).stm_bias[0], 2);
        EXPECT_EQ(TestParameters::input(param).stm_bias[1], 0.1);
        EXPECT_EQ(TestParameters::input(param).stm_bias[2], 1);

        it->second.str_values = {"3", "0.2", "5"};
        read_item(it->second, param);
        EXPECT_EQ(TestParameters::input(param).stm_bias[0], 3);
        EXPECT_EQ(TestParameters::input(param).stm_bias[1], 0.2);
        EXPECT_EQ(TestParameters::input(param).stm_bias[2], 5);

        it->second.str_values = {"1", "2"};
        testing::internal::CaptureStdout();
        EXPECT_EXIT(read_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));

        TestParameters::input(param).stm_bias = {1.0, 0.1, 0.0};
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));

        TestParameters::input(param).stm_bias = {1.0, 0.0, 2.0};
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));
    }
    { // ldos_line
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("ldos_line", readinput.input_lists);
        it->second.str_values = {"1", "2", "3", "4", "5", "6"};
        read_item(it->second, param);
        for (int i = 0; i < 6; ++i)
        {
            EXPECT_EQ(TestParameters::input(param).ldos_line[i], i + 1);
        }
        EXPECT_EQ(TestParameters::input(param).ldos_line[6], 100);

        it->second.str_values = {"2", "3", "4", "5", "6", "7", "200"};
        read_item(it->second, param);
        for (int i = 0; i < 6; ++i)
        {
            EXPECT_EQ(TestParameters::input(param).ldos_line[i], i + 2);
        }
        EXPECT_EQ(TestParameters::input(param).ldos_line[6], 200);

        it->second.str_values = {"1", "2", "3", "4", "5", "6", "7", "8"};
        testing::internal::CaptureStdout();
        EXPECT_EXIT(read_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));

        TestParameters::input(param).ldos_line = {1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 0};
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));
    }

    { // out_proj_band
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("out_proj_band", readinput.input_lists);
        TestParameters::input(param).basis_type = "pw";
        TestParameters::input(param).out_proj_band = true;
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));
    }

    { // nx
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("nx", readinput.input_lists);
        TestParameters::input(param).nx = 1;
        TestParameters::input(param).ny = 0;
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));
    }
    { // ny
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("ny", readinput.input_lists);
        TestParameters::input(param).ny = 1;
        TestParameters::input(param).nz = 0;
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));
    }
    { // nz
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("nz", readinput.input_lists);
        TestParameters::input(param).nz = 1;
        TestParameters::input(param).nx = 0;
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));
    }







    { // fixed_axes
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("fixed_axes", readinput.input_lists);
        TestParameters::input(param).fixed_axes = "shape";
        TestParameters::input(param).relax_method = "cg_trad";
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));

        TestParameters::input(param).fixed_axes = "volume";
        TestParameters::input(param).relax_method = "cg_trad";
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));
    }
    { // fixed_ibrav
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("fixed_ibrav", readinput.input_lists);
        TestParameters::input(param).fixed_ibrav = true;
        TestParameters::input(param).relax_method = "cg_trad";
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));

        TestParameters::input(param).fixed_ibrav = true;
        TestParameters::input(param).latname = "none";
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));
    }
    { // fixed_atoms
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("fixed_atoms", readinput.input_lists);
        TestParameters::input(param).fixed_atoms = true;
        TestParameters::input(param).calculation = "relax";
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));
    }


    { // out_dmk
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("out_dmk", readinput.input_lists);
        it->second.str_values = {"1"};
        read_item(it->second, param);
        EXPECT_EQ(TestParameters::input(param).out_dmk[0], 1);
        EXPECT_EQ(TestParameters::input(param).out_dmk[1], 8);

        it->second.str_values = {"1", "2"};
        read_item(it->second, param);
        EXPECT_EQ(TestParameters::input(param).out_dmk[0], 1);
        EXPECT_EQ(TestParameters::input(param).out_dmk[1], 2);
    }
    { // out_dmr
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("out_dmr", readinput.input_lists);
        it->second.str_values = {"1"};
        read_item(it->second, param);
        EXPECT_EQ(TestParameters::input(param).out_dmr[0], 1);
        EXPECT_EQ(TestParameters::input(param).out_dmr[1], 8);

        it->second.str_values = {"1", "2"};
        read_item(it->second, param);
        EXPECT_EQ(TestParameters::input(param).out_dmr[0], 1);
        EXPECT_EQ(TestParameters::input(param).out_dmr[1], 2);

        it->second.str_values = {"2"};
        read_item(it->second, param);
        EXPECT_EQ(TestParameters::input(param).out_dmr[0], 2);
        EXPECT_EQ(TestParameters::input(param).out_dmr[1], 8);

        it->second.str_values = {"0"};
        read_item(it->second, param);
        EXPECT_EQ(TestParameters::input(param).out_dmr[0], 0);
    }
    { // method_sto
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("method_sto", readinput.input_lists);
        TestParameters::input(param).method_sto = 0;
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));
    }
    { // nbands_sto
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("nbands_sto", readinput.input_lists);
        TestParameters::input(param).esolver_type = "sdft";

        it->second.str_values = {"all"};
        read_item(it->second, param);
        EXPECT_NO_THROW(check_item(it->second, param));
        EXPECT_EQ(TestParameters::input(param).nbands_sto, 0);
        EXPECT_EQ(TestParameters::input(param).esolver_type, "sdft");

        it->second.str_values = {"8"};
        read_item(it->second, param);
        EXPECT_NO_THROW(check_item(it->second, param));
        EXPECT_EQ(TestParameters::input(param).nbands_sto, 8);
        EXPECT_EQ(TestParameters::input(param).esolver_type, "sdft");

        it->second.str_values = {"1000000"};
        read_item(it->second, param);
        EXPECT_NO_THROW(check_item(it->second, param));

        it->second.str_values = {"1000001"};
        read_item(it->second, param);
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));

        it->second.str_values = {"0"};
        read_item(it->second, param);
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));
        EXPECT_EQ(TestParameters::input(param).nbands_sto, 0);
        EXPECT_EQ(TestParameters::input(param).esolver_type, "sdft");

        it->second.str_values = {"-1"};
        TestParameters::input(param).nbands_sto = -1;
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));

        it->second.str_values = {"all"};
        it->second.get_final_value(it->second, param);
        EXPECT_EQ(it->second.final_value.str(), "all");
        it->second.final_value.str("");

        it->second.str_values = {};
        TestParameters::input(param).nbands_sto = 256;
        it->second.get_final_value(it->second, param);
        EXPECT_EQ(it->second.final_value.str(), "256");
    }
    { // basis_type
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("basis_type", readinput.input_lists);
        TestParameters::input(param).basis_type = "gauss";
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));
    }

    { // out_mat_r
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("out_mat_r", readinput.input_lists);
        TestParameters::input(param).out_hsr[0] = 1;
        TestParameters::sys(param).gamma_only_local = true;
        check_item(it->second, param);
        TestParameters::input(param).out_hsr[0] = 3;
        check_item(it->second, param);
        TestParameters::input(param).out_hsr[0] = 0;

        TestParameters::input(param).esolver_type = "lcao";
        TestParameters::input(param).out_mat_r[0] = 1;
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("available"));
        TestParameters::input(param).out_mat_r[0] = 0;
        TestParameters::sys(param).gamma_only_local = false;
    }

    { // out_mat_hs
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("out_mat_hs", readinput.input_lists);
        it->second.str_values = {"1"};
        read_item(it->second, param);
        EXPECT_EQ(TestParameters::input(param).out_mat_hs[0], 1);
        EXPECT_EQ(TestParameters::input(param).out_mat_hs[1], 8);

        it->second.str_values = {"1", "2"};
        read_item(it->second, param);
        EXPECT_EQ(TestParameters::input(param).out_mat_hs[0], 1);
        EXPECT_EQ(TestParameters::input(param).out_mat_hs[1], 2);

    }
    { // out_hsk
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("out_hsk", readinput.input_lists);
        it->second.str_values = {"1", "12"};
        read_item(it->second, param);
        EXPECT_EQ(TestParameters::input(param).out_hsk[0], 1);
        EXPECT_EQ(TestParameters::input(param).out_hsk[1], 12);

        it->second.str_values = {"2", "12"};
        read_item(it->second, param);
        EXPECT_EQ(TestParameters::input(param).out_hsk[0], 2);
        EXPECT_EQ(TestParameters::input(param).out_hsk[1], 12);
        check_item(it->second, param);

        TestParameters::input(param).out_hsk[0] = 3;
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NPZ output is not implemented"));
    }
    { // out_hsr
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("out_hsr", readinput.input_lists);
        it->second.str_values = {"1", "10"};
        read_item(it->second, param);
        EXPECT_EQ(TestParameters::input(param).out_hsr[0], 1);
        EXPECT_EQ(TestParameters::input(param).out_hsr[1], 10);

        it->second.str_values = {"2", "12"};
        read_item(it->second, param);
        EXPECT_EQ(TestParameters::input(param).out_hsr[0], 2);
        EXPECT_EQ(TestParameters::input(param).out_hsr[1], 12);
        check_item(it->second, param);

        TestParameters::input(param).out_hsr[0] = 4;
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("format must be 0, 1, 2, or 3"));

#ifndef __CNPY
        TestParameters::input(param).out_hsr[0] = 3;
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("ENABLE_CNPY"));
#else
        TestParameters::input(param).out_hsr[0] = 3;
        check_item(it->second, param);
#endif
    }
    { // out_hsr_npz
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("out_hsr_npz", readinput.input_lists);
        it->second.str_values = {"1"};
        read_item(it->second, param);
        EXPECT_EQ(TestParameters::input(param).out_hsr_npz, true);
    }
    { // out_dm_npz
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("out_dm_npz", readinput.input_lists);
        it->second.str_values = {"1"};
        read_item(it->second, param);
        EXPECT_EQ(TestParameters::input(param).out_dm_npz_compat, true);
    }
}

TEST_F(InputTest, OutEbandLegacyAlias)
{
    {
        ModuleIO::ReadInput readinput(0);
        Parameter param;
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator legacy = find_label("out_eband_terms", readinput.input_lists);
        legacy->second.str_values = {"1"};
        read_item(legacy->second, param);

        read_parameters(readinput, param);
        EXPECT_TRUE(TestParameters::input(param).out_eband);
    }
    {
        ModuleIO::ReadInput readinput(0);
        Parameter param;
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator primary = find_label("out_eband", readinput.input_lists);
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator legacy = find_label("out_eband_terms", readinput.input_lists);
        primary->second.str_values = {"0"};
        legacy->second.str_values = {"1"};
        read_item(primary->second, param);
        read_item(legacy->second, param);

        read_parameters(readinput, param);
        EXPECT_FALSE(TestParameters::input(param).out_eband);
    }
}

TEST_F(InputTest, TdOutputFrequencyLegacyAlias)
{
    {
        // In RT-TDDFT the legacy key is forwarded to out_freq_ion unchanged.
        ModuleIO::ReadInput readinput(0);
        Parameter param;
        TestParameters::input(param).esolver_type = "tddft";
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator legacy = find_label("out_freq_td", readinput.input_lists);
        legacy->second.str_values = {"5"};
        read_item(legacy->second, param);

        read_parameters(readinput, param);
        EXPECT_EQ(TestParameters::input(param).out_freq_ion, 5);
    }
    {
        // The canonical key wins when both are present.
        ModuleIO::ReadInput readinput(0);
        Parameter param;
        TestParameters::input(param).esolver_type = "tddft";
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator primary = find_label("out_freq_ion", readinput.input_lists);
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator legacy = find_label("out_freq_td", readinput.input_lists);
        primary->second.str_values = {"2"};
        legacy->second.str_values = {"5"};
        read_item(primary->second, param);
        read_item(legacy->second, param);

        read_parameters(readinput, param);
        EXPECT_EQ(TestParameters::input(param).out_freq_ion, 2);
    }
    {
        // Outside RT-TDDFT the legacy key has no effect.
        ModuleIO::ReadInput readinput(0);
        Parameter param;
        TestParameters::input(param).esolver_type = "ksdft";
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator legacy = find_label("out_freq_td", readinput.input_lists);
        legacy->second.str_values = {"5"};
        read_item(legacy->second, param);

        read_parameters(readinput, param);
        EXPECT_EQ(TestParameters::input(param).out_freq_ion, 0);
    }
}

TEST_F(InputTest, DmNpzLegacyAlias)
{
    {
        // The legacy out_dm_npz maps to out_dmr with the npz format (2).
        ModuleIO::ReadInput readinput(0);
        Parameter param;
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator legacy = find_label("out_dm_npz", readinput.input_lists);
        legacy->second.str_values = {"1"};
        read_item(legacy->second, param);

        read_input_layers(readinput, param);
        EXPECT_EQ(TestParameters::input(param).out_dmr[0], 2);
    }
    {
        // The canonical out_dmr wins when both are present.
        ModuleIO::ReadInput readinput(0);
        Parameter param;
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator primary = find_label("out_dmr", readinput.input_lists);
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator legacy = find_label("out_dm_npz", readinput.input_lists);
        primary->second.str_values = {"1", "8"};
        legacy->second.str_values = {"1"};
        read_item(primary->second, param);
        read_item(legacy->second, param);

        read_input_layers(readinput, param);
        EXPECT_EQ(TestParameters::input(param).out_dmr[0], 1);
    }
    {
        // An explicit false out_dm_npz leaves out_dmr off.
        ModuleIO::ReadInput readinput(0);
        Parameter param;
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator legacy = find_label("out_dm_npz", readinput.input_lists);
        legacy->second.str_values = {"0"};
        read_item(legacy->second, param);

        read_input_layers(readinput, param);
        EXPECT_EQ(TestParameters::input(param).out_dmr[0], 0);
    }
}

TEST_F(InputTest, HsOutputAliases)
{
    {
        ModuleIO::ReadInput readinput(0);
        Parameter param;
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator legacy = find_label("out_mat_hs", readinput.input_lists);
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator primary = find_label("out_hsk", readinput.input_lists);
        legacy->second.str_values = {"1", "5"};
        primary->second.str_values = {"0"};
        read_item(legacy->second, param);
        read_item(primary->second, param);

        read_input_layers(readinput, param);
        EXPECT_EQ(TestParameters::input(param).out_hsk[0], 0);
        EXPECT_EQ(TestParameters::input(param).out_hsk[1], 8);
    }
    {
        ModuleIO::ReadInput readinput(0);
        Parameter param;
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator legacy = find_label("out_mat_hs", readinput.input_lists);
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator primary = find_label("out_hsk", readinput.input_lists);
        legacy->second.str_values = {"1", "5"};
        primary->second.str_values = {"0"};
        read_item(primary->second, param);
        read_item(legacy->second, param);

        read_input_layers(readinput, param);
        EXPECT_EQ(TestParameters::input(param).out_hsk[0], 0);
        EXPECT_EQ(TestParameters::input(param).out_hsk[1], 8);
    }
    {
        ModuleIO::ReadInput readinput(0);
        Parameter param;
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator legacy_text = find_label("out_mat_hs2", readinput.input_lists);
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator legacy_npz = find_label("out_hsr_npz", readinput.input_lists);
        legacy_text->second.str_values = {"1", "5"};
        legacy_npz->second.str_values = {"1"};
        read_item(legacy_text->second, param);
        read_item(legacy_npz->second, param);
        read_input_layers(readinput, param);

        EXPECT_EQ(TestParameters::input(param).out_hsr[0], 1);
        EXPECT_EQ(TestParameters::input(param).out_hsr[1], 5);
        EXPECT_TRUE(TestParameters::input(param).out_hsr_npz);
    }
    {
        ModuleIO::ReadInput readinput(0);
        Parameter param;
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator legacy_text = find_label("out_mat_hs2", readinput.input_lists);
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator legacy_npz = find_label("out_hsr_npz", readinput.input_lists);
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator primary = find_label("out_hsr", readinput.input_lists);
        legacy_text->second.str_values = {"1", "5"};
        legacy_npz->second.str_values = {"1"};
        primary->second.str_values = {"1", "12"};
        read_item(legacy_text->second, param);
        read_item(legacy_npz->second, param);
        read_item(primary->second, param);

        read_input_layers(readinput, param);
        EXPECT_EQ(TestParameters::input(param).out_hsr[0], 1);
        EXPECT_EQ(TestParameters::input(param).out_hsr[1], 12);
        EXPECT_TRUE(TestParameters::input(param).out_hsr_npz);
    }
    {
        ModuleIO::ReadInput readinput(0);
        Parameter param;
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator legacy_npz = find_label("out_hsr_npz", readinput.input_lists);
        legacy_npz->second.str_values = {"1"};
        read_item(legacy_npz->second, param);
        read_input_layers(readinput, param);
        EXPECT_EQ(TestParameters::input(param).out_hsr[0], 3);
        EXPECT_EQ(TestParameters::input(param).out_hsr[1], 8);
    }
    {
        ModuleIO::ReadInput readinput(0);
        Parameter param;
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator primary = find_label("out_hsk", readinput.input_lists);
        primary->second.str_values = {"0"};
        read_item(primary->second, param);
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator qo = find_label("qo_switch", readinput.input_lists);
        qo->second.str_values = {"true"};
        EXPECT_EXIT(read_parameters(readinput, param), ::testing::ExitedWithCode(1), "");
    }
}

// The out_mat_h_* keywords are legacy aliases for the canonical k-space names
// (out_mat_tk and out_mat_{vnl,vl,vh,vxc,exx}k). Verify that each alias feeds
// the canonical value and that the canonical name wins when both are present.
TEST_F(InputTest, HkComponentAliases)
{
    // alias alone populates the canonical name
    {
        ModuleIO::ReadInput readinput(0);
        Parameter param;
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator legacy = find_label("out_mat_h_t", readinput.input_lists);
        legacy->second.str_values = {"1", "5"};
        read_item(legacy->second, param);
        read_parameters(readinput, param);
        EXPECT_EQ(TestParameters::input(param).out_mat_tk[0], 1);
        EXPECT_EQ(TestParameters::input(param).out_mat_tk[1], 5);
    }
    // canonical name takes precedence over the alias
    {
        ModuleIO::ReadInput readinput(0);
        Parameter param;
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator legacy = find_label("out_mat_h_t", readinput.input_lists);
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator primary = find_label("out_mat_tk", readinput.input_lists);
        legacy->second.str_values = {"1", "5"};
        primary->second.str_values = {"1", "3"};
        read_item(legacy->second, param);
        read_item(primary->second, param);
        read_parameters(readinput, param);
        EXPECT_EQ(TestParameters::input(param).out_mat_tk[0], 1);
        EXPECT_EQ(TestParameters::input(param).out_mat_tk[1], 3);
    }
    // the five renamed terms: legacy alias -> canonical k-space name
    const std::vector<std::pair<std::string, std::string>> aliases = {
        {"out_mat_h_vnl", "out_mat_vnlk"},
        {"out_mat_h_vl", "out_mat_vlk"},
        {"out_mat_h_vh", "out_mat_vhk"},
        {"out_mat_h_vxc", "out_mat_vxck"},
        {"out_mat_h_exx", "out_mat_exxk"},
    };
    for (const std::pair<std::string, std::string>& pair : aliases)
    {
        SCOPED_TRACE(pair.first);
        ModuleIO::ReadInput readinput(0);
        Parameter param;
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator legacy = find_label(pair.first, readinput.input_lists);
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator primary = find_label(pair.second, readinput.input_lists);
        legacy->second.str_values = {"1", "6"};
        read_item(legacy->second, param);
        read_parameters(readinput, param);
        const Input_para& canon = TestParameters::input(param);
        const std::vector<int>* value = nullptr;
        if (pair.second == "out_mat_vnlk") { value = &canon.out_mat_vnlk; }
        else if (pair.second == "out_mat_vlk") { value = &canon.out_mat_vlk; }
        else if (pair.second == "out_mat_vhk") { value = &canon.out_mat_vhk; }
        else if (pair.second == "out_mat_vxck") { value = &canon.out_mat_vxck; }
        else { value = &canon.out_mat_exxk; }
        EXPECT_EQ((*value)[0], 1);
        EXPECT_EQ((*value)[1], 6);
    }
}




TEST_F(InputTest, Item_test2)
{
    ModuleIO::ReadInput readinput(0);
    readinput.check_ntype_flag = false;
    Parameter param;

    std::string output = "";
    { // out_mat_dh
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("out_mat_dh", readinput.input_lists);
        TestParameters::input(param).out_mat_dh[0] = 1;
        TestParameters::input(param).nspin = 4;
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));
    }
    { // dm_to_rho
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("dm_to_rho", readinput.input_lists);
        TestParameters::input(param).dm_to_rho = true;
        GlobalV::NPROC = 2;
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));

        TestParameters::input(param).dm_to_rho = true;
        TestParameters::input(param).gamma_only = true;
        GlobalV::NPROC = 1;
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));

#ifndef __CNPY
        TestParameters::input(param).dm_to_rho = true;
        GlobalV::NPROC = 1;
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));
#endif
    }
    { // out_wfc_lcao
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("out_wfc_lcao", readinput.input_lists);
        TestParameters::input(param).out_wfc_lcao = -1;
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));

        TestParameters::input(param).out_wfc_lcao = 1;
        TestParameters::input(param).basis_type = "pw";
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));
    }
    { // bx
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("bx", readinput.input_lists);
        TestParameters::input(param).bx = 11;
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));
    }
    { // by
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("by", readinput.input_lists);
        TestParameters::input(param).by = 11;
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));
    }
    { // bz
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("bz", readinput.input_lists);
        TestParameters::input(param).bz = 11;
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));
    }
    { // dip_cor_flag
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("dip_cor_flag", readinput.input_lists);
        TestParameters::input(param).dip_cor_flag = true;
        TestParameters::input(param).efield_flag = false;
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));
    }
    { // efield_dir
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("efield_dir", readinput.input_lists);
        TestParameters::input(param).gate_flag = true;
        TestParameters::input(param).efield_flag = true;
        TestParameters::input(param).dip_cor_flag = false;
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));
    }




    { // vdw_c6_unit
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("vdw_c6_unit", readinput.input_lists);
        TestParameters::input(param).vdw_C6_unit = "test";
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));
    }
    { // vdw_r0_unit
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("vdw_r0_unit", readinput.input_lists);
        TestParameters::input(param).vdw_R0_unit = "test";
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));
    }
    { // vdw_cutoff_type
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("vdw_cutoff_type", readinput.input_lists);
        TestParameters::input(param).vdw_cutoff_type = "test";
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));
    }

    { // vdw_radius_unit
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("vdw_radius_unit", readinput.input_lists);
        TestParameters::input(param).vdw_radius_unit = "test";
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));
    }
    { // vdw_cutoff_width2
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("vdw_cutoff_width2", readinput.input_lists);
        TestParameters::input(param).vdw_cutoff_width2 = -1.0;
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));
    }
    { // vdw_cutoff_width3
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("vdw_cutoff_width3", readinput.input_lists);
        TestParameters::input(param).vdw_cutoff_width3 = -1.0;
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));
    }
    { // vdw_cn_thr
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("vdw_cn_thr", readinput.input_lists);
        TestParameters::input(param).vdw_cn_thr = -1;
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));
    }
    { // vdw_cn_thr_unit
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("vdw_cn_thr_unit", readinput.input_lists);
        TestParameters::input(param).vdw_cn_thr_unit = "test";
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));
    }
    { // vdw_cutoff_period
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("vdw_cutoff_period", readinput.input_lists);
        it->second.str_values = {"1", "1", "1"};
        read_item(it->second, param);
        EXPECT_EQ(TestParameters::input(param).vdw_cutoff_period[0], 1);
        EXPECT_EQ(TestParameters::input(param).vdw_cutoff_period[1], 1);
        EXPECT_EQ(TestParameters::input(param).vdw_cutoff_period[2], 1);

        it->second.str_values = {"1", "1"};
        testing::internal::CaptureStdout();
        EXPECT_EXIT(read_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));

        TestParameters::input(param).vdw_cutoff_period = {-1, 1, 1};
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));
    }



    { // exx_hybrid_step
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("exx_hybrid_step", readinput.input_lists);
        TestParameters::input(param).exx_hybrid_step = -1;
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));
    }



    { // exx_opt_orb_ecut
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("exx_opt_orb_ecut", readinput.input_lists);
        TestParameters::input(param).exx_opt_orb_ecut = -1;
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));
    }
    { // exx_opt_orb_tolerence
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("exx_opt_orb_tolerence", readinput.input_lists);
        TestParameters::input(param).exx_opt_orb_tolerence = -1;
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));
    }
    { // rpa_ccp_rmesh_times
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("rpa_ccp_rmesh_times", readinput.input_lists);
        TestParameters::input(param).rpa_ccp_rmesh_times = 0;
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));
    }
    { // out_librpa_ver
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("out_librpa_ver", readinput.input_lists);
        ASSERT_NE(it, readinput.input_lists.end());
        EXPECT_EQ(TestParameters::input(param).out_librpa_ver, 0);

        it->second.str_values = {"1"};
        read_item(it->second, param);
        EXPECT_EQ(TestParameters::input(param).out_librpa_ver, 1);

        for (const std::string symmetry : {"-1", "0", "1"})
        {
            TestParameters::input(param).symmetry = symmetry;
            check_item(it->second, param);
        }
        TestParameters::input(param).out_librpa_ver = 0;
        check_item(it->second, param);

        TestParameters::input(param).out_librpa_ver = 2;
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));
    }
    { // independent smoothing and radius switches
        const std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator cut_mode_item = find_label("rpa_cut_coulomb", readinput.input_lists);
        const std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator cut_radius_item = find_label("rpa_cut_radius", readinput.input_lists);
        const std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator cut_width_item = find_label("rpa_cut_width", readinput.input_lists);
        ASSERT_NE(cut_mode_item, readinput.input_lists.end());
        ASSERT_NE(cut_radius_item, readinput.input_lists.end());
        ASSERT_NE(cut_width_item, readinput.input_lists.end());
        EXPECT_EQ(TestParameters::input(param).rpa_cut_coulomb, "hard");
        EXPECT_EQ(TestParameters::input(param).rpa_cut_radius, "legacy");
        TestParameters::input(param).rpa_cut_coulomb = "log_erfc";
        TestParameters::input(param).rpa_cut_radius = "inscribed";
        check_item(cut_mode_item->second, param);
        check_item(cut_radius_item->second, param);
        check_item(cut_width_item->second, param);
        TestParameters::input(param).rpa_cut_coulomb = "invalid";
        EXPECT_EXIT(check_item(cut_mode_item->second, param), ::testing::ExitedWithCode(1), "");
        TestParameters::input(param).rpa_cut_radius = "invalid";
        EXPECT_EXIT(check_item(cut_radius_item->second, param), ::testing::ExitedWithCode(1), "");
        TestParameters::input(param).rpa_cut_width = 1.0;
        EXPECT_EXIT(check_item(cut_width_item->second, param), ::testing::ExitedWithCode(1), "");
        TestParameters::input(param).rpa_cut_coulomb = "hard";
        TestParameters::input(param).rpa_cut_radius = "legacy";
        TestParameters::input(param).rpa_cut_width = 1.091868692359;
    }
    { // berry_phase
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("berry_phase", readinput.input_lists);
        TestParameters::input(param).berry_phase = true;
        TestParameters::input(param).basis_type = "pw";
        TestParameters::input(param).calculation = "nscf";
        TestParameters::input(param).gdir = 1;

        TestParameters::input(param).gdir = 0;
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));

        TestParameters::input(param).calculation = "scf";
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));

        TestParameters::input(param).basis_type = "lcao_in_pw";
        TestParameters::input(param).calculation = "nscf";
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
    }
    { // towannier90
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("towannier90", readinput.input_lists);
        TestParameters::input(param).towannier90 = true;
        TestParameters::input(param).calculation = "nscf";
        TestParameters::input(param).nspin = 2;
        TestParameters::input(param).wannier_spin = "none";
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("towannier90"));

        TestParameters::input(param).towannier90 = true;
        TestParameters::input(param).calculation = "scf";
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("towannier90"));
    }

    { // of_ml_gene_data
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("of_ml_gene_data", readinput.input_lists);

        TestParameters::input(param).of_ml_gene_data = true;
        TestParameters::input(param).esolver_type = "ofdft";
        TestParameters::input(param).basis_type = "pw";
        GlobalV::NPROC = 1;
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));

        TestParameters::input(param).of_ml_gene_data = true;
        TestParameters::input(param).esolver_type = "ksdft";
        TestParameters::input(param).basis_type = "lcao";
        GlobalV::NPROC = 1;
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));

        TestParameters::input(param).of_ml_gene_data = true;
        TestParameters::input(param).esolver_type = "ksdft";
        TestParameters::input(param).basis_type = "pw";
        GlobalV::NPROC = 2;
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));
    }



    { // hubbard_u
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("hubbard_u", readinput.input_lists);
        TestParameters::input(param).ntype = 2;
        it->second.str_values = {"1.0", "2.0"};
        TestParameters::sys(param).hubbard_u = {1.0, 2.0};
        check_item(it->second, param);
        TestParameters::input(param).ntype = 3;
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));

        TestParameters::input(param).ntype = 2;
        TestParameters::sys(param).hubbard_u = {1.0, -1.0};
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));
    }
    { // orbital_corr
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("orbital_corr", readinput.input_lists);
        TestParameters::input(param).ntype = 2;
        it->second.str_values = {"1", "2"};
        TestParameters::input(param).l_channel = {1, 2};
        check_item(it->second, param);
        TestParameters::input(param).ntype = 3;
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));

        TestParameters::input(param).ntype = 2;
        TestParameters::input(param).l_channel = {1, 4};
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));
    }

    { // bessel_nao_rcut
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("bessel_nao_rcut", readinput.input_lists);
        TestParameters::input(param).bessel_nao_rcuts = {-1};
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));
    }

    { // bessel_descriptor_rcut
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("bessel_descriptor_rcut", readinput.input_lists);
        TestParameters::input(param).bessel_descriptor_rcut = -1;
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));
    }
    { // sc_mag_switch
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("sc_mag_switch", readinput.input_lists);
        TestParameters::input(param).sc_mag_switch = true;
        // Since sc_mag_switch check is disabled, just call the function without expecting exit
        check_item(it->second, param);
    }
    { // sc_thr
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("sc_thr", readinput.input_lists);
        TestParameters::input(param).sc_thr = -1;
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));
    }
    { // nsc
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("nsc", readinput.input_lists);
        TestParameters::input(param).nsc = 0;
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));
    }
    { // nsc_min
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("nsc_min", readinput.input_lists);
        TestParameters::input(param).nsc_min = 0;
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));
    }
    { // alpha_trial
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("alpha_trial", readinput.input_lists);
        TestParameters::input(param).alpha_trial = -1;
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));
    }
    { // sccut
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("sccut", readinput.input_lists);
        TestParameters::input(param).sccut = -1;
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));
    }
    { // sc_scf_thr
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("sc_scf_thr", readinput.input_lists);
        TestParameters::input(param).sc_scf_thr = -1e-3;
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));
    }
    { // qo_thr
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("qo_thr", readinput.input_lists);
        TestParameters::input(param).qo_thr = 1e-5;
        check_item(it->second, param);
    }


    { // diag_subspace
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it
            = find_label("diag_subspace", readinput.input_lists);
        EXPECT_EQ(it->second.get_availability(), "basis_type==pw and (ks_solver==dav_subspace or ks_solver==lobpcg)");
        ModuleIO::InputValues values;
        const std::string lobpcg = "lobpcg";
        values["ks_solver"] = ModuleIO::InputValue(lobpcg);
        for (const int backend : {0, 2})
        {
            values["diag_subspace"] = ModuleIO::InputValue(backend);
            EXPECT_TRUE(it->second.domain.validate_requirements("diag_subspace", values).empty());
        }
        values["diag_subspace"] = ModuleIO::InputValue(1);
        EXPECT_FALSE(it->second.domain.validate_requirements("diag_subspace", values).empty());
        const std::string davidson = "dav_subspace";
        values["ks_solver"] = ModuleIO::InputValue(davidson);
        EXPECT_TRUE(it->second.domain.validate_requirements("diag_subspace", values).empty());
    }

    { // out_thermo_freq
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it
            = find_label("out_thermo_freq", readinput.input_lists);
        it->second.str_values = {"100"};
        read_item(it->second, param);
        EXPECT_EQ(TestParameters::input(param).mdp.out_thermo_freq, 100);
    }



    { // lj_rule
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("lj_rule", readinput.input_lists);
        TestParameters::input(param).esolver_type = "lj";
        TestParameters::input(param).mdp.lj_rule = 3;
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));
    }
    { // lj_rcut
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("lj_rcut", readinput.input_lists);
        TestParameters::input(param).ntype = 2;
        TestParameters::input(param).esolver_type = "lj";
        it->second.str_values = {"1.0", "2.0"};
        TestParameters::input(param).mdp.lj_rcut = {1.0, 2.0};
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));

        TestParameters::input(param).mdp.lj_rcut = {1.0, 2.0, -1.0};
        it->second.str_values = {"1.0", "2.0", "-1.0"};
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));
    }
    { // lj_epsilon
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("lj_epsilon", readinput.input_lists);
        TestParameters::input(param).ntype = 2;
        TestParameters::input(param).esolver_type = "lj";
        TestParameters::input(param).mdp.lj_epsilon = {1.0};
        it->second.str_values = {"1.0"};
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));
    }
    { // lj_sigma
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("lj_sigma", readinput.input_lists);
        TestParameters::input(param).ntype = 2;
        TestParameters::input(param).esolver_type = "lj";
        TestParameters::input(param).mdp.lj_sigma = {1.0};
        it->second.str_values = {"1.0"};
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("NOTICE"));
    }
    // nocc no longer has a reset_value here: it's resolved from ground-state spin populations
    // after SCF (see esolver_lr.cpp), not at INPUT-parse time.
    { // lr_grad_solver
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("lr_grad_solver", readinput.input_lists);
        for (const std::string solver : { "cg", "lapack" })
        {
            TestParameters::input(param).lr_grad_solver = solver;
            check_item(it->second, param);   // accepted in every build
        }
        TestParameters::input(param).lr_grad_solver = "gmres";
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("lr_grad_solver must be cg, lapack, scalapack or scalapack_chol"));
        for (const std::string solver : { "scalapack", "scalapack_chol" })
        {
            TestParameters::input(param).lr_grad_solver = solver;
#ifdef __MPI
            check_item(it->second, param);
#else
            testing::internal::CaptureStdout();
            EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
            output = testing::internal::GetCapturedStdout();
            EXPECT_THAT(output, testing::HasSubstr("needs an MPI build"));
#endif
        }
        // Removed solver names are rejected independently of MPI/ELPA build options.
        TestParameters::input(param).lr_grad_solver = "elpa";
        testing::internal::CaptureStdout();
        EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr("elpa has been removed"));
    }
}

TEST_F(InputTest, Item_test_out_mat_vec)
{
    ModuleIO::ReadInput readinput(0);
    readinput.check_ntype_flag = false;
    Parameter param;

    { // out_mat_dh
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("out_mat_dh", readinput.input_lists);
        it->second.str_values = {"1"};
        read_item(it->second, param);
        EXPECT_EQ(TestParameters::input(param).out_mat_dh[0], 1);
        EXPECT_EQ(TestParameters::input(param).out_mat_dh[1], 8);

        it->second.str_values = {"1", "12"};
        read_item(it->second, param);
        EXPECT_EQ(TestParameters::input(param).out_mat_dh[0], 1);
        EXPECT_EQ(TestParameters::input(param).out_mat_dh[1], 12);
    }
    { // out_mat_ds
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("out_mat_ds", readinput.input_lists);
        it->second.str_values = {"1"};
        read_item(it->second, param);
        EXPECT_EQ(TestParameters::input(param).out_mat_ds[0], 1);
        EXPECT_EQ(TestParameters::input(param).out_mat_ds[1], 8);

        it->second.str_values = {"1", "10"};
        read_item(it->second, param);
        EXPECT_EQ(TestParameters::input(param).out_mat_ds[0], 1);
        EXPECT_EQ(TestParameters::input(param).out_mat_ds[1], 10);
    }
    { // out_mat_t
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("out_mat_t", readinput.input_lists);
        it->second.str_values = {"1"};
        read_item(it->second, param);
        EXPECT_EQ(TestParameters::input(param).out_mat_t[0], 1);
        EXPECT_EQ(TestParameters::input(param).out_mat_t[1], 8);

        it->second.str_values = {"1", "15"};
        read_item(it->second, param);
        EXPECT_EQ(TestParameters::input(param).out_mat_t[0], 1);
        EXPECT_EQ(TestParameters::input(param).out_mat_t[1], 15);
    }
    { // out_mat_r
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("out_mat_r", readinput.input_lists);
        it->second.str_values = {"1"};
        read_item(it->second, param);
        EXPECT_EQ(TestParameters::input(param).out_mat_r[0], 1);
        EXPECT_EQ(TestParameters::input(param).out_mat_r[1], 8);

        it->second.str_values = {"1", "6"};
        read_item(it->second, param);
        EXPECT_EQ(TestParameters::input(param).out_mat_r[0], 1);
        EXPECT_EQ(TestParameters::input(param).out_mat_r[1], 6);
    }
    { // out_mat_xc
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("out_mat_xc", readinput.input_lists);
        it->second.str_values = {"1"};
        read_item(it->second, param);
        EXPECT_EQ(TestParameters::input(param).out_mat_xc[0], 1);
        EXPECT_EQ(TestParameters::input(param).out_mat_xc[1], 8);

        it->second.str_values = {"1", "10"};
        read_item(it->second, param);
        EXPECT_EQ(TestParameters::input(param).out_mat_xc[0], 1);
        EXPECT_EQ(TestParameters::input(param).out_mat_xc[1], 10);
    }
    { // out_mat_p
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("out_mat_p", readinput.input_lists);
        it->second.str_values = {"1"};
        read_item(it->second, param);
        EXPECT_EQ(TestParameters::input(param).out_mat_p[0], 1);
        EXPECT_EQ(TestParameters::input(param).out_mat_p[1], 8);

        it->second.str_values = {"1", "10"};
        read_item(it->second, param);
        EXPECT_EQ(TestParameters::input(param).out_mat_p[0], 1);
        EXPECT_EQ(TestParameters::input(param).out_mat_p[1], 10);
    }
    { // out_mat_xc2
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("out_mat_xc2", readinput.input_lists);
        it->second.str_values = {"1"};
        read_item(it->second, param);
        EXPECT_EQ(TestParameters::input(param).out_mat_xc2[0], 1);
        EXPECT_EQ(TestParameters::input(param).out_mat_xc2[1], 8);

        it->second.str_values = {"1", "9"};
        read_item(it->second, param);
        EXPECT_EQ(TestParameters::input(param).out_mat_xc2[0], 1);
        EXPECT_EQ(TestParameters::input(param).out_mat_xc2[1], 9);
    }
}

TEST_F(InputTest, OutStru)
{
    ModuleIO::ReadInput readinput(0);
    readinput.check_ntype_flag = false;
    Parameter param;
    std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("out_stru", readinput.input_lists);
    ASSERT_NE(it, readinput.input_lists.end());

    // --- Valid numeric values ---
    {
        it->second.str_values = {"0"};
        read_item(it->second, param);
        EXPECT_EQ(TestParameters::input(param).out_stru[0], 0);
        EXPECT_EQ(TestParameters::input(param).out_stru[1], 1);
    }
    {
        it->second.str_values = {"0", "5"};
        read_item(it->second, param);
        EXPECT_EQ(TestParameters::input(param).out_stru[0], 0);
        EXPECT_EQ(TestParameters::input(param).out_stru[1], 5);
    }
    {
        it->second.str_values = {"1"};
        read_item(it->second, param);
        EXPECT_EQ(TestParameters::input(param).out_stru[0], 1);
        EXPECT_EQ(TestParameters::input(param).out_stru[1], 1);
    }
    {
        it->second.str_values = {"2"};
        read_item(it->second, param);
        EXPECT_EQ(TestParameters::input(param).out_stru[0], 2);
        EXPECT_EQ(TestParameters::input(param).out_stru[1], 1);
    }
    {
        it->second.str_values = {"1", "5"};
        read_item(it->second, param);
        EXPECT_EQ(TestParameters::input(param).out_stru[0], 1);
        EXPECT_EQ(TestParameters::input(param).out_stru[1], 5);
    }
    {
        it->second.str_values = {"1", "0"};
        read_item(it->second, param);
        EXPECT_EQ(TestParameters::input(param).out_stru[1], 0);
        check_item(it->second, param);
    }
    {
        it->second.str_values = {"1", "-1"};
        read_item(it->second, param);
        EXPECT_EQ(TestParameters::input(param).out_stru[1], -1);
    }

    // --- Backward-compatible boolean aliases (true -> 1, false -> 0) ---
    {
        it->second.str_values = {"true"};
        read_item(it->second, param);
        EXPECT_EQ(TestParameters::input(param).out_stru[0], 1);
    }
    {
        it->second.str_values = {"TRUE"};
        read_item(it->second, param);
        EXPECT_EQ(TestParameters::input(param).out_stru[0], 1);
    }
    {
        it->second.str_values = {".true."};
        read_item(it->second, param);
        EXPECT_EQ(TestParameters::input(param).out_stru[0], 1);
    }
    {
        it->second.str_values = {"Yes"};
        read_item(it->second, param);
        EXPECT_EQ(TestParameters::input(param).out_stru[0], 1);
    }
    {
        it->second.str_values = {"false"};
        read_item(it->second, param);
        EXPECT_EQ(TestParameters::input(param).out_stru[0], 0);
    }
    {
        it->second.str_values = {"FALSE"};
        read_item(it->second, param);
        EXPECT_EQ(TestParameters::input(param).out_stru[0], 0);
    }
    {
        it->second.str_values = {".false."};
        read_item(it->second, param);
        EXPECT_EQ(TestParameters::input(param).out_stru[0], 0);
    }
    {
        it->second.str_values = {"No"};
        read_item(it->second, param);
        EXPECT_EQ(TestParameters::input(param).out_stru[0], 0);
    }

    // --- Valid value check_value passes ---
    {
        for (const int v : {0, 1, 2})
        {
            TestParameters::input(param).out_stru[0] = v;
            // Expect no exit / no crash; check_value is a void function that only
            // calls WARNING_QUIT on bad input.
            check_item(it->second, param);
        }
    }

    // Omitted output resolves from calculation even if storage was changed.
    {
        TestParameters::input(param).calculation = "get_wf";
        TestParameters::input(param).basis_type = "lcao";
        TestParameters::input(param).out_stru[0] = 1;
        // str_values is non-empty from previous read_value calls, so
        // item.is_read() is true here.  Clear it to simulate the default path
        // where the user did not specify out_stru in INPUT.
        it->second.str_values.clear();
        read_parameters(readinput, param);
        EXPECT_EQ(TestParameters::input(param).out_stru[0], 0);

        TestParameters::input(param).calculation = "nscf";
        TestParameters::input(param).out_stru[0] = 2;
        read_parameters(readinput, param);
        EXPECT_EQ(TestParameters::input(param).out_stru[0], 0);

        // Relaxation selects the declared structure output.
        TestParameters::input(param).calculation = "cell-relax";
        TestParameters::input(param).out_stru[0] = 1;
        read_parameters(readinput, param);
        EXPECT_EQ(TestParameters::input(param).out_stru[0], 1);
    }

    // Explicit output is preserved for an offlist calculation.
    {
        it->second.str_values = {"1"}; // simulate user-specified out_stru
        TestParameters::input(param).calculation = "nscf";
        TestParameters::input(param).out_stru[0] = 1;
        read_parameters(readinput, param);
        EXPECT_EQ(TestParameters::input(param).out_stru[0], 1);

        it->second.str_values = {"2"};
        TestParameters::input(param).calculation = "get_wf";
        TestParameters::input(param).out_stru[0] = 2;
        read_parameters(readinput, param);
        EXPECT_EQ(TestParameters::input(param).out_stru[0], 2);

        // Clean up so later tests are not affected.
        it->second.str_values.clear();
    }

    // --- Invalid integer values -> WARNING_QUIT via check_value ---
    {
        for (const std::string& s : {"3", "-1", "-2", "4", "10"})
        {
            it->second.str_values = {s};
            read_item(it->second, param);
            EXPECT_EXIT(check_item(it->second, param), ::testing::ExitedWithCode(1), "");
        }
    }

    // --- Non-numeric / malformed inputs -> WARNING_QUIT via read_value ---
    {
        for (const std::string& s : {"abc", "2.5", "2abc", "-1abc", "xyz", ""})
        {
            it->second.str_values = {s};
            EXPECT_EXIT(read_item(it->second, param), ::testing::ExitedWithCode(1), "");
        }
    }
}


TEST_F(InputTest, LRExternalKernelSupportsSpectraOnly)
{
    ModuleIO::ReadInput readinput(0);
    const std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("lr_init_xc_kernel", readinput.input_lists);
    for (const char* const& solver : {"lr", "ks-lr"})
    {
        for (const char* const& mode : {"file", "from_charge_file"})
        {
            Parameter param;
            Input_para& input = TestParameters::input(param);
            input.esolver_type = solver;
            input.lr_init_xc_kernel = {mode, "external.cube"};
            input.calculation = "scf";
            input.cal_force = false;
            check_item(it->second, param);
            input.cal_force = true;
            EXPECT_EXIT(check_item(it->second, param), testing::ExitedWithCode(1), "");
            input.cal_force = false;
            input.calculation = "relax";
            EXPECT_EXIT(check_item(it->second, param), testing::ExitedWithCode(1), "");
            input.lr_init_xc_kernel = {"default"};
            check_item(it->second, param);
            input.esolver_type = "ksdft";
            input.lr_init_xc_kernel = {mode, "external.cube"};
            check_item(it->second, param);
        }
    }
}

TEST_F(InputTest, LRFixedFieldRejectsForcesAndRelaxation)
{
    ModuleIO::ReadInput readinput(0);
    const std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("efield_flag", readinput.input_lists);
    for (const char* const& solver : {"lr", "ks-lr"})
    {
        Parameter param;
        Input_para& input = TestParameters::input(param);
        input.esolver_type = solver;
        input.efield_flag = true;
        input.calculation = "scf";
        input.cal_force = false;
        check_item(it->second, param);
        input.cal_force = true;
        EXPECT_EXIT(check_item(it->second, param), testing::ExitedWithCode(1), "");
        input.cal_force = false;
        input.calculation = "relax";
        EXPECT_EXIT(check_item(it->second, param), testing::ExitedWithCode(1), "");
        input.efield_flag = false;
        check_item(it->second, param);
        input.esolver_type = "ksdft";
        input.efield_flag = true;
        check_item(it->second, param);
    }
}

// Per-atom full-cavity widths can differ between equivalent atoms, which the
// symmetry analysis does not see, so symmetry 1 is reduced to 0.


// The optional second value of the H(k) component controls selects the text
// precision; it must survive both direct reads and legacy alias merging so the
// writer can forward it to save_mat.
TEST_F(InputTest, OutMatComponentPrecision)
{
    {
        ModuleIO::ReadInput readinput(0);
        Parameter param;
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("out_mat_vnlk", readinput.input_lists);
        ASSERT_NE(it, readinput.input_lists.end());
        it->second.str_values = {"1", "5"};
        read_item(it->second, param);
        EXPECT_EQ(TestParameters::input(param).out_mat_vnlk[0], 1);
        EXPECT_EQ(TestParameters::input(param).out_mat_vnlk[1], 5);
    }
    {
        // Legacy out_mat_h_vnl carries its own precision; the alias merge must
        // copy the whole value vector, not only the enable flag.
        ModuleIO::ReadInput readinput(0);
        Parameter param;
        std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator legacy = find_label("out_mat_h_vnl", readinput.input_lists);
        ASSERT_NE(legacy, readinput.input_lists.end());
        legacy->second.str_values = {"1", "4"};
        read_item(legacy->second, param);
        read_parameters(readinput, param);
        EXPECT_EQ(TestParameters::input(param).out_mat_vnlk[0], 1);
        EXPECT_EQ(TestParameters::input(param).out_mat_vnlk[1], 4);
    }
}

TEST_F(InputTest, OutStruCifAcceptedForMd)
{
    ModuleIO::ReadInput readinput(0);
    readinput.check_ntype_flag = false;
    Parameter param;
    TestParameters::input(param).calculation = "md";
    TestParameters::input(param).out_stru[0] = 2;
    const std::string error = readinput.prepare_input(param);
    EXPECT_TRUE(error.empty()) << error;
}

TEST_F(InputTest, DfptMixTypeDomainContract)
{
    ModuleIO::ReadInput readinput(0);
    readinput.check_ntype_flag = false;
    Parameter param;
    std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("dfpt_mix_type", readinput.input_lists);
    ASSERT_NE(it, readinput.input_lists.end());
    Input_para& input = TestParameters::input(param);

    // omitted line: the declared default applies (Input_para default and
    // item default_value agree)
    EXPECT_EQ(it->second.default_value, "v_sc_broyden");
    EXPECT_EQ(input.dfpt_mix_type, "v_sc_broyden");

    // every declared choice is read verbatim
    for (const std::string scheme : {"rho_plain", "rho_kerker", "rho_broyden", "v_sc_plain", "v_sc_broyden"})
    {
        it->second.str_values = {scheme};
        read_item(it->second, param);
        EXPECT_EQ(input.dfpt_mix_type, scheme) << scheme;
    }

    // explicit empty / unknown / multi-token values are rejected by the
    // scalar choices domain before read_value runs, so the previous value
    // survives (the legacy get_size()==0 fallback is intentionally gone)
    readinput.readvalue_items.push_back(&it->second);
    const std::string previous_scheme = input.dfpt_mix_type;
    for (const std::vector<std::string>& invalid : {
             std::vector<std::string>{},
             std::vector<std::string>{""},
             std::vector<std::string>{"broyden"},
             std::vector<std::string>{"v_sc"},
             std::vector<std::string>{"rho_plain", "v_sc_plain"}})
    {
        it->second.str_values = invalid;
        const std::string error = readinput.prepare_input(param);
        EXPECT_THAT(error, testing::HasSubstr("Invalid INPUT parameter 'dfpt_mix_type'"));
        EXPECT_THAT(error, testing::HasSubstr("Expected one String from {rho_plain, rho_kerker, rho_broyden, v_sc_plain, v_sc_broyden}"));
        EXPECT_THAT(error, testing::HasSubstr("input-main.html#dfpt-mix-type"));
        EXPECT_EQ(input.dfpt_mix_type, previous_scheme);
    }
}

TEST_F(InputTest, DfptKerkerA2RuleBoundaries)
{
    ModuleIO::ReadInput readinput(0);
    readinput.check_ntype_flag = false;
    Parameter param;
    std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("dfpt_kerker_a2", readinput.input_lists);
    ASSERT_NE(it, readinput.input_lists.end());
    Input_para& input = TestParameters::input(param);

    EXPECT_EQ(it->second.default_value, "1");
    EXPECT_DOUBLE_EQ(input.dfpt_kerker_a2, 1.0);

    for (const std::pair<const std::string, double> valid : {
             std::pair<const std::string, double>{"0.5", 0.5},
             {"1e-2", 1.0e-2},
             {"12", 12.0}})
    {
        it->second.str_values = {valid.first};
        read_item(it->second, param);
        EXPECT_DOUBLE_EQ(input.dfpt_kerker_a2, valid.second) << valid.first;
    }

    // a^2 = 0 turns the Kerker screen off, so the rule value>0 rejects the
    // boundary together with negatives, nonfinite values, and empty input
    readinput.readvalue_items.push_back(&it->second);
    const double previous_a2 = input.dfpt_kerker_a2;
    for (const std::vector<std::string>& invalid : {
             std::vector<std::string>{},
             std::vector<std::string>{"0"},
             std::vector<std::string>{"-1"},
             std::vector<std::string>{"nan"},
             std::vector<std::string>{"inf"},
             std::vector<std::string>{"0.5garbage"}})
    {
        it->second.str_values = invalid;
        const std::string error = readinput.prepare_input(param);
        EXPECT_THAT(error, testing::HasSubstr("Invalid INPUT parameter 'dfpt_kerker_a2'"));
        EXPECT_THAT(error, testing::HasSubstr("Expected one finite Real satisfying value>0."));
        EXPECT_THAT(error, testing::HasSubstr("input-main.html#dfpt-kerker-a2"));
        EXPECT_DOUBLE_EQ(input.dfpt_kerker_a2, previous_a2);
    }
}

TEST_F(InputTest, DfptBroydenNdimRuleBoundaries)
{
    ModuleIO::ReadInput readinput(0);
    readinput.check_ntype_flag = false;
    Parameter param;
    std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator it = find_label("dfpt_broyden_ndim", readinput.input_lists);
    ASSERT_NE(it, readinput.input_lists.end());
    Input_para& input = TestParameters::input(param);

    EXPECT_EQ(it->second.default_value, "8");
    EXPECT_EQ(input.dfpt_broyden_ndim, 8);

    // ndim = 1 is the smallest legal history depth (single-step memory)
    for (const std::pair<const std::string, int> valid : {
             std::pair<const std::string, int>{"1", 1},
             {"16", 16}})
    {
        it->second.str_values = {valid.first};
        read_item(it->second, param);
        EXPECT_EQ(input.dfpt_broyden_ndim, valid.second) << valid.first;
    }

    // ndim = 0 (empty history) is rejected together with negatives,
    // non-integers, and empty input
    readinput.readvalue_items.push_back(&it->second);
    const int previous_ndim = input.dfpt_broyden_ndim;
    for (const std::vector<std::string>& invalid : {
             std::vector<std::string>{},
             std::vector<std::string>{"0"},
             std::vector<std::string>{"-4"},
             std::vector<std::string>{"2.5"},
             std::vector<std::string>{"8", "1"}})
    {
        it->second.str_values = invalid;
        const std::string error = readinput.prepare_input(param);
        EXPECT_THAT(error, testing::HasSubstr("Invalid INPUT parameter 'dfpt_broyden_ndim'"));
        EXPECT_THAT(error, testing::HasSubstr("Expected one Integer satisfying value>=1."));
        EXPECT_THAT(error, testing::HasSubstr("input-main.html#dfpt-broyden-ndim"));
        EXPECT_EQ(input.dfpt_broyden_ndim, previous_ndim);
    }
}

TEST_F(InputTest, PwDiagNmaxMustBePositive)
{
    ModuleIO::ReadInput reader(0);
    std::vector<std::pair<std::string, ModuleIO::Input_Item>> items(reader.get_input_lists());
    std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator item
        = find_label("pw_diag_nmax", items);
    ASSERT_NE(item, items.end());
    ModuleIO::Input_Item& option = item->second;
    EXPECT_TRUE(option.domain.validate_explicit(option.label, {"37"}).empty());
    EXPECT_FALSE(option.domain.validate_explicit(option.label, {"0"}).empty());
    EXPECT_FALSE(option.domain.validate_explicit(option.label, {"-1"}).empty());
}

TEST_F(InputTest, LobpcgLocking)
{
    ModuleIO::ReadInput reader(0);
    Parameter param;
    std::vector<std::pair<std::string, ModuleIO::Input_Item>> items(reader.get_input_lists());
    std::vector<std::pair<std::string, ModuleIO::Input_Item>>::iterator found
        = find_label("lobpcg_locking", items);
    ASSERT_NE(found, items.end());
    ModuleIO::Input_Item& item = found->second;
    EXPECT_EQ(param.inp.lobpcg_locking, "hard");
    EXPECT_EQ(item.default_value, "hard");
    EXPECT_TRUE(item.domain.validate_explicit(item.label, {"hard"}).empty());
    EXPECT_TRUE(item.domain.validate_explicit(item.label, {"soft"}).empty());
    EXPECT_FALSE(item.domain.validate_explicit(item.label, {"invalid"}).empty());
    item.str_values = {"soft"};
    item.read_value(item, param);
    EXPECT_EQ(param.inp.lobpcg_locking, "soft");
    item.get_final_value(item, param);
    EXPECT_EQ(item.final_value.str(), "soft");
}
