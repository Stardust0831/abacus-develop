#include "source_io/module_parameter/read_input.h"

#include "source_base/module_device/device.h"
#include "source_base/tool_quit.h"
#include "source_io/module_parameter/parameter.h"

#include "gmock/gmock.h"
#include "gtest/gtest.h"
#include <cstdio>
#include <fstream>
#include <stdexcept>

// mock
namespace GlobalV
{
int NPROC = 1;
int MY_RANK = 0;
std::ofstream ofs_running;
std::ofstream ofs_warning;
} // namespace GlobalV
namespace ModuleBase
{
void TITLE(const std::string& class_name, const std::string& function_name, const bool disable)
{
}
namespace GlobalFunc
{
bool SCAN_BEGIN(std::ifstream& ifs, const std::string& TargetName, const bool restart, const bool ifwarn)
{
    return false;
}
} // namespace GlobalFunc
namespace Global_File
{
void make_dir_out(const std::string& suffix,
                  const std::string& calculation,
                  const bool& out_dir,
                  const bool& out_wfc_dir,
                  const int rank,
                  const bool& restart,
                  const bool out_alllog,
                  const std::string& global_out_dir,
                  const std::string& global_matrix_dir,
                  const std::string& global_wfc_dir,
                  const std::string& global_mlkedf_descriptor_dir,
                  const std::string& global_deepks_label_elec_dir,
                  const std::string& log_file,
                  const bool of_ml_gene_data,
                  const bool deepks_out_freq_elec)
{
}
} // namespace Global_File
} // namespace ModuleBase

/************************************************
 *  unit test of read_input_test.cpp
 ***********************************************/

/**
 * - Tested Functions:
 *   - Selfconsistent_Read:
 *     - read empty INPUT file and write INPUT.ref back
 *     - read INPUT.ref file again and write INPUT
 *   - Check:
 *     - check_mode = true
 */

class InputTest : public testing::Test
{
  protected:
    void TearDown() override
    {
        set_nproc(1);
    }

    void set_nproc(const int nproc)
    {
        GlobalV::NPROC = nproc;
    }

    void write_input(const std::string& filename, const std::string& parameters)
    {
        std::ofstream input(filename.c_str());
        input << "INPUT_PARAMETERS\n" << parameters;
    }

    void read_parameters(const std::string& filename, const std::string& parameters, Parameter& param)
    {
        write_input(filename, parameters);
        ModuleIO::ReadInput readinput(0);
        readinput.check_ntype_flag = false;
        try
        {
            readinput.read_parameters(param, filename);
        }
        catch (...)
        {
            std::remove(filename.c_str());
            throw;
        }
        EXPECT_EQ(std::remove(filename.c_str()), 0);
    }

    void expect_invalid_input(const std::string& filename,
                              const std::string& parameters,
                              const std::string& reason)
    {
        Parameter param;
        testing::internal::CaptureStdout();
        EXPECT_THROW(read_parameters(filename, parameters, param), std::runtime_error);
        const std::string output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, testing::HasSubstr(reason));
    }

    bool compare_two_files(const std::string& filename1, const std::string& filename2)
    {
        std::ifstream file1(filename1.c_str());
        std::ifstream file2(filename2.c_str());
        EXPECT_TRUE(file1.is_open());
        EXPECT_TRUE(file2.is_open());

        std::string line1, line2;
        int lineNumber = 1;
        bool allpass = true;
        while (std::getline(file1, line1) && std::getline(file2, line2))
        {
            std::istringstream iss1(line1);
            std::istringstream iss2(line2);

            std::string col1_file1, col2_file1;
            std::string col1_file2, col2_file2;

            // read two columns from each file
            iss1 >> col1_file1 >> col2_file1;
            iss2 >> col1_file2 >> col2_file2;

            // compare two columns
            // compare two columns
            if (col1_file1 != col1_file2 || col2_file1 != col2_file2)
            {
                std::cout << "Mismatch found at line " << lineNumber << " in files " << filename1 << " and "
                          << filename2 << std::endl;
                std::cout << "File1: " << col1_file1 << " " << col2_file1 << std::endl;
                std::cout << "File2: " << col1_file2 << " " << col2_file2 << std::endl;
                allpass = false;
            }

            lineNumber++;
        }

        file1.close();
        file2.close();
        return allpass;
    }
};

