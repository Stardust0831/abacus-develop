#ifndef PARALLEL_COMMON_H
#define PARALLEL_COMMON_H

#ifdef __MPI
#include "mpi.h"
#endif

#include <complex>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

namespace Parallel_Common
{

// The window must outlive its views and be released collectively before MPI finalization.
class SharedDoubleBuffer
{
    friend class SharedMemoryContext;
  public:
    ~SharedDoubleBuffer();
    SharedDoubleBuffer(const SharedDoubleBuffer&) = delete;
    SharedDoubleBuffer& operator=(const SharedDoubleBuffer&) = delete;
    double* data() { return data_; }
    const double* data() const { return data_; }
    std::size_t size() const { return size_; }
    int node_rank() const { return node_rank_; }
    int node_size() const { return node_size_; }
    bool is_writer() const { return node_rank_ == 0; }
    void publish() const;

  private:
    SharedDoubleBuffer() = default;
    double* data_ = nullptr;
    std::size_t size_ = 0;
    int node_rank_ = 0;
    int node_size_ = 1;
#ifdef __MPI
    MPI_Comm node_comm_ = MPI_COMM_NULL;
    MPI_Win window_ = MPI_WIN_NULL;
#endif
};

// A default context retains private storage. The caller supplies its own
// calculation communicator when all participants build identical table layouts.
class SharedMemoryContext
{
  public:
    SharedMemoryContext() = default;
#ifdef __MPI
    explicit SharedMemoryContext(const MPI_Comm parent) : parent_(parent) {}
#endif
    std::shared_ptr<SharedDoubleBuffer> allocate(const std::size_t count,
                                                const std::uint64_t layout) const;

  private:
#ifdef __MPI
    MPI_Comm parent_ = MPI_COMM_NULL;
#endif
};


#ifdef __MPI
inline int comm_rank(const MPI_Comm comm)
{
    int rank = 0;
    MPI_Comm_rank(comm, &rank);
    return rank;
}

inline int comm_size(const MPI_Comm comm)
{
    int size = 0;
    MPI_Comm_size(comm, &size);
    return size;
}
#endif

//(1) bcast array
void bcast_complex_double(std::complex<double>* object, const int n);
void bcast_string(std::string* object, const int n);
void bcast_double(double* object, const int n);
void bcast_int(int* object, const int n);
void bcast_char(char* object, const int n);

//(2) bcast single
void bcast_complex_double(std::complex<double>& object);
void bcast_string(std::string& object);
void bcast_double(double& object);
void bcast_int(int& object);
void bcast_bool(bool& object);

#ifdef __MPI
//(3) bcast single on an explicit communicator, from the communicator's rank 0
void bcast_bool(bool& object, const MPI_Comm& comm);
void bcast_mpi_offset(MPI_Offset& object, const MPI_Comm& comm);
#endif

} // namespace Parallel_Common

#endif
