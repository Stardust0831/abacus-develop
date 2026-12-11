#include "source_io/module_parameter/read_input.h"
#include "source_io/input_help.h"

#include <gtest/gtest.h>
#include <cstdio>
#include <fstream>
#include <sstream>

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
        out << "INPUT_PARAMETERS\nbasis_type " << basis << "\nntype 1\n";
        if (values.find("ecutwfc ") == std::string::npos) { out << "ecutwfc 20\n"; }
        out << values;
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

TEST_F(InputDomainReaderTest, TDAmplitudeListsUseComponentOrder)
{
    const std::string fields = "td_ttype 3 0 3\ntd_vext_dire 1 2 3\ntd_heavi_t0 2 4\n";
    for (const std::string amplitudes: {"td_efield_amp 2 -0.5 7\n", ""})
    {
        write_input(amplitudes + fields);
        ModuleIO::ReadInput reader(0);
        reader.check_ntype_flag = false;
        Parameter param;
        reader.read_parameters(param, filename);
        const std::vector<double> expected = amplitudes.empty() ? std::vector<double>{0.25, 0.25, 0.25}
                                                                : std::vector<double>{2, -0.5, 7};
        EXPECT_EQ(param.inp.td_efield_amp, expected);
        EXPECT_TRUE(param.inp.td_dipole_moment.empty());
    }
}

TEST_F(InputDomainReaderTest, SelectsDipoleMomentForPeriodicSources)
{
    write_input("esolver_type tddft\ncalculation md\nmd_nstep 1\nsymmetry -1\n"
                "td_stype 3\ntd_dipole_position 1 2 3\ntd_dipole_width 0.5\n"
                "td_efield_amp 9\ntd_dipole_moment -0.5\n");
    ModuleIO::ReadInput reader(0);
    reader.check_ntype_flag = false;
    Parameter param;
    reader.read_parameters(param, filename);
    EXPECT_EQ(param.inp.td_efield_amp, std::vector<double>{9.0});
    EXPECT_EQ(param.inp.td_dipole_moment, std::vector<double>{-0.5});
}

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

TEST_F(InputDomainReaderTest, RejectsMalformedAndOutOfDomainExplicitValues)
{
    for (const std::string value : {"3", "0", "-1", "2abc", "2.0", "2 4", "999999999999999999999"})
    {
        const std::string values = "nspin " + value + "\n";
        const std::string output = reject_input(values);
        EXPECT_NE(output.find("supplied '" + value + "'"), std::string::npos);
        EXPECT_NE(output.find("Expected one Integer from {1, 2, 4}"), std::string::npos);
        EXPECT_NE(output.find("input-main.html#nspin"), std::string::npos);
        EXPECT_NE(output.find(filename), std::string::npos);
    }
    const std::string output = reject_input("gga_grad 3\n");
    EXPECT_NE(output.find("Expected one Integer from {0, 1, 2}"), std::string::npos);
    EXPECT_NE(output.find("input-main.html#gga-grad"), std::string::npos);

    const std::string exx_output = reject_input("device_exx ddla\n", "lcao");
    EXPECT_NE(exx_output.find("Invalid INPUT parameter 'device_exx': supplied 'ddla'."), std::string::npos);
    EXPECT_NE(exx_output.find("Expected one String from {cpu, gpu}."), std::string::npos);
}

TEST_F(InputDomainReaderTest, CalculationRequirementsSupplyForcesAndRejectExplicitConflicts)
{
    for (const std::pair<std::string, bool>& mode : std::vector<std::pair<std::string, bool>>{
             {"md", true}, {"relax", true}, {"cell-relax", true},
             {"get_wf", false}, {"get_pchg", false}, {"get_s", false}})
    {
        SCOPED_TRACE(mode.first);
        const std::string context = "calculation " + mode.first + "\nmd_tfirst 300\n";
        const std::string basis = mode.second ? "pw" : "lcao";
        const std::string required = mode.second ? "true" : "false";
        const std::string conflict = mode.second ? "false" : "true";
        for (const bool explicit_value : {false, true})
        {
            const std::string force = explicit_value ? "cal_force " + required + "\n" : "";
            const std::string fields = force + context;
            write_input(fields, basis);
            ModuleIO::ReadInput reader(0);
            reader.check_ntype_flag = false;
            Parameter input;
            reader.read_parameters(input, filename);
            EXPECT_EQ(input.inp.cal_force, mode.second);
            EXPECT_EQ(reader.is_explicit("cal_force"), explicit_value);
        }
        const std::string fields = context + "cal_force " + conflict + "\n";
        const std::string error = reject_input(fields, basis);
        EXPECT_NE(error.find("calculation=" + mode.first), std::string::npos);
        EXPECT_NE(error.find("cal_force=" + conflict), std::string::npos);
        EXPECT_NE(error.find("Requires cal_force==" + required), std::string::npos);
        const std::string manual
            = "https://abacus.deepmodeling.com/en/latest/advanced/input_files/input-main.html#calculation";
        EXPECT_NE(error.find(manual), std::string::npos);
    }
}

TEST_F(InputDomainReaderTest, BseRequirementsAcceptDefaultsAndRejectExplicitConflicts)
{
    for (const std::string& fields : {"bse_mem_save true\n",
                                     "bse_continue 0\nbse_ri_hartree true\nbse_mem_save true\n"})
    {
        write_input(fields);
        ModuleIO::ReadInput reader(0);
        reader.check_ntype_flag = false;
        Parameter input;
        reader.read_parameters(input, filename);
        EXPECT_EQ(input.inp.bse_continue, 0);
        EXPECT_TRUE(input.inp.bse_ri_hartree);
    }
    for (const std::string& conflict : {"bse_continue 2\n", "bse_ri_hartree false\n"})
    {
        const std::string fields = conflict + "bse_mem_save true\n";
        const std::string error = reject_input(fields);
        EXPECT_NE(error.find("bse_mem_save=true"), std::string::npos);
        EXPECT_NE(error.find("Requires bse_continue==0 and bse_ri_hartree==true"), std::string::npos);
        EXPECT_NE(error.find("input-main.html#bse-mem-save"), std::string::npos);
    }
}