TEST_F(InputTest, ExplicitPresenceSurvivesDefaults)
{
    const std::string filename = testing::TempDir() + "abacus_explicit_INPUT";
    write_input(filename, "ntype 1\nCAL_FORCE false\nmixing_beta 0\nscf_thr 1e-9\npseudo_dir ./pseudo\n");
    ModuleIO::ReadInput reader(0);
    reader.check_ntype_flag = false;
    Parameter param;
    reader.read_parameters(param, filename);
    EXPECT_TRUE(reader.is_explicit("cal_force"));
    EXPECT_TRUE(reader.is_explicit("CAL_FORCE"));
    EXPECT_TRUE(reader.is_explicit("mixing_beta"));
    EXPECT_TRUE(reader.is_explicit("scf_thr"));
    EXPECT_TRUE(reader.is_explicit("pseudo_dir"));
    EXPECT_FALSE(reader.is_explicit("ecutwfc"));
    EXPECT_FALSE(reader.is_explicit("unknown_keyword"));
    EXPECT_FALSE(param.inp.cal_force);
    EXPECT_DOUBLE_EQ(param.inp.mixing_beta, 0.0);
    EXPECT_DOUBLE_EQ(param.inp.scf_thr, 1e-9);
    for (const std::pair<std::string, ModuleIO::Input_Item>& entry : reader.get_input_lists())
    {
        const ModuleIO::Input_Item copy(entry.second);
        EXPECT_EQ(copy.is_explicit(), entry.second.is_explicit());
    }
    reader.clear();
    EXPECT_FALSE(reader.is_explicit("cal_force"));
    EXPECT_FALSE(reader.is_explicit("pseudo_dir"));
    EXPECT_EQ(std::remove(filename.c_str()), 0);
}

TEST_F(InputTest, ExplicitPresenceIsResetForEachInputFile)
{
    const std::string filename = testing::TempDir() + "abacus_explicit_reuse_INPUT";
    ModuleIO::ReadInput reader(0);
    reader.check_ntype_flag = false;
    write_input(filename, "ntype 1\ncal_force 0\n");
    Parameter first;
    reader.read_parameters(first, filename);
    EXPECT_TRUE(reader.is_explicit("cal_force"));
    write_input(filename, "ntype 1\npseudo_dir ./pseudo");
    Parameter second;
    reader.read_parameters(second, filename);
    EXPECT_FALSE(reader.is_explicit("cal_force"));
    EXPECT_TRUE(reader.is_explicit("pseudo_dir"));
    EXPECT_EQ(std::remove(filename.c_str()), 0);
}

TEST_F(InputTest, RejectsExplicitValuesThatContextWouldOverwrite)
{
    const std::string filename = testing::TempDir() + "abacus_explicit_conflict_INPUT";
    const std::vector<std::pair<std::string, std::string>> cases = {
        {"calculation md\nmd_tfirst 300\ncal_force false\n", "cal_force"},
        {"calculation cell-relax\ncal_stress false\n", "cal_stress"},
        {"calculation md\nmd_tfirst 300\nsymmetry 1\n", "symmetry"},
        {"gamma_only true\n", "gamma_only"},
        {"calculation nscf\nscf_nmax 20\n", "scf_nmax"},
        {"calculation nscf\ninit_chg atomic\n", "init_chg"},
        {"calculation relax\nrelax_nmax -1\n", "relax_nmax"},
        {"bx 2\n", "bx"},
        {"by 2\n", "by"},
        {"bz 2\n", "bz"},
        {"bse_mem_save true\nbse_continue 1\n", "bse_continue"},
        {"bse_mem_save true\nbse_ri_hartree false\n", "bse_ri_hartree"},
        {"deepks_out_unittest true\ndeepks_scf false\n", "deepks_scf"},
        {"deepks_out_unittest true\ndeepks_out_labels 0\n", "deepks_out_labels"},
        {"of_wt_rho0 0.1\nof_hold_rho0 false\n", "of_hold_rho0"},
        {"of_kinetic vw\nof_read_kernel true\n", "of_read_kernel"},
        {"of_full_pw false\nof_full_pw_dim 1\n", "of_full_pw_dim"},
        {"of_ml_nkernel 2\nof_ml_kernel 1 2 3\n", "of_ml_kernel"},
        {"of_kinetic mpn\nof_ml_gamma true\n", "of_ml_gamma"},
        {"of_kinetic cpn5\nof_ml_nkernel 2\n", "of_ml_nkernel"},
        {"dft_functional hf\nrdmft_power_alpha 0.6\n", "rdmft_power_alpha"},
        {"exx_symmetry_realspace true\nsymmetry 0\n", "exx_symmetry_realspace"},
        {"nspin 2\nsc_mag_switch true\nmixing_restart 0\n", "mixing_restart"},
        {"md_prec_level 2\n", "md_prec_level"},
        {"md_pmode iso\nmd_pcouple none\n", "md_pcouple"},
        {"md_dt 1\ntd_dt 0.25\nestep_per_md 2\n", "md_dt"},
        {"force_thr 0.001\nforce_thr_ev 0.1\n", "The following is required:\n  force_thr_ev = 13.6058 * force_thr / 0.529177"},
        {"smearing_sigma 0.1\nsmearing_sigma_temp 1000\n", "The following is required:\n  smearing_sigma = 3.166815e-06 * smearing_sigma_temp"},
        {"smearing_sigma_temp 1000\nsmearing_sigma 0.1\n", "The following is required:\n  smearing_sigma = 3.166815e-06 * smearing_sigma_temp"},
        {"out_hsk 0\nout_mat_hs 1\n", "The following is required:\n  equivalent(out_hsk, out_mat_hs)"},
        {"out_hsr 1\nout_hsr_npz true\n", "The following is required:\n  equivalent(out_hsr, out_hsr_npz)"},
        {"out_mat_tk 0\nout_mat_h_t 1\n", "The following is required:\n  equivalent(out_mat_tk, out_mat_h_t)"},
        {"init_occ_mat 0\nomc 1\n", "The following is required:\n  equivalent(init_occ_mat, omc)"},
        {"out_eband false\nout_eband_terms true\n", "The following is required:\n  equivalent(out_eband, out_eband_terms)"},
        {"qo_strategy all all\n", "qo_strategy"},
        {"qo_basis pswfc\nqo_screening_coeff 0.1 0.2\n", "qo_screening_coeff"},
        {"orbital_corr 2 2\n", "orbital_corr"},
        {"hubbard_u 2 3\n", "hubbard_u"},
        {"abs_wavelen_range 200 300 400\n", "abs_wavelen_range"},
        {"exciton_fixed_coordinate 0 0 0\n", "exciton_fixed_coordinate"},
        {"qo_basis pswfc\nqo_screening_coeff\n", "qo_screening_coeff"},
        {"calculation md\nmd_tfirst 300\nout_level\n", "out_level"},
        {"td_supsine_tstart\n", "td_supsine_tstart"},
        {"td_supsine_tend\n", "td_supsine_tend"},
    };
    for (const std::pair<std::string, std::string>& test : cases)
    {
        SCOPED_TRACE(test.first);
        const std::string values = "ntype 1\n" + test.first;
        expect_invalid_input(filename, values, test.second);
    }
}

