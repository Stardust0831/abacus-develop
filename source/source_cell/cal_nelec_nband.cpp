/**
 * @file cal_nelec_nband.cpp
 * @brief Implementation of electron and band calculation functions.
 */
#include "cal_nelec_nband.h"
#include "source_io/module_parameter/input_default_atomic.h"
#include "source_base/constants.h"
#include "source_base/global_variable.h"

namespace unitcell {

int cal_nlocal(const Atom* atoms, const int ntype, const int nspin)
{
    int nlocal = 0;
    for (int it = 0; it < ntype; ++it)
    {
        const int nlocal_it = atoms[it].nw * atoms[it].na;
        if (nspin != 4)
        {
            nlocal += nlocal_it;
        }
        else
        {
            nlocal += nlocal_it * 2; // zhengdy-soc
        }
    }
    return nlocal;
}

void cal_nelec(const Atom* atoms, const int& ntype, double& nelec, const double nelec_delta)
{
    ModuleBase::TITLE("UnitCell", "cal_nelec");
    double valence = 0.0;
    for (int it = 0; it < ntype; ++it)
    {
        const double contribution = atoms[it].ncpp.zv * atoms[it].na;
        valence += contribution;
    }
    nelec = ModuleIO::resolve_electron_count(nelec, nelec_delta, valence);
    ModuleBase::GlobalFunc::OUT(GlobalV::ofs_running, "Number of electrons", nelec);
}

void cal_nbands(const int& nelec, const int& nlocal, const std::vector<double>& nelec_spin, int& nbands,
                const std::string& esolver_type, const bool lspinorb, const int nspin,
                const std::string& basis_type, const std::string& smearing_method)
{
    if (esolver_type == "sdft")
    {
        return;
    }

    double occupied_bands = static_cast<double>(nelec / ModuleBase::DEGSPIN);
    if (lspinorb == 1) 
    {
        occupied_bands = static_cast<double>(nelec);
    }

    if ((occupied_bands - std::floor(occupied_bands)) > 0.0)
    {
        occupied_bands = std::floor(occupied_bands) + 1.0;
    }

    ModuleBase::GlobalFunc::OUT(GlobalV::ofs_running, "Occupied electronic states", occupied_bands);

    const bool automatic_bands = nbands == 0;
    const double electrons = nspin == 2 ? nelec_spin[0] + nelec_spin[1] : nelec;
    const double imbalance = nspin == 2 ? nelec_spin[0] - nelec_spin[1] : 0.0;
    nbands = ModuleIO::resolve_band_count(nbands, electrons, imbalance, esolver_type,
                                          lspinorb, nspin, basis_type, nlocal);
    if (automatic_bands)
    {
        ModuleBase::GlobalFunc::AUTO_SET("NBANDS", nbands);
    }
    else
    {
        if (nbands < occupied_bands) {
            ModuleBase::WARNING_QUIT("unitcell", "Too few bands!");
        }
        if (nspin == 2)
        {
            if (nbands < nelec_spin[0])
            {
                ModuleBase::GlobalFunc::OUT(GlobalV::ofs_running, "nelec_up", nelec_spin[0]);
                ModuleBase::WARNING_QUIT("ElecState::cal_nbands", "Too few spin up bands!");
            }
            if (nbands < nelec_spin[1])
            {
                ModuleBase::GlobalFunc::OUT(GlobalV::ofs_running, "nelec_down", nelec_spin[1]);
                ModuleBase::WARNING_QUIT("ElecState::cal_nbands", "Too few spin down bands!");
            }
        }
    }

    if (nbands == occupied_bands)
    {
        if (smearing_method != "fixed")
        {
            ModuleBase::WARNING_QUIT("ElecState::cal_nbands", "for smearing, num. of bands > num. of occupied bands");
        }
    }

    if (basis_type == "lcao" || basis_type == "lcao_in_pw")
    {
        if (nbands > nlocal)
        {
            ModuleBase::WARNING_QUIT("ElecState::cal_nbands", 
            "Number of basis (NLOCAL) < Number of electronic states (NBANDS)");
        }
        else
        {
            ModuleBase::GlobalFunc::OUT(GlobalV::ofs_running, "Number of basis (NLOCAL)", nlocal);
        }
    }

    ModuleBase::GlobalFunc::OUT(GlobalV::ofs_running, "Number of electronic states (NBANDS)", nbands);
}

}