TEST_F(InputDomainReaderTest, InactiveRequirementsPreserveValuesAndExplicitPresence)
{
    for (const std::string& force : {"0", "1"})
    {
        const std::string fields = "socket_driver true\ncal_force " + force
                                  + "\nbse_mem_save false\nbse_continue 2\nbse_ri_hartree false\n";
        write_input(fields);
        ModuleIO::ReadInput reader(0);
        reader.check_ntype_flag = false;
        Parameter input;
        reader.read_parameters(input, filename);
        EXPECT_EQ(input.inp.cal_force, force == "1");
        EXPECT_EQ(input.inp.bse_continue, 2);
        EXPECT_FALSE(input.inp.bse_ri_hartree);
        EXPECT_TRUE(reader.is_explicit("cal_force"));
        EXPECT_TRUE(reader.is_explicit("bse_mem_save"));
        reader.clear();
        EXPECT_FALSE(reader.is_explicit("cal_force"));
        write_input("calculation md\nmd_tfirst 300\n");
        Parameter next;
        reader.read_parameters(next, filename);
        EXPECT_TRUE(next.inp.cal_force);
        EXPECT_FALSE(reader.is_explicit("cal_force"));
    }
    const std::string error = reject_input("calculation md\ncal_force\n");
    EXPECT_NE(error.find("Invalid INPUT parameter 'cal_force': supplied ''. Expected one Boolean"), std::string::npos);
}

TEST_F(InputDomainReaderTest, NscfRequirementPrecedesOutputFrequencyDefault)
{
    for (const bool explicit_frequency : {false, true})
    {
        const std::string fields = explicit_frequency ? "out_freq_elec 7\ncalculation nscf\n"
                                                     : "calculation nscf\n";
        write_input(fields);
        ModuleIO::ReadInput reader(0);
        reader.check_ntype_flag = false;
        Parameter input;
        reader.read_parameters(input, filename);
        EXPECT_EQ(input.inp.scf_nmax, 1);
        const int expected_frequency = explicit_frequency ? 7 : 1;
        EXPECT_EQ(input.inp.out_freq_elec, expected_frequency);
        EXPECT_FALSE(reader.is_explicit("scf_nmax"));
        EXPECT_EQ(reader.is_explicit("out_freq_elec"), explicit_frequency);
    }
}

TEST_F(InputDomainReaderTest, RequirementsUseNormalizedBasisAndAutomaticChargeExtrapolation)
{
    write_input("calculation nscf\ntowannier90 true\nbx 2\nby 3\nbz 4\n", "lcao_in_pw");
    ModuleIO::ReadInput reader(0);
    reader.check_ntype_flag = false;
    Parameter input;
    reader.read_parameters(input, filename);
    EXPECT_EQ(input.inp.basis_type, "lcao");
    EXPECT_EQ(input.inp.bx, 2);
    EXPECT_EQ(input.inp.by, 3);
    EXPECT_EQ(input.inp.bz, 4);

    write_input("calculation get_wf\nchg_extrap default\n", "lcao");
    ModuleIO::ReadInput next_reader(0);
    next_reader.check_ntype_flag = false;
    Parameter next;
    next_reader.read_parameters(next, filename);
    EXPECT_EQ(next.inp.chg_extrap, "atomic");
    EXPECT_TRUE(next_reader.is_explicit("chg_extrap"));
}

TEST_F(InputDomainReaderTest, SymmetryRequirementUsesResolvedValue)
{
    for (const bool md : {false, true})
    {
        const std::string fields = md ? "calculation md\nmd_tfirst 300\n" : "";
        write_input(fields);
        ModuleIO::ReadInput reader(0);
        reader.check_ntype_flag = false;
        Parameter input;
        reader.read_parameters(input, filename);
        const std::string expected_symmetry = md ? "0" : "1";
        EXPECT_EQ(input.inp.symmetry, expected_symmetry);
        EXPECT_EQ(input.inp.exx_symmetry_realspace, !md);
    }
    const std::string error = reject_input("symmetry default\n");
    EXPECT_NE(error.find("Expected one String from {-1, 0, 1}"), std::string::npos);
    const std::string explicit_conflict = reject_input("calculation md\nmd_tfirst 300\nsymmetry 1\n");
    EXPECT_NE(explicit_conflict.find("symmetry in [-1, 0]"), std::string::npos);
}

TEST_F(InputDomainReaderTest, ExxRequirementFollowsAutomaticCorrectionSelection)
{
    for (const std::string& correction : {"", "exx_singularity_correction default\n",
                                          "exx_singularity_correction limits\n"})
    {
        const std::string fields = "dft_functional hse\n" + correction;
        write_input(fields);
        ModuleIO::ReadInput reader(0);
        reader.check_ntype_flag = false;
        Parameter input;
        reader.read_parameters(input, filename);
        EXPECT_EQ(input.inp.exx_singularity_correction, "limits");
        EXPECT_FALSE(input.inp.exx_gamma_extra);
        EXPECT_FALSE(reader.is_explicit("exx_gamma_extra"));
        const std::string conflict = fields + "exx_gamma_extra true\n";
        const std::string error = reject_input(conflict);
        EXPECT_NE(error.find("exx_singularity_correction=limits"), std::string::npos);
        EXPECT_NE(error.find("Requires exx_gamma_extra==false"), std::string::npos);
    }
}

TEST_F(InputDomainReaderTest, InactiveFixedRequirementsPreserveExplicitValues)
{
    write_input("md_pmode aniso\nmd_pcouple xy\ncal_stress false\ninit_vel false\n"
                "of_wt_rho0 0\nof_hold_rho0 false\nof_kinetic wt\nof_read_kernel true\n"
                "of_full_pw true\nof_full_pw_dim 1\nrdmft_power_alpha 0.75\n");
    ModuleIO::ReadInput reader(0);
    reader.check_ntype_flag = false;
    Parameter input;
    reader.read_parameters(input, filename);
    EXPECT_EQ(input.mdp.md_pcouple, "xy");
    EXPECT_FALSE(input.inp.cal_stress);
    EXPECT_FALSE(input.inp.init_vel);
    EXPECT_FALSE(input.inp.of_hold_rho0);
    EXPECT_TRUE(input.inp.of_read_kernel);
    EXPECT_EQ(input.inp.of_full_pw_dim, 1);
    EXPECT_DOUBLE_EQ(input.inp.rdmft_power_alpha, 0.75);
}

