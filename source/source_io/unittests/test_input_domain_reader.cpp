#include "source_io/module_parameter/read_input.h"
#include "source_io/input_help.h"

#include <gtest/gtest.h>
#include <cstdio>
#include <fstream>
#include <map>
#include <sstream>
#include <stdexcept>

namespace
{

class InputDomainReaderTest : public testing::Test
{
  protected:
    std::string filename;

    void SetUp() override
    {
        filename = testing::TempDir() + "abacus_input_domain_INPUT";
    }

    void TearDown() override
    {
        std::remove(filename.c_str());
        const std::string written = filename + ".written";
        std::remove(written.c_str());
    }

    void write_input(const std::string& values, const std::string& basis)
    {
        std::ofstream out(filename);
        out << "INPUT_PARAMETERS\nbasis_type " << basis << "\nntype 1\necutwfc 20\n" << values;
        ASSERT_TRUE(out.good());
    }

    void write_input(const std::string& values)
    {
        write_input(values, "pw");
    }

    std::string reject_input(const std::string& values, const std::string& basis)
    {
        write_input(values, basis);
        ModuleIO::ReadInput reader(0);
        reader.check_ntype_flag = false;
        Parameter input;
        testing::internal::CaptureStdout();
        EXPECT_EXIT(reader.read_parameters(input, filename), testing::ExitedWithCode(1), "");
        return testing::internal::GetCapturedStdout();
    }