TEST_F(InputTest, RequirementValidationDoesNotRepairExplicitForce)
{
    const std::string filename = testing::TempDir() + "abacus_explicit_force_requirement_INPUT";
    const std::string values = "ntype 1\ncalculation md\nmd_tfirst 300\ncal_force false\n";
    Parameter param;
    testing::internal::CaptureStdout();
    EXPECT_THROW(read_parameters(filename, values, param), std::runtime_error);
    const std::string output = testing::internal::GetCapturedStdout();
    EXPECT_FALSE(param.inp.cal_force);
    EXPECT_THAT(output, testing::HasSubstr("calculation = md (explicitly set in INPUT)"));
    EXPECT_THAT(output, testing::HasSubstr("When calculation = md, the following is required:\n  cal_force = true"));
}

TEST_F(InputTest, RejectsExplicitPrivateDefaultSentinels)
{
    const std::string filename = testing::TempDir() + "abacus_explicit_sentinel_INPUT";
    const std::vector<std::string> values = {
        "mixing_beta -1", "mixing_beta_mag -1", "scf_thr -1", "scf_os_ndim 0",
        "ecutwfc 0", "ecutrho 0", "out_freq_ion -1", "out_freq_elec 0",
        "md_nstep -1", "md_dt 0", "td_dt -1", "md_tlast -1", "md_tfreq 0", "md_pfreq 0"
    };
    for (const std::string& value : values)
    {
        SCOPED_TRACE(value);
        const std::string input = "ntype 1\n" + value + "\n";
        expect_invalid_input(filename, input, "INPUT requirement not satisfied for");
    }
}