TEST_F(InputDomainReaderTest, ReportsIndependentErrorsTogether)
{
    const std::string output = reject_input("nspin 3\ngga_grad -1\n");
    EXPECT_NE(output.find("Invalid INPUT parameter 'nspin'"), std::string::npos);
    EXPECT_NE(output.find("Invalid INPUT parameter 'gga_grad'"), std::string::npos);
}

TEST_F(InputDomainReaderTest, RejectsAngularMomentumOutputWithSpinorBasis)
{
    const std::string output = reject_input("nspin 4\nout_mat_l 1\n", "lcao");
    EXPECT_NE(output.find("Invalid INPUT parameter 'out_mat_l'"), std::string::npos);
    EXPECT_NE(output.find("nspin = 4"), std::string::npos);
}

TEST_F(InputDomainReaderTest, RejectsMissingValuesIncludingLastLineWithoutNewline)
{
    for (const std::string values : {"nspin\n", "nspin", "gga_grad # missing value\n"})
    {
        const std::string output = reject_input(values);
        EXPECT_NE(output.find("supplied ''"), std::string::npos);
    }
    const std::string output = reject_input("nspin\nnspin 2\n");
    EXPECT_NE(output.find("has been read twice"), std::string::npos);
}

TEST_F(InputDomainReaderTest, PreservesLegacyEmptyValues)
{
    write_input("pseudo_dir\norbital_dir\ndfpt_qfile\nout_pchg\n");
    ModuleIO::ReadInput reader(0);
    reader.check_ntype_flag = false;
    Parameter input;
    reader.read_parameters(input, filename);
    EXPECT_TRUE(input.inp.pseudo_dir.empty());
    EXPECT_TRUE(input.inp.orbital_dir.empty());
    EXPECT_TRUE(input.inp.dfpt_qfile.empty());
    EXPECT_TRUE(input.inp.out_pchg.empty());
}

TEST_F(InputDomainReaderTest, RejectsMalformedRpaCutoffTokens)
{
    for (const std::string cut_name : {"rpa_cut_coulomb", "rpa_cut_radius", "rpa_cut_width"})
    {
        for (const std::string cut_tokens : {"\nscf_nmax 20\n", "", " invalid\n", " 1 2\n"})
        {
            const std::string cut_input = cut_name + cut_tokens;
            const std::string cut_output = reject_input(cut_input);
            const std::string cut_error = "Invalid INPUT parameter '" + cut_name + "'";
            EXPECT_NE(cut_output.find(cut_error), std::string::npos) << cut_input;
        }
    }
    for (const std::string cut_input : {"rpa_cut_coulomb log_erfc extra\n",
                                       "rpa_cut_radius inscribed extra\n",
                                       "rpa_cut_width 1\n", "rpa_cut_width 1.2501\n",
                                       "rpa_cut_width nan\n", "rpa_cut_width inf\n"})
    {
        const std::string cut_output = reject_input(cut_input);
        EXPECT_NE(cut_output.find("Invalid INPUT parameter 'rpa_cut_"), std::string::npos) << cut_input;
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
            const std::string diagnostic = "Invalid INPUT parameter '" + label + "': supplied ''";
            const std::string manual = ModuleIO::input_manual_link(label);
            EXPECT_NE(output.find(diagnostic), std::string::npos);
            EXPECT_NE(output.find("Expected one String."), std::string::npos);
            EXPECT_NE(output.find(manual), std::string::npos);
            EXPECT_NE(output.find(filename), std::string::npos);
        }
    }
}

TEST_F(InputDomainReaderTest, RejectsExtraOrdinaryStringValues)
{
    const std::string output = reject_input("stru_file STRU extra\n");
    EXPECT_NE(output.find("supplied 'STRU extra'"), std::string::npos);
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

TEST_F(InputDomainReaderTest, ReadsWriterOutputWithEmptyOptionalValues)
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
        for (const std::string& mode : modes)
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
    EXPECT_NE(output.find("Invalid INPUT parameter 'calculation': supplied ''"), std::string::npos);
}

TEST_F(InputDomainReaderTest, RetainsExistingSpinDependencyCheck)
{
    const std::string output = reject_input("nspin 2\nnoncolin 1\n");
    EXPECT_NE(output.find("Requires nspin==4"), std::string::npos);
}

TEST_F(InputDomainReaderTest, RejectsPrivateSentinelsBeforeDefaultResolution)
{
    for (const std::string value : {"-1", "0", "3", "1abc"})
    {
        const std::string output = reject_input("scf_thr_type " + value + "\n");
        EXPECT_NE(output.find("supplied '" + value + "'"), std::string::npos);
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
        EXPECT_NE(output.find("Invalid INPUT parameter"), std::string::npos) << example.first;
        EXPECT_NE(output.find("input-main.html#" + example.second), std::string::npos) << example.first;
    }
    // The legacy nupdown reset used to erase this conflicting explicit value.
    const std::string output = reject_input("nupdown 1\nnspin 1\n");
    EXPECT_NE(output.find("nupdown=1"), std::string::npos);
    EXPECT_NE(output.find("Requires nupdown==0"), std::string::npos);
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
    const ModuleIO::ParameterMetadata calculation = ModuleIO::ParameterHelp::get_metadata("calculation");
    EXPECT_NE(calculation.requirements.find("When calculation in [md, relax, cell-relax]: require cal_force==true"),
              std::string::npos);
    EXPECT_NE(calculation.requirements.find("When calculation in [get_wf, get_pchg, get_s]: require cal_force==false"),
              std::string::npos);
    EXPECT_EQ(calculation.requirements.find("md_type"), std::string::npos);
    EXPECT_EQ(calculation.requirements.find("md_tfirst"), std::string::npos);
    EXPECT_EQ(calculation.requirements.find("md_restart"), std::string::npos);
    for (const std::pair<std::string, std::string>& rule :
         std::vector<std::pair<std::string, std::string>>{
             {"esolver_type", "When esolver_type in [lj, dp] and calculation==md: require cal_stress==true"},
             {"md_type", "When md_type in [msst, npt] and calculation==md: require cal_stress==true"},
             {"md_tfirst", "When md_tfirst<0 and calculation==md: require init_vel==true"},
             {"md_restart", "When md_restart==true and calculation==md: require init_vel==true"}})
    {
        const ModuleIO::ParameterMetadata owner = ModuleIO::ParameterHelp::get_metadata(rule.first);
        EXPECT_NE(owner.requirements.find(rule.second), std::string::npos) << rule.first;
    }
    const ModuleIO::ParameterMetadata bse = ModuleIO::ParameterHelp::get_metadata("bse_mem_save");
    EXPECT_NE(bse.requirements.find("When bse_mem_save==true: require bse_continue==0 and bse_ri_hartree==true"),
              std::string::npos);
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
}