    std::string reject_input(const std::string& values)
    {
        return reject_input(values, "pw");
    }
};

TEST_F(InputDomainReaderTest, KeepsExplicitValuesAndContextualDefaults)
{
    for (const int spin : {1, 2, 4})
    {
        for (const int grad : {0, 1, 2})
        {
            const std::string values = "gga_grad " + std::to_string(grad) + "\nnspin " + std::to_string(spin) + "\n";
            write_input(values);
            ModuleIO::ReadInput reader(0);
            reader.check_ntype_flag = false;
            Parameter input;
            reader.read_parameters(input, filename);
            EXPECT_EQ(input.inp.nspin, spin);
            EXPECT_EQ(input.inp.gga_grad, grad);
            const double expected_beta = spin == 1 ? 0.8 : 0.4;
            EXPECT_DOUBLE_EQ(input.inp.mixing_beta, expected_beta);
        }
    }

    write_input("");
    ModuleIO::ReadInput reader(0);
    reader.check_ntype_flag = false;
    Parameter input;
    reader.read_parameters(input, filename);
    EXPECT_EQ(input.inp.nspin, 1);
    EXPECT_EQ(input.inp.gga_grad, 0);
}

TEST_F(InputDomainReaderTest, SharedResolutionAppliesOwnedRequirements)
{
    write_input("calculation md\nmd_type npt\nmd_tfirst 300\nsymmetry -1\n");
    ModuleIO::ReadInput reader(0);
    reader.check_ntype_flag = false;
    Parameter input;
    reader.read_parameters(input, filename);
    EXPECT_TRUE(input.inp.cal_force);
    EXPECT_TRUE(input.inp.cal_stress);
    EXPECT_EQ(input.mdp.md_pcouple, "xyz");
    EXPECT_EQ(input.inp.symmetry, "-1");
    EXPECT_FALSE(reader.is_explicit("cal_force"));
    EXPECT_TRUE(reader.is_explicit("symmetry"));

    const std::string unsupported = reject_input("gamma_only true\nnspin 4\n", "lcao");
    EXPECT_NE(unsupported.find("nspin != 4"), std::string::npos);
}

TEST_F(InputDomainReaderTest, CombinedRequirementsPreserveValidDefaultsAndRejectConflicts)
{
    write_input("calculation md\nesolver_type tddft\nmd_tfirst 300\nefield_flag true\n");
    ModuleIO::ReadInput reader(0);
    reader.check_ntype_flag = false;
    Parameter input;
    reader.read_parameters(input, filename);
    EXPECT_EQ(input.inp.symmetry, "-1");
    EXPECT_FALSE(reader.is_explicit("symmetry"));

    const std::string conflict = reject_input("calculation get_wf\n", "lcao_in_pw");
    EXPECT_NE(conflict.find("init_wfc = file"), std::string::npos);
    EXPECT_NE(conflict.find("init_wfc = nao (resolved)"), std::string::npos);
}

TEST_F(InputDomainReaderTest, RequirementsExplainTheCalculationContext)
{
    const std::string md = reject_input("calculation md\nmd_tfirst 300\ncal_force false\n");
    EXPECT_NE(md.find("INPUT requirement not satisfied for 'calculation'."), std::string::npos);
    EXPECT_NE(md.find("calculation = md (explicitly set in INPUT)"), std::string::npos);
    EXPECT_NE(md.find("cal_force = false (explicitly set in INPUT)"), std::string::npos);
    EXPECT_NE(md.find("When calculation = md, the following is required:\n  cal_force = true"), std::string::npos);
    EXPECT_EQ(md.find("Action:"), std::string::npos);
    EXPECT_EQ(md.find("Reason:"), std::string::npos);
    EXPECT_NE(md.find("https://abacus.deepmodeling.com/en/latest/advanced/input_files/input-main.html#calculation"),
              std::string::npos);
    EXPECT_NE(md.find("https://abacus.deepmodeling.com/en/latest/advanced/input_files/input-main.html#cal-force"),
              std::string::npos);
    EXPECT_EQ(md.find("Rule 'cal_force'"), std::string::npos);

    const std::string cell = reject_input("calculation cell-relax\ncal_stress false\n");
    EXPECT_NE(cell.find("calculation = cell-relax (explicitly set in INPUT)"), std::string::npos);
    EXPECT_NE(cell.find("cal_stress = false (explicitly set in INPUT)"), std::string::npos);
    EXPECT_NE(cell.find("When calculation = cell-relax, the following is required:\n  cal_stress = true"), std::string::npos);
    EXPECT_NE(cell.find("INPUT requirement not satisfied for 'calculation'."), std::string::npos);

    const std::string npt = reject_input("calculation md\nmd_type npt\nmd_tfirst 300\ncal_stress false\n");
    EXPECT_NE(npt.find("calculation = md (explicitly set in INPUT)"), std::string::npos);
    EXPECT_NE(npt.find("md_type = npt (explicitly set in INPUT)"), std::string::npos);
    EXPECT_NE(npt.find("cal_stress = true"), std::string::npos);

    write_input("calculation md\nmd_type nve\nmd_tfirst 300\ncal_stress false\n");
    ModuleIO::ReadInput reader(0);
    reader.check_ntype_flag = false;
    Parameter nve;
    reader.read_parameters(nve, filename);
    EXPECT_TRUE(nve.inp.cal_force);
    EXPECT_FALSE(nve.inp.cal_stress);
}

TEST_F(InputDomainReaderTest, ContextualDiagnosticsPreserveOriginalRequests)
{
    const std::string time = reject_input("md_dt 1\ntd_dt 0.25\n");
    EXPECT_NE(time.find("md_dt = 1 (explicitly set in INPUT)"), std::string::npos);
    EXPECT_NE(time.find("td_dt = 0.25 (explicitly set in INPUT)"), std::string::npos);
    EXPECT_NE(time.find("estep_per_md = 1 (resolved)"), std::string::npos);
    EXPECT_NE(time.find("When td_dt != -1, the following is required:\n  md_dt = td_dt * estep_per_md"), std::string::npos);
    EXPECT_NE(time.find("INPUT requirement not satisfied for 'md_dt'."), std::string::npos);

    const std::string preset = reject_input("of_kinetic mpn\nof_ml_gamma true\n");
    EXPECT_NE(preset.find("of_kinetic = mpn (explicitly set in INPUT)"), std::string::npos);
    EXPECT_EQ(preset.find("of_kinetic = ml (explicitly set in INPUT)"), std::string::npos);
    EXPECT_NE(preset.find("When of_kinetic = mpn, the following is required:\n  of_ml_gamma = false"), std::string::npos);
    EXPECT_NE(preset.find("of_ml_gamma = true (explicitly set in INPUT)"), std::string::npos);
}

TEST_F(InputDomainReaderTest, CrossParameterAndUnitErrorsUseTheSameFormat)
{
    const std::string bse = reject_input("bse_mem_save true\nbse_continue 1\n");
    EXPECT_NE(bse.find("INPUT requirement not satisfied for 'bse_mem_save'."), std::string::npos);
    EXPECT_NE(bse.find("bse_continue = 1 (explicitly set in INPUT)"), std::string::npos);
    EXPECT_NE(bse.find("bse_mem_save = true (explicitly set in INPUT)"), std::string::npos);
    EXPECT_NE(bse.find("When bse_mem_save = true, the following is required:\n  bse_continue = 0"), std::string::npos);
    EXPECT_NE(bse.find("Current settings:"), std::string::npos);
    EXPECT_NE(bse.find("input-main.html#bse-mem-save"), std::string::npos);

    const std::string alias = reject_input("out_hsk 0\nout_mat_hs 1\n");
    EXPECT_NE(alias.find("out_hsk = 0 (explicitly set in INPUT)"), std::string::npos);
    EXPECT_NE(alias.find("out_mat_hs = 1 (explicitly set in INPUT)"), std::string::npos);
    EXPECT_NE(alias.find("The following is required:\n  equivalent(out_hsk, out_mat_hs)"), std::string::npos);
    EXPECT_NE(alias.find("input-main.html#out-hsk"), std::string::npos);

    const std::string frequency = reject_input("esolver_type tddft\nmd_dt 1\nout_freq_ion 2\nout_freq_td 3\n");
    EXPECT_NE(frequency.find("out_freq_td = 3 (explicitly set in INPUT)"), std::string::npos);
    EXPECT_EQ(frequency.find("ecutwfc ="), std::string::npos);

    for (const std::string input : {"smearing_sigma 0.1\nsmearing_sigma_temp 1000\n",
                                    "smearing_sigma_temp 1000\nsmearing_sigma 0.1\n"})
    {
        const std::string error = reject_input(input);
        EXPECT_NE(error.find("smearing_sigma_temp = 1000 (explicitly set in INPUT)"), std::string::npos);
        EXPECT_NE(error.find("smearing_sigma = 0.1 (explicitly set in INPUT)"), std::string::npos);
        EXPECT_NE(error.find("The following is required:\n  smearing_sigma = 3.166815e-06 * smearing_sigma_temp"), std::string::npos);
        EXPECT_NE(error.find("Current settings:"), std::string::npos);
        EXPECT_NE(error.find("input-main.html#smearing-sigma-temp"), std::string::npos);
    }
}

TEST_F(InputDomainReaderTest, RulesDescribeAcceptedAlternatives)
{
    const std::string symmetry = reject_input("calculation md\nmd_tfirst 300\nsymmetry 1\n");
    EXPECT_NE(symmetry.find("When calculation = md, the following is required:\n  symmetry in [0, -1]"), std::string::npos);
    EXPECT_NE(symmetry.find("symmetry = 1 (explicitly set in INPUT)"), std::string::npos);

    const std::string relax = reject_input("relax_nmax 2\n");
    EXPECT_NE(relax.find("relax_nmax in [0, 1]"), std::string::npos);
    EXPECT_NE(relax.find("calculation = scf (resolved)"), std::string::npos);

    const std::string charge = reject_input("calculation nscf\ninit_chg atomic\n");
    EXPECT_NE(charge.find("init_chg in [file, dm, dm_no_renormalize, hr]"), std::string::npos);

    const std::string dos = reject_input("calculation get_wf\nout_dos 1 8\n", "lcao");
    EXPECT_NE(dos.find("INPUT requirement not satisfied for 'calculation'."), std::string::npos);
    EXPECT_NE(dos.find("When calculation = get_wf, the following is required:\n  out_dos[0] in [0, 2]"),
              std::string::npos);
    EXPECT_NE(dos.find("out_dos = 1 8 (explicitly set in INPUT)"), std::string::npos);
    EXPECT_NE(dos.find("https://abacus.deepmodeling.com/en/latest/advanced/input_files/input-main.html#out-dos\n"),
              std::string::npos);
}

TEST_F(InputDomainReaderTest, CalculationOutputRequirementsPreservePrecisionAndExplicitValues)
{
    for (const std::string calculation : {"get_wf", "get_pchg"})
    {
        const std::string task = "calculation " + calculation + "\n";
        for (const bool explicit_outputs : {false, true})
        {
            std::string values = task;
            if (explicit_outputs)
            {
                values += "out_chg 1 11\nout_pot 0 11\nout_dmk 0 11\nout_dmr 0 11\nout_band 0 11\nout_dos 0 11\n";
            }
            write_input(values, "lcao");
            ModuleIO::ReadInput reader(0);
            reader.check_ntype_flag = false;
            Parameter input;
            reader.read_parameters(input, filename);
            const int charge_precision = explicit_outputs ? 11 : 3;
            const int output_precision = explicit_outputs ? 11 : 8;
            const int dos_precision = explicit_outputs ? 11 : 6;
            EXPECT_EQ(input.inp.out_chg, (std::vector<int>{1, charge_precision}));
            EXPECT_EQ(input.inp.out_pot, (std::vector<int>{0, output_precision}));
            EXPECT_EQ(input.inp.out_dmk, (std::vector<int>{0, output_precision}));
            EXPECT_EQ(input.inp.out_dmr, (std::vector<int>{0, output_precision}));
            EXPECT_EQ(input.inp.out_band, (std::vector<int>{0, output_precision}));
            EXPECT_EQ(input.inp.out_dos, (std::vector<int>{0, dos_precision}));
            EXPECT_EQ(reader.is_explicit("out_chg"), explicit_outputs);
        }
        const std::string error = reject_input(task + "out_chg 0 11\n", "lcao");
        EXPECT_NE(error.find("When calculation = " + calculation + ", the following is required:\n  out_chg[0] = 1"),
                  std::string::npos);
        EXPECT_NE(error.find("out_chg = 0 11 (explicitly set in INPUT)"), std::string::npos);
    }
}

TEST_F(InputDomainReaderTest, RulesIncludeFormulaAndListDependencies)
{
    const std::string spin = reject_input("nspin 2\nsc_mag_switch true\nmixing_restart 1\nsc_scf_thr 10\nscf_thr 1e-8\n");
    EXPECT_NE(spin.find("When sc_mag_switch = true and sc_scf_thr = 10, the following is required:\n  mixing_restart = scf_thr / 10"),
              std::string::npos) << spin;
    EXPECT_NE(spin.find("sc_scf_thr = 10 (explicitly set in INPUT)"), std::string::npos);
    EXPECT_NE(spin.find("scf_thr = 1e-8 (explicitly set in INPUT)"), std::string::npos);

    const std::string count = reject_input("qo_basis pswfc\nqo_screening_coeff 0.1 0.2\n");
    EXPECT_NE(count.find("count(qo_screening_coeff) = ntype"), std::string::npos);
    EXPECT_NE(count.find("(qo_basis = pswfc) and (count(qo_screening_coeff) = 1)"), std::string::npos);
    EXPECT_NE(count.find("ntype = 1 (explicitly set in INPUT)"), std::string::npos);
    EXPECT_NE(count.find("qo_basis = pswfc (explicitly set in INPUT)"), std::string::npos);

    const std::string force = reject_input("force_thr 0.1\nforce_thr_ev 0.1\n");
    EXPECT_NE(force.find("The following is required:\n  force_thr_ev = 13.6058 * force_thr / 0.529177"), std::string::npos);
    EXPECT_NE(force.find("force_thr = 0.1 (explicitly set in INPUT)"), std::string::npos);
    EXPECT_NE(force.find("force_thr_ev = 0.1 (explicitly set in INPUT)"), std::string::npos);
}

TEST_F(InputDomainReaderTest, RejectsMalformedAndOutOfDomainExplicitValues)
{
    for (const std::string value : {"3", "0", "-1", "2abc", "2.0", "2 4", "999999999999999999999"})
    {
        const std::string values = "nspin " + value + "\n";
        const std::string output = reject_input(values);
        EXPECT_NE(output.find(" = " + value + " (explicitly set in INPUT)"), std::string::npos);
        EXPECT_NE(output.find("Expected one Integer from {1, 2, 4}"), std::string::npos);
        EXPECT_NE(output.find("input-main.html#nspin"), std::string::npos);
        EXPECT_NE(output.find(filename), std::string::npos);
    }
    const std::string output = reject_input("gga_grad 3\n");
    EXPECT_NE(output.find("Expected one Integer from {0, 1, 2}"), std::string::npos);
    EXPECT_NE(output.find("input-main.html#gga-grad"), std::string::npos);

    const std::string exx_output = reject_input("device_exx ddla\n", "lcao");
    EXPECT_NE(exx_output.find("device_exx = ddla (explicitly set in INPUT)"), std::string::npos);
    EXPECT_NE(exx_output.find("Expected one String from {cpu, gpu}."), std::string::npos);
}

TEST_F(InputDomainReaderTest, ReportsIndependentErrorsTogether)
{
    const std::string output = reject_input("nspin 3\ngga_grad -1\n");
    EXPECT_NE(output.find("INPUT requirement not satisfied for 'nspin'"), std::string::npos);
    EXPECT_NE(output.find("INPUT requirement not satisfied for 'gga_grad'"), std::string::npos);
}

TEST_F(InputDomainReaderTest, RejectsAngularMomentumOutputWithSpinorBasis)
{
    const std::string output = reject_input("nspin 4\nout_mat_l 1\n", "lcao");
    EXPECT_NE(output.find("Invalid INPUT parameter 'out_mat_l'"), std::string::npos);
    EXPECT_NE(output.find("nspin = 4"), std::string::npos);
}

TEST_F(InputDomainReaderTest, RejectsMissingValuesForEveryParameterSyntax)
{
    for (const std::string label : {"nspin", "gga_grad", "pseudo_dir", "orbital_dir", "dfpt_qfile",
                                    "out_pchg", "bse_spin_types", "lr_init_xc_kernel", "td_supsine_tstart"})
    {
        for (const std::string ending : {"", "\n", " # missing value\n", " ! missing value\n"})
        {
            const std::string values = label + ending;
            const std::string output = reject_input(values);
            const std::string requirement = "count(" + label + ") >= 1";
            EXPECT_NE(output.find(requirement), std::string::npos);
            EXPECT_NE(output.find("= <empty> (explicitly set in INPUT)"), std::string::npos);
            const std::string manual = ModuleIO::input_manual_link(label);
            EXPECT_NE(output.find(manual), std::string::npos);
        }
    }
    const std::string output = reject_input("nspin 2\nnspin 2\n");
    EXPECT_NE(output.find("has been read twice"), std::string::npos);
}

TEST_F(InputDomainReaderTest, PreservesPerSpeciesRequestsWhenNtypeComesFromStru)
{
    const std::string structure = filename + ".STRU";
    {
        std::ofstream out(structure);
        out << "ATOMIC_SPECIES\nSi 28.085 Si.upf\nO 16 O.upf\nLATTICE_CONSTANT\n1.0\n";
        ASSERT_TRUE(out.good());
    }
    {
        std::ofstream out(filename);
        out << "INPUT_PARAMETERS\nstru_file " << structure
            << "\nqo_basis pswfc\nqo_strategy all\nqo_screening_coeff 0.2\n";
        ASSERT_TRUE(out.good());
    }
    ModuleIO::ReadInput reader(0);
    Parameter input;
    reader.read_parameters(input, filename);
    EXPECT_FALSE(reader.is_explicit("ntype"));
    EXPECT_TRUE(reader.is_explicit("qo_strategy"));
    EXPECT_TRUE(reader.is_explicit("qo_screening_coeff"));
    EXPECT_EQ(input.inp.ntype, 2);
    const std::vector<std::string> expected_strategy = {"all", "all"};
    const std::vector<double> expected_coeff = {0.2, 0.2};
    EXPECT_EQ(input.inp.qo_strategy, expected_strategy);
    EXPECT_EQ(input.inp.qo_screening_coeff, expected_coeff);
    for (const std::string label : {"orbital_corr", "hubbard_u"})
    {
        SCOPED_TRACE(label);
        {
            std::ofstream out(filename);
            out << "INPUT_PARAMETERS\nstru_file " << structure << "\n" << label << " 2\n";
        }
        ModuleIO::ReadInput invalid_reader(0);
        Parameter invalid;
        testing::internal::CaptureStdout();
        EXPECT_EXIT(invalid_reader.read_parameters(invalid, filename), testing::ExitedWithCode(1), "");
        const std::string diagnostic = testing::internal::GetCapturedStdout();
        EXPECT_NE(diagnostic.find(label), std::string::npos);
        const std::string count_rule = "The following is required:\n  count(" + label + ") = ntype";
        EXPECT_NE(diagnostic.find(count_rule), std::string::npos);
        EXPECT_NE(diagnostic.find("ntype = 2 (resolved)"), std::string::npos);
    }
    EXPECT_EQ(std::remove(structure.c_str()), 0);
}

TEST_F(InputDomainReaderTest, RejectsMalformedRpaCutoffTokens)
{
    for (const std::string cut_name : {"rpa_cut_coulomb", "rpa_cut_radius", "rpa_cut_width"})
    {
        for (const std::string cut_tokens : {"\nscf_nmax 20\n", "", " invalid\n", " 1 2\n"})
        {
            const std::string cut_input = cut_name + cut_tokens;
            const std::string cut_output = reject_input(cut_input);
            const std::string cut_error = "INPUT requirement not satisfied for '" + cut_name + "'";
            EXPECT_NE(cut_output.find(cut_error), std::string::npos) << cut_input;
        }
    }
    for (const std::string cut_input : {"rpa_cut_coulomb log_erfc extra\n",
                                       "rpa_cut_radius inscribed extra\n",
                                       "rpa_cut_width 1\n", "rpa_cut_width 1.2501\n",
                                       "rpa_cut_width nan\n", "rpa_cut_width inf\n"})
    {
        const std::string cut_output = reject_input(cut_input);
        EXPECT_NE(cut_output.find("INPUT requirement not satisfied for 'rpa_cut_"), std::string::npos) << cut_input;
    }
}

TEST_F(InputDomainReaderTest, AcceptsRpaCutoffChoicesAndWidthUpperBound)
{
    for (const std::string cut_mode : {"hard", "log_erfc"})
    {
        for (const std::string cut_radius : {"legacy", "inscribed"})
        {
            const std::string cut_input = "rpa_cut_coulomb " + cut_mode + "\nrpa_cut_radius "
                + cut_radius + "\nrpa_cut_width 1.25\n";
            write_input(cut_input);
            ModuleIO::ReadInput cut_reader(0);
            cut_reader.check_ntype_flag = false;
            Parameter cut_parameters;
            cut_reader.read_parameters(cut_parameters, filename);
            EXPECT_EQ(cut_parameters.inp.rpa_cut_coulomb, cut_mode);
            EXPECT_EQ(cut_parameters.inp.rpa_cut_radius, cut_radius);
            EXPECT_DOUBLE_EQ(cut_parameters.inp.rpa_cut_width, 1.25);
        }
    }
}

TEST_F(InputDomainReaderTest, RejectsMissingOrdinaryStringValues)
{
    for (const std::string label : {"stru_file", "kpoint_file", "suffix", "dft_functional"})
    {
        for (const std::string ending : {"", "\n", " # missing value\n", " ! missing value\n"})
        {
            const std::string values = label + ending;
            const std::string output = reject_input(values);
            const std::string diagnostic = label + " = <empty> (explicitly set in INPUT)";
            const std::string manual = ModuleIO::input_manual_link(label);
            EXPECT_NE(output.find(diagnostic), std::string::npos);
            const std::string requirement = "count(" + label + ") >= 1";
            EXPECT_NE(output.find(requirement), std::string::npos);
            EXPECT_NE(output.find(manual), std::string::npos);
            EXPECT_NE(output.find(filename), std::string::npos);
        }
    }
}

TEST_F(InputDomainReaderTest, RejectsExtraOrdinaryStringValues)
{
    const std::string output = reject_input("stru_file STRU extra\n");
    EXPECT_NE(output.find("stru_file = STRU extra (explicitly set in INPUT)"), std::string::npos);
    EXPECT_NE(output.find("Expected one String."), std::string::npos);
    EXPECT_NE(output.find("input-main.html#stru-file"), std::string::npos);
}

TEST_F(InputDomainReaderTest, KeepsExplicitStringPathsAndOmittedDefaults)
{
    write_input("stru_file /tmp/structure\nkpoint_file //server/KPT # custom path\n");
    ModuleIO::ReadInput reader(0);
    reader.check_ntype_flag = false;
    Parameter input;
    reader.read_parameters(input, filename);
    EXPECT_EQ(input.inp.stru_file, "/tmp/structure");
    EXPECT_EQ(input.inp.kpoint_file, "//server/KPT");
    EXPECT_EQ(input.inp.suffix, "ABACUS");

    write_input("");
    ModuleIO::ReadInput defaults_reader(0);
    defaults_reader.check_ntype_flag = false;
    Parameter defaults;
    defaults_reader.read_parameters(defaults, filename);
    EXPECT_EQ(defaults.inp.stru_file, "STRU");
    EXPECT_EQ(defaults.inp.kpoint_file, "KPT");
}

TEST_F(InputDomainReaderTest, KeepsTrailingCommentsAndAbsolutePaths)
{
    write_input("scf_thr 1e-7 // about iteration\n"
                "nspin 2 // magnetic calculation\n"
                "pseudo_dir /tmp//pseudo\norbital_dir //server/orbitals\n");
    ModuleIO::ReadInput reader(0);
    reader.check_ntype_flag = false;
    Parameter input;
    reader.read_parameters(input, filename);
    EXPECT_DOUBLE_EQ(input.inp.scf_thr, 1e-7);
    EXPECT_EQ(input.inp.nspin, 2);
    EXPECT_EQ(input.inp.pseudo_dir, "/tmp//pseudo/");
    EXPECT_EQ(input.inp.orbital_dir, "//server/orbitals/");
}

TEST_F(InputDomainReaderTest, ReadsWriterOutputWithOmittedEmptyValues)
{
    write_input("nspin 2\ngga_grad 0\n");
    ModuleIO::ReadInput reader(0);
    reader.check_ntype_flag = false;
    Parameter input;
    reader.read_parameters(input, filename);
    const std::string written = filename + ".written";
    reader.write_parameters(input, written);

    ModuleIO::ReadInput roundtrip_reader(0);
    roundtrip_reader.check_ntype_flag = false;
    Parameter roundtrip;
    roundtrip_reader.read_parameters(roundtrip, written);
    EXPECT_EQ(roundtrip.inp.nspin, 2);
    EXPECT_EQ(roundtrip.inp.gga_grad, 0);
    EXPECT_EQ(roundtrip.inp.pseudo_dir, input.inp.pseudo_dir);
    EXPECT_EQ(roundtrip.inp.dfpt_qfile, input.inp.dfpt_qfile);
    EXPECT_EQ(roundtrip.inp.out_pchg, input.inp.out_pchg);
}

TEST_F(InputDomainReaderTest, RoundTripsDftuModesWithoutActivatingUnusedAlpha)
{
    const std::vector<std::string> modes = {
        "dft_plus_u 0\n",
        "dft_plus_u 1\n",
        "dft_plus_u 1\ndftu_dc fll\n",
        "dft_plus_u 2\ndftu_dc fll\n",
        "dft_plus_u 1\ndftu_dc amf\n",
        "dft_plus_u 1\ndftu_dc mixed\ndftu_alpha 0\n",
        "dft_plus_u 1\ndftu_dc mixed\ndftu_alpha 0.25\n",
        "dft_plus_u 1\ndftu_dc mixed\ndftu_alpha 1\n"};
    for (const int spin : {1, 2})
    {
        for (const auto& mode : modes)
        {
            SCOPED_TRACE(mode);
            SCOPED_TRACE(spin);
            std::ofstream out(filename);
            out << "INPUT_PARAMETERS\nbasis_type lcao\nntype 1\necutwfc 100\n"
                   "ks_solver lapack\ndft_functional PBE\nsymmetry 0\n"
                   "orbital_corr 2\nhubbard_u 2\nonsite_radius 5\nnspin "
                << spin << '\n' << mode;
            ASSERT_TRUE(out.good());
            out.close();
            ModuleIO::ReadInput reader(0);
            reader.check_ntype_flag = false;
            Parameter input;
            reader.read_parameters(input, filename);
            const std::string written = filename + ".written";
            reader.write_parameters(input, written);
            std::ifstream emitted(written);
            ASSERT_TRUE(emitted.good());
            std::ostringstream contents;
            contents << emitted.rdbuf();
            const std::string text = contents.str();
            const bool has_alpha = text.find("dftu_alpha") != std::string::npos;
            EXPECT_EQ(has_alpha, input.inp.dftu_dc == "mixed");

            ModuleIO::ReadInput rereader(0);
            rereader.check_ntype_flag = false;
            Parameter restored;
            rereader.read_parameters(restored, written);
            EXPECT_EQ(restored.inp.dft_plus_u, input.inp.dft_plus_u);
            EXPECT_EQ(restored.inp.dftu_dc, input.inp.dftu_dc);
            EXPECT_EQ(restored.inp.nspin, spin);
            if (has_alpha)
            {
                EXPECT_DOUBLE_EQ(restored.inp.dftu_alpha, input.inp.dftu_alpha);
            }
        }
    }
}

TEST_F(InputDomainReaderTest, RejectsMissingOrInactiveDftuAlpha)
{
    for (const std::string mode : {"fll", "amf"})
    {
        const std::string values = "dftu_dc " + mode + "\ndftu_alpha 0.5\n";
        const std::string output = reject_input(values);
        EXPECT_NE(output.find("dftu_alpha is only used with dftu_dc mixed"), std::string::npos);
    }
    const std::string output = reject_input("dftu_dc mixed\n");
    EXPECT_NE(output.find("requires an explicit finite dftu_alpha"), std::string::npos);
}

TEST_F(InputDomainReaderTest, RoundTripsDftuAlphaAtFullDoublePrecision)
{
    const std::vector<std::string> values = {
        "0", "1e-8", "0.12345678901234566", "0.5", "0.99999999", "0.9999999999999999", "1"};
    for (const int spin : {1, 2})
    {
        for (const std::string& value : values)
        {
            SCOPED_TRACE(value);
            SCOPED_TRACE(spin);
            std::ofstream out(filename);
            out << "INPUT_PARAMETERS\nbasis_type lcao\nntype 1\necutwfc 100\n"
                   "ks_solver lapack\ndft_functional PBE\nsymmetry 0\n"
                   "orbital_corr 2\nhubbard_u 2\nonsite_radius 5\n"
                   "dft_plus_u 1\ndftu_dc mixed\ndftu_alpha "
                << value << "\nnspin " << spin << '\n';
            ASSERT_TRUE(out.good());
            out.close();
            const double expected = std::stod(value);
            const std::string written = filename + ".written";
            for (int repeat = 0; repeat < 2; ++repeat)
            {
                ModuleIO::ReadInput reader(0);
                reader.check_ntype_flag = false;
                Parameter input;
                reader.read_parameters(input, filename);
                ASSERT_EQ(input.inp.dftu_alpha, expected);
                reader.write_parameters(input, written);
                ModuleIO::ReadInput rereader(0);
                rereader.check_ntype_flag = false;
                Parameter restored;
                rereader.read_parameters(restored, written);
                EXPECT_EQ(restored.inp.dftu_alpha, expected);
                EXPECT_EQ(restored.inp.dftu_dc, "mixed");
                EXPECT_EQ(restored.inp.nspin, spin);
            }
        }
    }
}

TEST_F(InputDomainReaderTest, RejectsMissingStringChoiceAtEndOfFile)
{
    const std::string output = reject_input("calculation");
    EXPECT_NE(output.find("calculation = <empty> (explicitly set in INPUT)"), std::string::npos);
}

TEST_F(InputDomainReaderTest, RetainsExistingSpinDependencyCheck)
{
    const std::string output = reject_input("nspin 2\nnoncolin 1\n");
    EXPECT_NE(output.find("nspin = 4"), std::string::npos);
}

TEST_F(InputDomainReaderTest, RejectsPrivateSentinelsBeforeDefaultResolution)
{
    for (const std::string value : {"-1", "0", "3", "1abc"})
    {
        const std::string output = reject_input("scf_thr_type " + value + "\n");
        EXPECT_NE(output.find(" = " + value + " (explicitly set in INPUT)"), std::string::npos);
        EXPECT_NE(output.find("from {1, 2}"), std::string::npos);
        EXPECT_NE(output.find("input-main.html#scf-thr-type"), std::string::npos);
    }
    for (const std::string basis : {"pw", "lcao"})
    {
        std::ofstream out(filename);
        out << "INPUT_PARAMETERS\nbasis_type " << basis << "\nntype 1\n";
        out.close();
        ModuleIO::ReadInput reader(0);
        reader.check_ntype_flag = false;
        Parameter input;
        reader.read_parameters(input, filename);
        const int expected = basis == "pw" ? 1 : 2;
        EXPECT_EQ(input.inp.scf_thr_type, expected);
    }
    write_input("scf_thr_type 2\nmixing_beta 0\nmixing_beta_mag 0.2\nmixing_gg0_mag 0.7\n");
    ModuleIO::ReadInput reader(0);
    reader.check_ntype_flag = false;
    Parameter input;
    reader.read_parameters(input, filename);
    EXPECT_EQ(input.inp.scf_thr_type, 2);
    EXPECT_EQ(input.inp.mixing_beta, 0);
    EXPECT_EQ(input.inp.mixing_beta_mag, 0.2);
    EXPECT_EQ(input.inp.mixing_gg0_mag, 0.7);
}

TEST_F(InputDomainReaderTest, ChecksTypesRangesAndDependenciesThroughOnePath)
{
    const std::vector<std::pair<std::string, std::string>> invalid = {
        {"scf_nmax 2oops", "scf-nmax"}, {"mixing_beta nan", "mixing-beta"},
        {"mixing_beta -0.5", "mixing-beta"}, {"cal_force maybe", "cal-force"},
        {"symmetry 2", "symmetry"}, {"fft_mode 4", "fft-mode"},
        {"md_thermostat unknown", "md-thermostat"}, {"lin_maxiter 0", "lin-maxiter"},
        {"out_wfc_lcao 1", "out-wfc-lcao"}, {"dip_cor_flag true", "dip-cor-flag"}};
    for (const std::pair<std::string, std::string>& example : invalid)
    {
        const std::string output = reject_input(example.first + "\n");
        EXPECT_NE(output.find("INPUT requirement not satisfied for"), std::string::npos) << example.first;
        EXPECT_NE(output.find("input-main.html#" + example.second), std::string::npos) << example.first;
    }
    // The legacy nupdown reset used to erase this conflicting explicit value.
    const std::string output = reject_input("nupdown 1\nnspin 1\n");
    EXPECT_NE(output.find("nupdown = 1 (explicitly set in INPUT)"), std::string::npos);
    EXPECT_NE(output.find("nspin = 1 (explicitly set in INPUT)"), std::string::npos);
    EXPECT_NE(output.find("nupdown = 0"), std::string::npos);
}

TEST_F(InputDomainReaderTest, PreservesDisabledModesNegativePhysicsAndInactiveSwitches)
{
    write_input("scf_ene_thr -1\nnbspline -1\nmixing_angle -10\n"
                "md_pfirst -2\nmd_plast -1\nout_wfc_lcao 0\ncal_force false\n");
    ModuleIO::ReadInput reader(0);
    reader.check_ntype_flag = false;
    Parameter input;
    reader.read_parameters(input, filename);
    EXPECT_EQ(input.inp.scf_ene_thr, -1);
    EXPECT_EQ(input.inp.nbspline, -1);
    EXPECT_EQ(input.inp.mixing_angle, -10);
    EXPECT_EQ(input.mdp.md_pfirst, -2);
    EXPECT_EQ(input.mdp.md_plast, -1);
    EXPECT_EQ(input.inp.out_wfc_lcao, 0);
    EXPECT_FALSE(input.inp.cal_force);
    const std::string written = filename + ".written";
    reader.write_parameters(input, written);
    ModuleIO::ReadInput rereader(0);
    rereader.check_ntype_flag = false;
    Parameter restored;
    rereader.read_parameters(restored, written);
    EXPECT_EQ(restored.inp.nspin, 1);
    EXPECT_EQ(restored.inp.mixing_beta_mag, input.inp.mixing_beta_mag);
    EXPECT_EQ(restored.mdp.md_plast, -1);
}

TEST(InputDomainHelp, ExportsTheRuntimeRules)
{
    const ModuleIO::ParameterMetadata spin = ModuleIO::ParameterHelp::get_metadata("nspin");
    EXPECT_EQ(spin.allowed_values, "1, 2, 4");
    std::ostringstream help;
    ASSERT_TRUE(ModuleIO::ParameterHelp::show_parameter_help("gga_grad", help));
    EXPECT_NE(help.str().find("Allowed values: 0, 1, 2"), std::string::npos);
    std::ostringstream yaml;
    ModuleIO::ParameterHelp::generate_yaml(yaml);
    const std::string dump = yaml.str();
    EXPECT_NE(dump.find("allowed_values: [1, 2, 4]"), std::string::npos);
    EXPECT_NE(dump.find("allowed_values: [0, 1, 2]"), std::string::npos);
    EXPECT_NE(dump.find("allowed_values: [\"-1\", \"0\", \"1\"]"), std::string::npos);
    EXPECT_NE(dump.find("value_rule:"), std::string::npos);
    EXPECT_NE(dump.find("requirements:"), std::string::npos);
    const ModuleIO::ParameterMetadata criterion = ModuleIO::ParameterHelp::get_metadata("scf_thr_type");
    EXPECT_EQ(criterion.allowed_values, "1, 2");
    EXPECT_NE(spin.requirements.find("nspin==4"), std::string::npos);
    const ModuleIO::ParameterMetadata force = ModuleIO::ParameterHelp::get_metadata("cal_force");
    EXPECT_TRUE(force.requirements.empty());
    const ModuleIO::ParameterMetadata calculation = ModuleIO::ParameterHelp::get_metadata("calculation");
    EXPECT_NE(calculation.requirements.find("When calculation==md: require cal_force==true"), std::string::npos);
    EXPECT_NE(calculation.requirements.find("When calculation==get_wf: require out_dos[0] in [0, 2]"), std::string::npos);
    EXPECT_NE(calculation.requirements.find("When calculation==get_pchg: require out_chg[0]==1"), std::string::npos);
    const ModuleIO::ParameterMetadata dos = ModuleIO::ParameterHelp::get_metadata("out_dos");
    EXPECT_TRUE(dos.requirements.empty());
    EXPECT_NE(dump.find(calculation.requirements), std::string::npos);
    const ModuleIO::ParameterMetadata bse = ModuleIO::ParameterHelp::get_metadata("bse_mem_save");
    EXPECT_NE(bse.requirements.find("When bse_mem_save==true: require bse_continue==0"), std::string::npos);
    std::ostringstream force_help;
    ASSERT_TRUE(ModuleIO::ParameterHelp::show_parameter_help("calculation", force_help));
    const std::string wrapped = force_help.str();
    std::istringstream words(wrapped);
    std::string word;
    std::string unwrapped;
    while (words >> word)
    {
        if (!unwrapped.empty()) { unwrapped += ' '; }
        unwrapped += word;
    }
    EXPECT_NE(unwrapped.find("When calculation==md: require cal_force==true"), std::string::npos);
    EXPECT_NE(unwrapped.find("When calculation==get_wf: require out_dos[0] in [0, 2]"), std::string::npos);
}


} // namespace