TEST_F(InputTest, PreservesExplicitValuesAndResolvesOnlyMissingDefaults)
{
    const std::string filename = testing::TempDir() + "abacus_explicit_preserved_INPUT";
    Parameter md;
    const std::string md_values = "ntype 1\ncalculation md\nmd_tfirst 300\nmd_nstep 0\n"
                                  "symmetry -1\nmixing_beta 0\ncal_force true\nout_stru 0\n";
    ASSERT_NO_THROW(read_parameters(filename, md_values, md));
    EXPECT_EQ(md.mdp.md_nstep, 0);
    EXPECT_EQ(md.inp.symmetry, "-1");
    EXPECT_DOUBLE_EQ(md.inp.mixing_beta, 0.0);
    EXPECT_EQ(md.inp.out_stru, 0);
    EXPECT_TRUE(md.inp.cal_force);
    EXPECT_DOUBLE_EQ(md.mdp.md_tlast, 300.0);

    Parameter relax;
    const std::string relax_values = "ntype 1\ncalculation cell-relax\ncell_factor 1.4\n";
    ASSERT_NO_THROW(read_parameters(filename, relax_values, relax));
    EXPECT_DOUBLE_EQ(relax.inp.cell_factor, 1.4);
    EXPECT_TRUE(relax.inp.cal_force);
    EXPECT_TRUE(relax.inp.cal_stress);

    for (const std::string restart : {"", "mixing_restart 1e-10\n"})
    {
        Parameter spin;
        const std::string spin_values = "ntype 1\nnspin 2\nsc_mag_switch true\nsc_scf_thr 10\n" + restart;
        ASSERT_NO_THROW(read_parameters(filename, spin_values, spin));
        EXPECT_DOUBLE_EQ(spin.inp.scf_thr, 1e-9);
        EXPECT_DOUBLE_EQ(spin.inp.mixing_restart, 1e-10);
    }

    for (const std::string widths : {"smearing_sigma 0.003166815\nsmearing_sigma_temp 1000\n",
                                      "smearing_sigma_temp 1000\nsmearing_sigma 0.003166815\n"})
    {
        Parameter smear;
        const std::string input = "ntype 1\n" + widths;
        ASSERT_NO_THROW(read_parameters(filename, input, smear));
        EXPECT_DOUBLE_EQ(smear.inp.smearing_sigma, 0.003166815);
    }

    Parameter derived;
    const std::string derived_values = "ntype 1\nnspin 2\nsc_mag_switch true\nsc_scf_thr 10\n"
                                       "scf_thr 1.23e-9\nmixing_restart 1.23e-10\n";
    ASSERT_NO_THROW(read_parameters(filename, derived_values, derived));
    EXPECT_DOUBLE_EQ(derived.inp.mixing_restart, 1.23e-10);
}

TEST_F(InputTest, ExplicitAutomaticRequestsKeepTheirOriginalTokens)
{
    const std::string filename = testing::TempDir() + "abacus_explicit_auto_INPUT";
    write_input(filename, "ntype 1\ndiago_proc 0\nread_file_dir auto\nchg_extrap default\n");
    ModuleIO::ReadInput reader(0);
    reader.check_ntype_flag = false;
    Parameter param;
    reader.read_parameters(param, filename);
    EXPECT_TRUE(reader.is_explicit("diago_proc"));
    EXPECT_TRUE(reader.is_explicit("read_file_dir"));
    EXPECT_TRUE(reader.is_explicit("chg_extrap"));
    EXPECT_EQ(param.inp.diago_proc, 1);
    EXPECT_EQ(param.inp.chg_extrap, "atomic");
    for (const std::pair<std::string, ModuleIO::Input_Item>& entry : reader.get_input_lists())
    {
        if (entry.first == "read_file_dir") { EXPECT_EQ(entry.second.str_values.front(), "auto"); }
        if (entry.first == "chg_extrap") { EXPECT_EQ(entry.second.str_values.front(), "default"); }
    }
    EXPECT_EQ(std::remove(filename.c_str()), 0);
}

TEST_F(InputTest, ResolvedContextualDefaultsCanBeReadAgain)
{
    const std::string filename = testing::TempDir() + "abacus_explicit_roundtrip_INPUT";
    const std::string written = filename + ".written";
    const std::vector<std::string> cases = {
        "calculation md\nmd_tfirst 300\nmd_dt 0.1234567890123\n",
        "calculation md\nmd_tfirst 300\nesolver_type tddft\ntd_dt 0.1234567890123\nestep_per_md 3\n",
        "calculation nscf\n",
        "nspin 2\nsc_mag_switch true\nsc_scf_thr 10\nscf_thr 1.234567890123e-8\n",
    };
    for (const std::string& values : cases)
    {
        SCOPED_TRACE(values);
        ModuleIO::ReadInput reader(0);
        reader.check_ntype_flag = false;
        const std::string input = "ntype 1\n" + values;
        write_input(filename, input);
        Parameter original;
        ASSERT_NO_THROW(reader.read_parameters(original, filename));
        reader.write_parameters(original, written);
        ModuleIO::ReadInput rereader(0);
        rereader.check_ntype_flag = false;
        Parameter restored;
        EXPECT_NO_THROW(rereader.read_parameters(restored, written));
        EXPECT_DOUBLE_EQ(restored.mdp.md_dt, original.mdp.md_dt);
        if (original.inp.esolver_type == "tddft")
        {
            EXPECT_DOUBLE_EQ(restored.inp.td_dt, original.inp.td_dt);
        }
        EXPECT_EQ(std::remove(filename.c_str()), 0);
        EXPECT_EQ(std::remove(written.c_str()), 0);
    }
}