TEST_F(InputDomainReaderTest, LayeredDeltaSpinDefaultsUseResolvedThresholdAndPreserveRequests)
{
    for (const std::string threshold : {"", "scf_thr 1e-9\n"})
    {
        const std::string fields = "nspin 2\nsc_mag_switch true\nsc_scf_thr 10\n" + threshold;
        write_input(fields);
        ModuleIO::ReadInput reader(0);
        reader.check_ntype_flag = false;
        Parameter input;
        reader.read_parameters(input, filename);
        EXPECT_DOUBLE_EQ(input.inp.scf_thr, 1e-9);
        EXPECT_DOUBLE_EQ(input.inp.mixing_restart, 1e-10);
        EXPECT_FALSE(reader.is_explicit("mixing_restart"));
    }
    for (const std::string restart : {"0", "0.02", "0.001"})
    {
        for (const bool reverse : {false, true})
        {
            const std::string request = "mixing_restart " + restart + "\n";
            const std::string context = "nspin 2\nsc_mag_switch true\nsc_scf_thr 0.001\n";
            const std::string fields = reverse ? request + context : context + request;
            write_input(fields);
            ModuleIO::ReadInput reader(0);
            reader.check_ntype_flag = false;
            Parameter input;
            reader.read_parameters(input, filename);
            const double expected = std::stod(restart);
            EXPECT_DOUBLE_EQ(input.inp.mixing_restart, expected);
            EXPECT_TRUE(reader.is_explicit("mixing_restart"));
        }
    }
}

TEST_F(InputDomainReaderTest, LayeredDefaultsPreserveLegalZeroFalseAndNegativeValues)
{
    write_input("mixing_beta 0\ncal_force false\ncal_stress false\n"
                "scf_ene_thr -1\nscf_os_thr -0.02\nmd_pfirst 2\nmd_plast -7\n");
    ModuleIO::ReadInput reader(0);
    reader.check_ntype_flag = false;
    Parameter input;
    reader.read_parameters(input, filename);
    EXPECT_DOUBLE_EQ(input.inp.mixing_beta, 0.0);
    EXPECT_FALSE(input.inp.cal_force);
    EXPECT_FALSE(input.inp.cal_stress);
    EXPECT_DOUBLE_EQ(input.inp.scf_ene_thr, -1.0);
    EXPECT_DOUBLE_EQ(input.inp.scf_os_thr, -0.02);
    EXPECT_DOUBLE_EQ(input.mdp.md_plast, -7.0);
    EXPECT_TRUE(reader.is_explicit("md_plast"));

    reader.clear();
    write_input("md_pfirst -3\n");
    Parameter omitted;
    reader.read_parameters(omitted, filename);
    EXPECT_DOUBLE_EQ(omitted.mdp.md_plast, -3.0);
    EXPECT_FALSE(reader.is_explicit("md_plast"));
}

TEST_F(InputDomainReaderTest, LayeredCutoffsSelectForwardAndReverseDependencies)
{
    struct Cutoffs
    {
        std::string fields;
        double wavefunctions;
        double density;
    };
    const std::vector<Cutoffs> cases = {
        {"", 50.0, 200.0}, {"ecutwfc 30\n", 30.0, 120.0},
        {"ecutrho 320\n", 80.0, 320.0}, {"ecutrho 320\necutwfc 40\n", 40.0, 320.0},
        {"ecutwfc 40\necutrho 320\n", 40.0, 320.0}};
    for (const Cutoffs& test : cases)
    {
        std::ofstream out(filename);
        out << "INPUT_PARAMETERS\nntype 1\n" << test.fields;
        out.close();
        ModuleIO::ReadInput reader(0);
        reader.check_ntype_flag = false;
        Parameter input;
        reader.read_parameters(input, filename);
        EXPECT_DOUBLE_EQ(input.inp.ecutwfc, test.wavefunctions);
        EXPECT_DOUBLE_EQ(input.inp.ecutrho, test.density);
        const bool double_grid = test.density > 4.0 * test.wavefunctions;
        EXPECT_EQ(input.globalv.double_grid, double_grid);
    }
    for (const std::string fields : {"basis_type lcao\n", "basis_type lcao\necutrho 320\n"})
    {
        std::ofstream out(filename);
        out << "INPUT_PARAMETERS\nntype 1\n" << fields;
        out.close();
        ModuleIO::ReadInput reader(0);
        reader.check_ntype_flag = false;
        Parameter input;
        reader.read_parameters(input, filename);
        const double expected = reader.is_explicit("ecutrho") ? 80.0 : 100.0;
        EXPECT_DOUBLE_EQ(input.inp.ecutwfc, expected);
        const double expected_rho = 4.0 * expected;
        EXPECT_DOUBLE_EQ(input.inp.ecutrho, expected_rho);
    }
}

