#ifndef ABACUS_PARALLEL_SHARED_MEMORY_H
#define ABACUS_PARALLEL_SHARED_MEMORY_H

#include <cstddef>
#include <cstdint>
#include <memory>

#ifdef __MPI
#include <mpi.h>
#endif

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

} // namespace Parallel_Common

#endif