TEST_F(InputTest, Selfconsistent_Read)
{
    ModuleIO::ReadInput readinput(0);
    readinput.check_ntype_flag = false;
    { // PW
        std::ofstream emptyfile("empty_INPUT");
        emptyfile << "INPUT_PARAMETERS";
        emptyfile.close();
        Parameter param;
        // readinput.read_parameters(param, "./empty_INPUT");
        EXPECT_NO_THROW(readinput.read_parameters(param, "./empty_INPUT"));
        EXPECT_EQ(param.inp.device, "cpu");
        readinput.write_parameters(param, "./my_INPUT1");
        readinput.clear();
        // readinput.read_parameters(param, "./my_INPUT1");
        EXPECT_NO_THROW(readinput.read_parameters(param, "./my_INPUT1"));
        readinput.write_parameters(param, "./my_INPUT2");
        EXPECT_TRUE(compare_two_files("./my_INPUT1", "./my_INPUT2"));
        EXPECT_TRUE(std::remove("./empty_INPUT") == 0);
        EXPECT_TRUE(std::remove("./my_INPUT1") == 0);
        EXPECT_TRUE(std::remove("./my_INPUT2") == 0);
        readinput.clear();
    }
    { // LCAO
        std::ofstream emptyfile("empty_INPUT");
        emptyfile << "INPUT_PARAMETERS\n";
        emptyfile << "basis_type           lcao";
        emptyfile.close();
        Parameter param;
        // readinput.read_parameters(param, "./empty_INPUT");
        EXPECT_NO_THROW(readinput.read_parameters(param, "./empty_INPUT"));
        readinput.write_parameters(param, "./my_INPUT1");
        readinput.clear();
        // readinput.read_parameters(param, "./my_INPUT1");
        EXPECT_NO_THROW(readinput.read_parameters(param, "./my_INPUT1"));
        readinput.write_parameters(param, "./my_INPUT2");
        EXPECT_TRUE(compare_two_files("./my_INPUT1", "./my_INPUT2"));
        EXPECT_TRUE(std::remove("./empty_INPUT") == 0);
        EXPECT_TRUE(std::remove("./my_INPUT1") == 0);
        EXPECT_TRUE(std::remove("./my_INPUT2") == 0);
        readinput.clear();
    }
}

TEST_F(InputTest, RejectAutoDevice)
{
    std::ofstream input("auto_device_INPUT");
    input << "INPUT_PARAMETERS\n"
          << "device auto\n";
    input.close();

    ModuleIO::ReadInput readinput(0);
    readinput.check_ntype_flag = false;
    Parameter param;
    EXPECT_THROW(readinput.read_parameters(param, "./auto_device_INPUT"), std::runtime_error);
    EXPECT_TRUE(std::remove("./auto_device_INPUT") == 0);
}

TEST_F(InputTest, DeviceExxCpuSymmetry)
{
    const std::string filename = testing::TempDir() + "device_exx_cpu_INPUT";
    const std::string input = "basis_type lcao\ndft_functional hse\nks_solver lapack\ndevice_exx cpu\n";
    for (const std::string symmetry : {"", "symmetry 1\n"})
    {
        SCOPED_TRACE(symmetry);
        Parameter param;
        const std::string parameters = input + symmetry;
        ASSERT_NO_THROW(read_parameters(filename, parameters, param));
        EXPECT_EQ(param.inp.device_exx, "cpu");
        EXPECT_EQ(param.inp.symmetry, "1");
        EXPECT_TRUE(param.inp.exx_symmetry_realspace);
    }
}

#ifdef __GPU_RI
TEST_F(InputTest, DeviceExxGpuScfSymmetry)
{
    if (!base_device::information::probe_gpu_availability())
    {
        GTEST_SKIP() << "GPU EXX reader validation requires a visible GPU";
    }
    const std::string filename = testing::TempDir() + "device_exx_gpu_scf_INPUT";
    // The serial reader needs an explicit LAPACK solver; its default GPU
    // eigensolver requires MPI, independently of the EXX device selection.
    const std::string input = "basis_type lcao\ndft_functional hse\nks_solver lapack\ndevice gpu\ndevice_exx gpu\n";
    for (const std::string symmetry :
        {"", "symmetry 1\n", "symmetry 1\nexx_symmetry_realspace 0\n", "symmetry 1\nexx_symmetry_realspace 1\n"})
    {
        SCOPED_TRACE(symmetry);
        Parameter param;
        const std::string parameters = input + symmetry;
        ASSERT_NO_THROW(read_parameters(filename, parameters, param));
        EXPECT_EQ(param.inp.calculation, "scf");
        EXPECT_EQ(param.inp.device_exx, "gpu");
        EXPECT_EQ(param.inp.symmetry, "1");
        const bool realspace = symmetry.find("exx_symmetry_realspace 0") == std::string::npos;
        EXPECT_EQ(param.inp.exx_symmetry_realspace, realspace);
    }
    for (const std::string symmetry : {"0", "-1"})
    {
        SCOPED_TRACE(symmetry);
        Parameter param;
        const std::string parameters = input + "symmetry " + symmetry + "\n";
        ASSERT_NO_THROW(read_parameters(filename, parameters, param));
        EXPECT_EQ(param.inp.device_exx, "gpu");
        EXPECT_EQ(param.inp.symmetry, symmetry);
        EXPECT_FALSE(param.inp.exx_symmetry_realspace);
    }
}