TEST_F(InputDomainReaderTest, LayeredScfAndMagneticDefaultsReplaceIndividualResetHooks)
{
    for (const std::string basis : {"pw", "lcao"})
    {
        for (const std::string calculation : {"scf", "nscf"})
        {
            const std::string fields = "calculation " + calculation + "\n";
            write_input(fields, basis);
            ModuleIO::ReadInput reader(0);
            reader.check_ntype_flag = false;
            Parameter input;
            reader.read_parameters(input, filename);
            const double pw_threshold = calculation == "nscf" ? 1e-6 : 1e-9;
            const double threshold = basis == "lcao" ? 1e-7 : pw_threshold;
            const int threshold_type = basis == "lcao" ? 2 : 1;
            EXPECT_DOUBLE_EQ(input.inp.scf_thr, threshold);
            EXPECT_EQ(input.inp.scf_thr_type, threshold_type);
        }
    }
    for (const double beta : {0.3, 0.5})
    {
        const std::string fields = "nspin 2\nmixing_beta " + std::to_string(beta) + "\n";
        write_input(fields);
        ModuleIO::ReadInput reader(0);
        reader.check_ntype_flag = false;
        Parameter input;
        reader.read_parameters(input, filename);
        const double expected = beta <= 0.4 ? 4.0 * beta : 1.6;
        EXPECT_DOUBLE_EQ(input.inp.mixing_beta_mag, expected);
    }
    std::ofstream out(filename);
    out << "INPUT_PARAMETERS\nntype 1\nbasis_type lcao_in_pw\n"
           "towannier90 true\ncalculation nscf\n";
    out.close();
    ModuleIO::ReadInput reader(0);
    reader.check_ntype_flag = false;
    Parameter normalized;
    reader.read_parameters(normalized, filename);
    EXPECT_EQ(normalized.inp.basis_type, "lcao");
    EXPECT_DOUBLE_EQ(normalized.inp.scf_thr, 1e-7);
    EXPECT_DOUBLE_EQ(normalized.inp.ecutwfc, 100.0);
}

TEST_F(InputDomainReaderTest, LayeredRequirementsFeedLaterDefaultsAndRejectExplicitConflicts)
{
    write_input("calculation nscf\n");
    ModuleIO::ReadInput reader(0);
    reader.check_ntype_flag = false;
    Parameter nscf;
    reader.read_parameters(nscf, filename);
    EXPECT_EQ(nscf.inp.scf_nmax, 1);
    EXPECT_EQ(nscf.inp.out_freq_elec, 1);
    EXPECT_DOUBLE_EQ(nscf.inp.scf_thr, 1e-6);

    for (const std::string ensemble : {"npt", "msst"})
    {
        const std::string fields = "calculation md\nmd_tfirst 300\nmd_type " + ensemble + "\n";
        write_input(fields);
        ModuleIO::ReadInput md_reader(0);
        md_reader.check_ntype_flag = false;
        Parameter md;
        md_reader.read_parameters(md, filename);
        EXPECT_TRUE(md.inp.cal_stress);
        EXPECT_TRUE(md.inp.cal_force);
        const std::string conflict = fields + "cal_stress false\n";
        const std::string error = reject_input(conflict);
        EXPECT_NE(error.find("Requires cal_stress==true"), std::string::npos);
    }
    const std::string error = reject_input("calculation nscf\nscf_nmax 100\n");
    EXPECT_NE(error.find("Requires scf_nmax==1"), std::string::npos);
}

TEST_F(InputDomainReaderTest, LayeredDefaultsRejectInvalidTokensBeforeDerivation)
{
    for (const std::string value : {"-1", "nan", "1junk", "", "0 1"})
    {
        const std::string fields = "nspin 2\nsc_mag_switch true\nmixing_restart " + value + "\n";
        const std::string error = reject_input(fields);
        EXPECT_NE(error.find("mixing_restart"), std::string::npos);
        EXPECT_NE(error.find("input-main.html#mixing-restart"), std::string::npos);
    }
    const std::string error = reject_input("ecutrho 0\n");
    EXPECT_NE(error.find("Expected one finite Real satisfying value>0"), std::string::npos);
}

TEST_F(InputDomainReaderTest, LayeredDefaultsRoundTripThroughWrittenInput)
{
    write_input("nspin 2\nsc_mag_switch true\nsc_scf_thr 10\nmd_pfirst -3\n");
    ModuleIO::ReadInput reader(0);
    reader.check_ntype_flag = false;
    Parameter first;
    reader.read_parameters(first, filename);
    const std::string written = filename + ".written";
    reader.write_parameters(first, written);
    ModuleIO::ReadInput rereader(0);
    rereader.check_ntype_flag = false;
    Parameter second;
    rereader.read_parameters(second, written);
    EXPECT_DOUBLE_EQ(second.inp.mixing_restart, first.inp.mixing_restart);
    EXPECT_DOUBLE_EQ(second.inp.scf_thr, first.inp.scf_thr);
    EXPECT_DOUBLE_EQ(second.inp.ecutrho, first.inp.ecutrho);
    EXPECT_DOUBLE_EQ(second.mdp.md_plast, first.mdp.md_plast);
}

TEST_F(InputDomainReaderTest, DefaultMetadataComesFromExecutableDeclarations)
{
    const ModuleIO::ParameterMetadata restart = ModuleIO::ParameterHelp::get_metadata("mixing_restart");
    EXPECT_NE(restart.default_value.find("0.1*scf_thr"), std::string::npos);
    const ModuleIO::ParameterMetadata pressure = ModuleIO::ParameterHelp::get_metadata("md_plast");
    EXPECT_EQ(pressure.default_value, "md_pfirst");
    const ModuleIO::ParameterMetadata spin = ModuleIO::ParameterHelp::get_metadata("sc_scf_thr");
    const ModuleIO::ParameterMetadata drop = ModuleIO::ParameterHelp::get_metadata("sc_drop_thr");
    EXPECT_EQ(spin.default_value, "0.001");
    EXPECT_EQ(drop.default_value, "0.001");
    const ModuleIO::ParameterMetadata stress = ModuleIO::ParameterHelp::get_metadata("cal_stress");
    EXPECT_NE(stress.default_value.find("required by md_type"), std::string::npos);
    std::ostringstream yaml;
    ModuleIO::ParameterHelp::generate_yaml(yaml);
    const std::string dump = yaml.str();
    EXPECT_NE(dump.find("default_resolution:"), std::string::npos);
    EXPECT_NE(dump.find("supplied: ecutrho"), std::string::npos);
    EXPECT_NE(dump.find("required_by: md_type"), std::string::npos);
    EXPECT_NE(dump.find("inactive: true"), std::string::npos);
}

