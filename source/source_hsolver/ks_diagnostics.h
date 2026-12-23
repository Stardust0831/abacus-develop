#ifndef ABACUS_KS_DIAGNOSTICS_H
#define ABACUS_KS_DIAGNOSTICS_H

#include <chrono>
#include <cstdio>
#include <cstdlib>
#ifdef __CUSOLVERMP
#include <cuda_runtime.h>
#include <mpi.h>
#include <unistd.h>
#endif

namespace hsolver
{
inline bool ks_tracing()
{
    return std::getenv("RIRS_KS_TRACE") != nullptr;
}

// The host clock aligns library calls and cudaMemGetInfo with the external
// monitor. Only synchronize the current device at the boundaries of a solve.
inline double ks_trace(const char* phase, const char* method, double start = 0., int state = 0)
{
#ifdef __CUSOLVERMP
    if (!ks_tracing()) return 0.;
    int rank = -1;
    int device = -1;
    char bus[32] = {};
    size_t free_bytes = 0;
    size_t total_bytes = 0;
    MPI_Comm_rank(MPI_COMM_WORLD, &rank);
    if (cudaDeviceSynchronize() != cudaSuccess || cudaGetDevice(&device) != cudaSuccess
        || cudaDeviceGetPCIBusId(bus, sizeof(bus), device) != cudaSuccess
        || cudaMemGetInfo(&free_bytes, &total_bytes) != cudaSuccess)
    {
        std::fprintf(stderr, "KS trace device query failed at %s\n", phase);
        MPI_Abort(MPI_COMM_WORLD, 1);
    }
    const double now = MPI_Wtime();
    const auto stamp = std::chrono::system_clock::now().time_since_epoch();
    const auto nanos = std::chrono::duration_cast<std::chrono::nanoseconds>(stamp).count();
    std::printf("KS_TRACE,%s,%s,%d,%d,%d,%s,%lld,%zu,%zu,%.9f,%d\n", phase, method, rank,
                int(getpid()), device, bus, static_cast<long long>(nanos), free_bytes, total_bytes,
                start ? now - start : 0., state);
    std::fflush(stdout);
    return now;
#else
    return 0.;
#endif
}
}
#endif