TEST_F(InputTest, DeviceExxGpuMdEffectiveSymmetry)
{
    if (!base_device::information::probe_gpu_availability())
    {
        GTEST_SKIP() << "GPU EXX reader validation requires a visible GPU";
    }
    const std::string filename = testing::TempDir() + "device_exx_gpu_md_INPUT";
    const std::string input = "basis_type lcao\ndft_functional hse\nks_solver lapack\ndevice gpu\ndevice_exx gpu\n"
                              "calculation md\nmd_type nve\nmd_tfirst 300\n";
    Parameter param;
    ASSERT_NO_THROW(read_parameters(filename, input, param));
    EXPECT_EQ(param.inp.calculation, "md");
    EXPECT_EQ(param.inp.device, "gpu");
    EXPECT_EQ(param.inp.device_exx, "gpu");
    EXPECT_EQ(param.inp.symmetry, "0");
    EXPECT_FALSE(param.inp.exx_symmetry_realspace);
}
#endif

TEST_F(InputTest, ValidateRelaxMethodScalar)
{
    for (const std::string method : {"cg", "cg_trad", "bfgs", "bfgs_trad", "sd", "cg_bfgs", "lbfgs"})
    {
        Parameter param;
        EXPECT_NO_THROW(read_parameters("relax_scalar_INPUT", "relax_method " + method + " # comment\n", param));
        EXPECT_EQ(param.inp.relax_method, method);
        EXPECT_EQ(param.inp.uses_simultaneous_relaxation(), method == "cg");

        const std::string output = testing::TempDir() + "relax_scalar_roundtrip_INPUT";
        ModuleIO::ReadInput writer(0);
        writer.write_parameters(param, output);
        ModuleIO::ReadInput reader(0);
        reader.check_ntype_flag = false;
        Parameter restored;
        EXPECT_NO_THROW(reader.read_parameters(restored, output));
        EXPECT_EQ(restored.inp.relax_method, method);
        EXPECT_EQ(std::remove(output.c_str()), 0);
    }
    const std::string invalid_method_message
        = "Expected one String from {cg, cg_trad, bfgs, bfgs_trad, sd, cg_bfgs, lbfgs}.";
    expect_invalid_input("relax_empty_INPUT", "relax_method\n", "count(relax_method) >= 1");
    for (const std::string invalid : {"none", "cg 1", "cg 2", "bfgs 1", "bfgs 2", "sd 1", "cg_trad 1", "cg 2 extra"})
    {
        expect_invalid_input("relax_invalid_INPUT", "relax_method " + invalid + "\n",
                             invalid_method_message);
    }
    expect_invalid_input("relax_new_removed_INPUT", "relax_new 1\n", "Unknown INPUT parameter 'relax_new'");
}

TEST_F(InputTest, ValidateNoncollinearSpin)
{
    Parameter valid_param;
    EXPECT_NO_THROW(read_parameters("noncolin_valid_INPUT", "noncolin 1\nnspin 4\n", valid_param));

    expect_invalid_input("noncolin_missing_nspin_INPUT",
                         "noncolin 1\n",
                         "nspin = 4");
    expect_invalid_input("noncolin_invalid_nspin_INPUT",
                         "noncolin 1\nnspin 2\n",
                         "nspin = 4");
    expect_invalid_input("soc_missing_nspin_INPUT",
                         "lspinorb 1\n",
                         "nspin = 4");
}

TEST_F(InputTest, ValidateSdftStochasticBands)
{
    Parameter all_param;
    EXPECT_NO_THROW(read_parameters("sdft_all_INPUT", "esolver_type sdft\nnbands_sto all\n", all_param));
    EXPECT_EQ(all_param.inp.esolver_type, "sdft");

    Parameter relaxed_limit_param;
    EXPECT_NO_THROW(read_parameters("sdft_relaxed_limit_INPUT",
                                    "esolver_type sdft\nnbands_sto 100001\n",
                                    relaxed_limit_param));
    EXPECT_EQ(relaxed_limit_param.inp.nbands_sto, 100001);

    expect_invalid_input("sdft_zero_INPUT",
                         "esolver_type sdft\nnbands_sto 00\n",
                         "nbands_sto should be in the range of 1 to 1000000 or be all");
    expect_invalid_input("ksdft_zero_INPUT",
                         "esolver_type ksdft\nnbands_sto 0\n",
                         "nbands_sto should be in the range of 1 to 1000000 or be all");
    expect_invalid_input("sdft_fractional_INPUT",
                         "esolver_type sdft\nnbands_sto 1.5\n",
                         "nbands_sto should be in the range of 1 to 1000000 or be all");
}