TEST_F(InputDomainReaderTest, EveryRegistrationResolvesIndependentlyOfStorageInitializers)
{
    write_input("");
    ModuleIO::ReadInput baseline_reader(0);
    baseline_reader.check_ntype_flag = false;
    Parameter baseline;
    baseline_reader.read_parameters(baseline, filename);
    ModuleIO::ReadInput changed_reader(0);
    changed_reader.check_ntype_flag = false;
    Parameter changed;
    const std::vector<std::pair<std::string, ModuleIO::Input_Item>>& registry = changed_reader.get_input_lists();
    EXPECT_EQ(registry.size(), 641u);
    for (const std::pair<std::string, ModuleIO::Input_Item>& entry : registry)
    {
        ASSERT_TRUE(entry.second.defaults.enabled()) << entry.first;
        ASSERT_TRUE(entry.second.domain.assignable()) << entry.first;
        EXPECT_FALSE(static_cast<bool>(entry.second.reset_value)) << entry.first;
        ModuleIO::InputValue poisoned = entry.second.domain.value(baseline);
        const ModuleIO::AvailabilityValueKind kind = poisoned.kind;
        if (kind == ModuleIO::AvailabilityValueKind::Boolean) { poisoned.numbers[0] = 1 - poisoned.numbers[0]; }
        else
        {
            for (double& value : poisoned.numbers) { value = value == 7 ? 11 : 7; }
        }
        for (std::string& value : poisoned.strings) { value += "-storage-is-not-a-default"; }
        if (kind == ModuleIO::AvailabilityValueKind::StringVector && poisoned.strings.empty())
        {
            poisoned.strings.push_back("storage-is-not-a-default");
        }
        if ((kind == ModuleIO::AvailabilityValueKind::IntegerVector
             || kind == ModuleIO::AvailabilityValueKind::RealVector) && poisoned.numbers.empty())
        {
            poisoned.numbers.push_back(7);
        }
        entry.second.domain.assign(changed, poisoned);
    }
    for (const std::pair<std::string, ModuleIO::Input_Item>& entry : registry)
    {
        const ModuleIO::InputValue expected = entry.second.domain.value(baseline);
        const ModuleIO::InputValue poisoned = entry.second.domain.value(changed);
        ASSERT_NE(poisoned.format(), expected.format()) << entry.first;
    }
    changed_reader.read_parameters(changed, filename);
    for (const std::pair<std::string, ModuleIO::Input_Item>& entry : registry)
    {
        const ModuleIO::InputValue expected = entry.second.domain.value(baseline);
        const ModuleIO::InputValue actual = entry.second.domain.value(changed);
        EXPECT_EQ(actual.format(), expected.format()) << entry.first;
    }
}

TEST_F(InputDomainReaderTest, CoupledTimeStepsFollowPresenceAndRejectConflicts)
{
    const std::string setup = "calculation md\nesolver_type tddft\nmd_tfirst 300\nestep_per_md 4\n";
    for (const std::string& fields : {"", "md_dt 1\n", "td_dt 0.25\n", "td_dt 0.25\nmd_dt 1\n"})
    {
        write_input(setup + fields);
        ModuleIO::ReadInput reader(0);
        reader.check_ntype_flag = false;
        Parameter input;
        reader.read_parameters(input, filename);
        EXPECT_DOUBLE_EQ(input.mdp.md_dt, 1.0);
        EXPECT_DOUBLE_EQ(input.inp.td_dt, 0.25);
        EXPECT_DOUBLE_EQ(input.mdp.md_tfreq, 0.025);
        EXPECT_DOUBLE_EQ(input.mdp.md_pfreq, 0.0025);
    }
    const std::string conflict = reject_input(setup + "md_dt 1\ntd_dt 0.2\n");
    EXPECT_NE(conflict.find("md_dt must equal td_dt * estep_per_md"), std::string::npos);
}

TEST_F(InputDomainReaderTest, UnitAliasesAreIndependentOfLineOrder)
{
    for (const std::string& fields : {"smearing_sigma_temp 300\nforce_thr_ev 0.03\n",
                                     "force_thr_ev 0.03\nsmearing_sigma_temp 300\n"})
    {
        write_input(fields);
        ModuleIO::ReadInput reader(0);
        reader.check_ntype_flag = false;
        Parameter input;
        reader.read_parameters(input, filename);
        EXPECT_DOUBLE_EQ(input.inp.smearing_sigma, 300 * 3.166815e-6);
        EXPECT_NEAR(input.inp.force_thr, 0.03 / 13.6058 * 0.529177, 1e-16);
    }
    const std::string sigma_error = reject_input("smearing_sigma 0\nsmearing_sigma_temp 300\n");
    EXPECT_NE(sigma_error.find("inconsistent widths"), std::string::npos);
    const std::string force_error = reject_input("force_thr 0.1\nforce_thr_ev 0.2\n");
    EXPECT_NE(force_error.find("inconsistent thresholds"), std::string::npos);
}

TEST_F(InputDomainReaderTest, PresetsPreserveExplicitZeroFalseAndVectorValues)
{
    write_input("of_ml_tanhp false\nof_ml_chi_p 0\n"
                "of_ml_kernel_scaling 0.5\nof_ml_kernel_file custom.kernel\n");
    ModuleIO::ReadInput reader(0);
    reader.check_ntype_flag = false;
    Parameter input;
    reader.read_parameters(input, filename);
    EXPECT_FALSE(input.inp.of_ml_tanhp);
    EXPECT_DOUBLE_EQ(input.inp.of_ml_chi_p, 0);
    EXPECT_EQ(input.inp.of_ml_kernel_scaling, std::vector<double>{0.5});
    EXPECT_EQ(input.inp.of_ml_kernel_file, std::vector<std::string>{"custom.kernel"});

    // ML execution is deliberately unavailable in this serial reader target.
    // Exercise the same registered declarations, with no capability bypass.
    std::vector<ModuleIO::DefaultNode> nodes;
    for (const std::pair<std::string, ModuleIO::Input_Item>& entry : reader.get_input_lists())
    {
        ModuleIO::DefaultNode node;
        node.name = entry.first;
        node.kind = entry.second.domain.kind();
        node.defaults = entry.second.defaults;
        nodes.push_back(node);
    }
    ModuleIO::InputValues supplied;
    const std::string preset = "mpn";
    supplied["of_kinetic"] = ModuleIO::InputValue(preset);
    supplied["of_ml_tanhp"] = ModuleIO::InputValue(false);
    supplied["of_ml_chi_p"] = ModuleIO::InputValue(0.0);
    const ModuleIO::InputValues resolved = ModuleIO::resolve_input_defaults(nodes, supplied);
    EXPECT_EQ(resolved.at("of_kinetic").format(), "ml");
    EXPECT_EQ(resolved.at("of_ml_feg").format(), "3");
    EXPECT_EQ(resolved.at("of_ml_tanhp").format(), "false");
    EXPECT_EQ(resolved.at("of_ml_chi_p").format(), "0");
    const std::string invalid_shape = reject_input("of_ml_nkernel 2\nof_ml_kernel 1 1 1\n");
    EXPECT_NE(invalid_shape.find("of_ml_kernel has 3 values; expected 2"), std::string::npos);
}