TEST_F(InputTest, ValidateBandParallelization)
{
    set_nproc(4);
    Parameter valid_param;
    EXPECT_NO_THROW(read_parameters("bndpar_valid_INPUT",
                                    "esolver_type sdft\nnbands_sto all\nkpar 2\nbndpar 2\n",
                                    valid_param));
    EXPECT_EQ(valid_param.inp.bndpar, 2);

    Parameter bpcg_param;
    EXPECT_NO_THROW(read_parameters("bndpar_bpcg_INPUT", "ks_solver bpcg\nbndpar 2\n", bpcg_param));
    EXPECT_EQ(bpcg_param.inp.bndpar, 2);

    expect_invalid_input("bndpar_zero_INPUT", "bndpar 0\n", "bndpar must be greater than 0");
    expect_invalid_input("bndpar_wrong_solver_INPUT",
                         "bndpar 2\n",
                         "bndpar > 1 requires esolver_type=sdft or ks_solver=bpcg");
    expect_invalid_input("bndpar_kpar_not_divisible_INPUT",
                         "esolver_type sdft\nnbands_sto all\nkpar 2\nbndpar 4\n",
                         "The number of processors can not be divided by kpar * bndpar");

    set_nproc(3);
    expect_invalid_input("bndpar_not_divisible_INPUT",
                         "esolver_type sdft\nnbands_sto all\nbndpar 2\n",
                         "The number of processors can not be divided by bndpar");

    set_nproc(1);
    expect_invalid_input("bndpar_too_large_INPUT",
                         "esolver_type sdft\nnbands_sto all\nbndpar 2\n",
                         "bndpar can not exceed the number of MPI processes");
}

TEST_F(InputTest, ValidateLrRequiresNscf)
{
    // esolver_type=lr reads the ground state wave function from a separate SCF run,
    // so it cannot be combined with a self-consistent calculation.
    expect_invalid_input("lr_scf_INPUT",
                         "esolver_type lr\n",
                         "esolver_type=lr requires calculation=nscf");
    expect_invalid_input("lr_explicit_scf_INPUT",
                         "esolver_type lr\ncalculation scf\n",
                         "esolver_type=lr requires calculation=nscf");

    Parameter valid_param;
    EXPECT_NO_THROW(read_parameters("lr_nscf_INPUT",
                                    "esolver_type lr\ncalculation nscf\n",
                                    valid_param));
    EXPECT_EQ(valid_param.inp.esolver_type, "lr");
    EXPECT_EQ(valid_param.inp.calculation, "nscf");
}

TEST_F(InputTest, RejectComplexLrForcesBeforeSCF)
{
    const std::string base = "basis_type lcao\nesolver_type ks-lr\ngamma_only 0\n";
    const std::string reason = "currently require gamma_only=1";
    const std::string cg = base + "cal_force 1\nlr_grad_solver cg\n";
    const std::string lapack = base + "cal_force 1\nlr_grad_solver lapack\n";
    const std::string relax = base + "calculation relax\n";
    expect_invalid_input("complex_force_cg_INPUT", cg, reason);
    expect_invalid_input("complex_force_lapack_INPUT", lapack, reason);
    expect_invalid_input("complex_relax_INPUT", relax, reason);

    Parameter valid;
    const std::string spectra = base + "cal_force 0\n";
    EXPECT_NO_THROW(read_parameters("complex_spectra_INPUT", spectra, valid));
    EXPECT_FALSE(valid.inp.gamma_only);
    EXPECT_FALSE(valid.inp.cal_force);
}