TEST_F(InputDomainReaderTest, SccsPresetFillsOnlyOmittedScientificParameters)
{
    write_input("imp_sol 2\nsccs_preset water-neutral\nsccs_pressure 0\nsccs_gamma 0\nsccs_epsilon 2\n");
    ModuleIO::ReadInput reader(0);
    reader.check_ntype_flag = false;
    Parameter input;
    reader.read_parameters(input, filename);
    EXPECT_DOUBLE_EQ(input.inp.sccs_pressure, 0);
    EXPECT_DOUBLE_EQ(input.inp.sccs_gamma, 0);
    EXPECT_DOUBLE_EQ(input.inp.sccs_epsilon, 2);
    EXPECT_DOUBLE_EQ(input.inp.sccs_rho_min, 1e-4);
    EXPECT_DOUBLE_EQ(input.inp.sccs_rho_max, 5e-3);
}

TEST_F(InputDomainReaderTest, RuntimeFactsComeFromTheParameterContext)
{
    write_input("diago_proc 0\n");
    ModuleIO::ReadInput reader(0);
    reader.check_ntype_flag = false;
    Parameter input;
    input.set_pal_param(0, 4, 1);
    reader.read_parameters(input, filename);
    EXPECT_EQ(input.inp.diago_proc, 4);
}

TEST_F(InputDomainReaderTest, EveryOptionalTupleUsesItsDeclaredTail)
{
    ModuleIO::ReadInput reader(0);
    reader.check_ntype_flag = false;
    std::string fields;
    int tuples = 0;
    for (const std::pair<std::string, ModuleIO::Input_Item>& entry : reader.get_input_lists())
    {
        if (!entry.second.domain.is_tuple()) { continue; }
        ++tuples;
        const ModuleIO::InputValue& defaults = entry.second.defaults.partial();
        const int required = entry.second.domain.tuple_counts().front();
        fields += entry.first;
        for (int index = 0; index < required; ++index)
        {
            fields += " " + std::to_string(defaults.numbers.at(index));
        }
        fields += "\n";
    }
    // Integer tokens must remain integers; values in these tuples are integral.
    std::size_t suffix = fields.find(".000000");
    while (suffix != std::string::npos)
    {
        fields.erase(suffix, 7);
        suffix = fields.find(".000000");
    }
    EXPECT_EQ(tuples, 45);
    write_input(fields);
    Parameter input;
    reader.read_parameters(input, filename);
    for (const std::pair<std::string, ModuleIO::Input_Item>& entry : reader.get_input_lists())
    {
        if (!entry.second.domain.is_tuple()) { continue; }
        const ModuleIO::InputValue actual = entry.second.domain.value(input);
        EXPECT_EQ(actual.format(), entry.second.defaults.partial().format()) << entry.first;
    }
    const std::string invalid = reject_input("out_chg 1 8junk\n");
    EXPECT_NE(invalid.find("out_chg"), std::string::npos);
}

TEST_F(InputDomainReaderTest, QOAndCorrelatedOrbitalsValidateExplicitConflicts)
{
    write_input("qo_switch true\n", "lcao");
    ModuleIO::ReadInput reader(0);
    reader.check_ntype_flag = false;
    Parameter input;
    reader.read_parameters(input, filename);
    EXPECT_EQ(input.inp.out_hsk.at(0), 1);
    const std::string conflict = reject_input("qo_switch true\nout_hsk 0\n");
    EXPECT_NE(conflict.find("qo_switch requires text out_hsk"), std::string::npos);
    const std::string no_orbitals = reject_input("dft_plus_u 1\norbital_corr -1\n");
    EXPECT_NE(no_orbitals.find("requires at least one correlated"), std::string::npos);
}

TEST_F(InputDomainReaderTest, MigratedFamiliesResolveThroughNormalInput)
{
    struct Scenario
    {
        std::string fields;
        std::string basis;
        std::map<std::string, std::string> expected;
    };
    const std::vector<Scenario> scenarios = {
        {"calculation cell-relax\n", "pw", {{"cell_factor", "2"}, {"relax_nmax", "50"},
            {"chg_extrap", "first-order"}, {"cal_force", "true"}, {"cal_stress", "true"}}},
        {"calculation nscf\n", "pw", {{"init_chg", "file"}, {"out_stru", "0 1"}, {"scf_nmax", "1"}}},
        {"ecutwfc 70\nnx 12\nny 14\nnz 16\n", "pw", {{"bessel_nao_ecut", "70"},
            {"bessel_descriptor_ecut", "70"}, {"ndx", "0"}, {"ndy", "0"}, {"ndz", "0"}}},
        {"ecutwfc 70\n", "lcao", {{"lcao_ecut", "70"}, {"ks_solver", "lapack"}}},
        {"init_wfc file\n", "pw", {{"init_wfc", "file"}, {"init_wfc_file_format", "binary"}}},
        {"init_wfc file\n", "lcao", {{"init_wfc", "file"}, {"init_wfc_file_format", "txt"}}},
        {"suffix defaults\n", "pw", {{"read_file_dir", "OUT.defaults/"}}},
        {"calculation md\nmd_tfirst 300\nmd_dt 0.5\n", "pw", {{"md_tlast", "300"},
            {"md_tfreq", "0.05"}, {"md_pfreq", "0.005"}, {"chg_extrap", "second-order"}}},
        {"vdw_method d2\n", "pw", {{"vdw_s6", "0.75"}, {"vdw_cutoff_radius", "56.6918"}}},
        {"vdw_method d3_bj\n", "pw", {{"vdw_s6", "default"}, {"vdw_s8", "default"},
            {"vdw_a1", "default"}, {"vdw_a2", "default"}, {"vdw_cutoff_radius", "60"}}},
        {"dft_functional hf\n", "pw", {{"exx_fock_alpha", "1"}, {"exx_ccp_rmesh_times", "5"},
            {"exx_singularity_correction", "gygi"}}},
        {"dft_functional hse\n", "pw", {{"exx_erfc_alpha", "0.25"}, {"exx_erfc_omega", "0.11"},
            {"exx_ccp_rmesh_times", "1.5"}, {"exx_singularity_correction", "limits"}}},
        {"dft_plus_u 1\norbital_corr 2\nhubbard_u 3\n", "pw", {{"onsite_radius", "3"}, {"hubbard_u", "3"}}}
    };
    for (const Scenario& scenario : scenarios)
    {
        SCOPED_TRACE(scenario.fields + scenario.basis);
        write_input(scenario.fields, scenario.basis);
        ModuleIO::ReadInput reader(0);
        reader.check_ntype_flag = false;
        Parameter input;
        reader.read_parameters(input, filename);
        for (const std::pair<std::string, ModuleIO::Input_Item>& entry : reader.get_input_lists())
        {
            if (scenario.expected.count(entry.first) != 0)
            {
                const ModuleIO::InputValue actual = entry.second.domain.value(input);
                if (actual.kind == ModuleIO::AvailabilityValueKind::Real)
                {
                    EXPECT_DOUBLE_EQ(actual.numbers.at(0), std::stod(scenario.expected.at(entry.first))) << entry.first;
                }
                else { EXPECT_EQ(actual.format(), scenario.expected.at(entry.first)) << entry.first; }
            }
        }
    }
}