TEST_F(InputTest, ValidateDeepksOutputFrequency)
{
    Parameter default_param;
    EXPECT_NO_THROW(read_parameters("deepks_freq_default_INPUT", "", default_param));
    EXPECT_EQ(default_param.inp.deepks_out_freq_elec, 0);

    Parameter disabled_param;
    EXPECT_NO_THROW(read_parameters("deepks_freq_disabled_INPUT", "deepks_out_freq_elec 0\n", disabled_param));
    EXPECT_EQ(disabled_param.inp.deepks_out_freq_elec, 0);

    expect_invalid_input("deepks_freq_negative_INPUT",
                         "deepks_out_freq_elec -1\n",
                         "INPUT requirement not satisfied for 'deepks_out_freq_elec'.\n\n"
                         "The following is required:\n  Expected one Integer satisfying value>=0.");
    expect_invalid_input("deepks_freq_missing_base_INPUT",
                         "deepks_out_freq_elec 2\n",
                         "deepks_out_base != none");

    Parameter enabled_param;
    testing::internal::CaptureStdout();
    EXPECT_THROW(read_parameters("deepks_freq_enabled_INPUT",
                                 "deepks_out_freq_elec 2\n"
                                 "deepks_out_base pbe\n"
                                 "deepks_out_labels 1\n",
                                 enabled_param),
                 std::runtime_error);
    const std::string output = testing::internal::GetCapturedStdout();
    EXPECT_THAT(output, testing::HasSubstr("please compile with DeePKS"));
    EXPECT_EQ(enabled_param.inp.deepks_out_freq_elec, 2);
}

TEST_F(InputTest, ValidateDiagoProc)
{
    set_nproc(4);

    Parameter full_param;
    EXPECT_NO_THROW(read_parameters("diago_proc_full_INPUT", "diago_proc 0\n", full_param));
    EXPECT_EQ(full_param.inp.diago_proc, 4);

    Parameter subset_param;
    EXPECT_NO_THROW(read_parameters("diago_proc_subset_INPUT", "diago_proc 2\n", subset_param));
    EXPECT_EQ(subset_param.inp.diago_proc, 2);

    expect_invalid_input("diago_proc_negative_INPUT", "diago_proc -1\n", "diago_proc must not be negative");
    expect_invalid_input("diago_proc_oversized_INPUT",
                         "diago_proc 5\n",
                         "diago_proc cannot exceed the number of MPI processes");
}

TEST_F(InputTest, Check)
{
    ModuleIO::ReadInput readinput(0);
    readinput.check_ntype_flag = false;
    {
        std::ofstream emptyfile("empty_INPUT");
        emptyfile << "INPUT_PARAMETERS";
        emptyfile.close();

        Parameter param;
        readinput.read_parameters(param, "./empty_INPUT");
        readinput.write_parameters(param, "./INPUT.ref");
        EXPECT_TRUE(std::remove("./empty_INPUT") == 0);
        readinput.clear();
    }

    Parameter param;
    testing::internal::CaptureStdout();
    EXPECT_EXIT(
        {
            ModuleIO::ReadInput::check_mode = true;
            readinput.read_parameters(param, "./INPUT.ref");
        },
        ::testing::ExitedWithCode(0),
        "");
    std::string output = testing::internal::GetCapturedStdout();
    EXPECT_THAT(output, testing::HasSubstr("INPUT parameters have been successfully checked!"));
    EXPECT_TRUE(std::remove("./INPUT.ref") == 0);
}

TEST_F(InputTest, OutAppFlagParsing)
{
    // numeric modes 0/1/2 are parsed as integers
    {
        Parameter param;
        read_parameters("app_flag_numeric_INPUT", "basis_type lcao\nout_app_flag 2\n", param);
        EXPECT_EQ(param.inp.out_app_flag, 2);
    }
    {
        Parameter param;
        read_parameters("app_flag_zero_INPUT", "basis_type lcao\nout_app_flag 0\n", param);
        EXPECT_EQ(param.inp.out_app_flag, 0);
    }
    // the legacy Boolean spellings remain valid: true-like maps to mode 1,
    // false-like maps to mode 0
    const std::vector<std::pair<std::string, int>> spellings
        = {{"true", 1},
           {"TRUE", 1},
           {"Yes", 1},
           {"ON", 1},
           {".true.", 1},
           {"t", 1},
           {"false", 0},
           {"False", 0},
           {"NO", 0},
           {"off", 0},
           {".false.", 0},
           {"F", 0}};
    for (const std::pair<std::string, int>& spelling : spellings)
    {
        Parameter param;
        read_parameters("app_flag_bool_INPUT", "basis_type lcao\nout_app_flag " + spelling.first + "\n", param);
        EXPECT_EQ(param.inp.out_app_flag, spelling.second) << "spelling: " << spelling.first;
    }
    // values outside 0/1/2 are rejected
    expect_invalid_input("app_flag_oob_INPUT",
                         "basis_type lcao\nout_app_flag 3\n",
                         "out_app_flag should be 0, 1, or 2");
}

TEST_F(InputTest, ExplicitNoccSurvivesUnresolvedElectronNumber)
{
    Parameter parameters;
    read_parameters("nocc_window_INPUT", "basis_type lcao\nesolver_type ks-lr\nnocc 4\n", parameters);
    EXPECT_EQ(parameters.inp.nelec, 0.0);
    EXPECT_EQ(parameters.inp.nbands, 0);
    EXPECT_EQ(parameters.inp.nocc, 4);
}