TEST_F(InputDomainReaderTest, GammaRequestMaterializesKpointsAfterResolution)
{
    const std::string kpoints = filename + ".KPT";
    write_input("gamma_only true\nkpoint_file " + kpoints + "\n");
    ModuleIO::ReadInput reader(0);
    reader.check_ntype_flag = false;
    Parameter input;
    reader.read_parameters(input, filename);
    EXPECT_FALSE(input.inp.gamma_only);
    std::ifstream file(kpoints);
    std::string line;
    std::getline(file, line);
    EXPECT_EQ(line, "K_POINTS");
    file.close();
    std::remove(kpoints.c_str());
}

TEST_F(InputDomainReaderTest, CanonicalOutputOverridesLegacyCapabilityRequests)
{
    for (const std::string& fields : {"out_hsr_npz true\nout_hsr 0\n",
                                     "out_hsr 0\nout_hsr_npz true\n"})
    {
        write_input(fields, "lcao");
        ModuleIO::ReadInput reader(0);
        reader.check_ntype_flag = false;
        Parameter input;
        reader.read_parameters(input, filename);
        EXPECT_EQ(input.inp.out_hsr.at(0), 0);
        EXPECT_TRUE(input.inp.out_hsr_npz);
    }
}

TEST_F(InputDomainReaderTest, ExplicitIncompatibleScientificChoicesAreRejected)
{
    const std::string symmetry = reject_input("imp_sol 2\nsccs_solvent_mode full\nsccs_corespread 1 2\nsymmetry 1\n");
    EXPECT_NE(symmetry.find("Per-atom SCCS core widths"), std::string::npos);
    const std::string wavefunction = reject_input("init_wfc random\n", "lcao_in_pw");
    EXPECT_NE(wavefunction.find("lcao_in_pw requires init_wfc nao"), std::string::npos);
    const std::string postprocess = reject_input("calculation get_wf\ninit_wfc atomic\n", "lcao");
    EXPECT_NE(postprocess.find("get_pchg/get_wf require file initialization"), std::string::npos);
    const std::string spin = reject_input("nspin 4\nnupdown -1\n");
    EXPECT_NE(spin.find("Requires nupdown==0"), std::string::npos);
}

TEST_F(InputDomainReaderTest, DeclaredEmptyStringsWorkAtEndOfFile)
{
    for (const std::string& name : {"pseudo_dir", "orbital_dir", "dfpt_qfile", "dfpt_asr"})
    {
        write_input(name);
        ModuleIO::ReadInput reader(0);
        reader.check_ntype_flag = false;
        Parameter input;
        reader.read_parameters(input, filename);
        EXPECT_TRUE(reader.is_explicit(name));
        EXPECT_EQ(input.inp.dfpt_asr, "no");
    }
    write_input("");
    ModuleIO::ReadInput reader(0);
    reader.check_ntype_flag = false;
    Parameter input;
    reader.read_parameters(input, filename);
    EXPECT_TRUE(input.inp.pseudo_dir.empty());
    EXPECT_TRUE(input.inp.orbital_dir.empty());
}

TEST_F(InputDomainReaderTest, RegisteredGpuLayoutUsesTypedBuildAndProcessFacts)
{
    ModuleIO::ReadInput reader(-1);
    std::vector<ModuleIO::DefaultNode> nodes;
    for (const std::pair<std::string, ModuleIO::Input_Item>& entry : reader.get_input_lists())
    {
        ModuleIO::DefaultNode node;
        node.name = entry.first;
        node.kind = entry.second.domain.kind();
        node.defaults = entry.second.defaults;
        nodes.push_back(node);
    }
    ModuleIO::DefaultContext context;
    context.gpu = true;
    context.mpi = true;
    context.processes = 4;
    ModuleIO::InputValues supplied;
    const std::string gpu = "gpu";
    const std::string solver = "bpcg";
    supplied["device"] = ModuleIO::InputValue(gpu);
    supplied["ks_solver"] = ModuleIO::InputValue(solver);
    supplied["bndpar"] = ModuleIO::InputValue(2);
    const ModuleIO::InputValues resolved
        = ModuleIO::resolve_input_defaults(nodes, supplied, context, ModuleIO::DefaultStage::Numerical);
    EXPECT_EQ(resolved.at("kpar").format(), "2");
    supplied["kpar"] = ModuleIO::InputValue(1);
    EXPECT_THROW(ModuleIO::resolve_input_defaults(nodes, supplied, context, ModuleIO::DefaultStage::Numerical),
                 std::invalid_argument);
}

} // namespace
