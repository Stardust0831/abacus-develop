#include "parallel_common.h"

#include "source_base/parallel_reduce.h"

#include <cstdlib>
#include <iostream>
#include <limits>

#ifdef __MPI
#include <mpi.h>
#endif

namespace Parallel_Common
{

#ifdef __MPI
/// Broadcast a trivially-copyable buffer of type T on MPI_COMM_WORLD from
/// rank 0. This is the single implementation behind all bcast_* wrappers.
template <typename T>
static void bcast_world_impl(T* object, const int n)
{
    MPI_Bcast(object, n, Parallel_Reduce::MPI_Type<T>::value, 0, MPI_COMM_WORLD);
}
#endif

void bcast_string(std::string& object) // Peize Lin fix bug 2019-03-18
{
#ifdef __MPI
    int size = object.size();
    MPI_Bcast(&size, 1, MPI_INT, 0, MPI_COMM_WORLD);

    int my_rank;
    MPI_Comm_rank(MPI_COMM_WORLD, &my_rank);

    if (0 != my_rank)
    {
        object.resize(size);
    }

    MPI_Bcast(&object[0], size, MPI_CHAR, 0, MPI_COMM_WORLD);
#endif
    return;
}

void bcast_string(std::string* object, const int n) // Peize Lin fix bug 2019-03-18
{
#ifdef __MPI
    for (int i = 0; i < n; i++)
        bcast_string(object[i]);
#endif
    return;
}

void bcast_complex_double(std::complex<double>& object)
{
#ifdef __MPI
    bcast_world_impl(&object, 1);
#endif
}

void bcast_complex_double(std::complex<double>* object, const int n)
{
#ifdef __MPI
    bcast_world_impl(object, n);
#endif
}

void bcast_double(double& object)
{
#ifdef __MPI
    bcast_world_impl(&object, 1);
#endif
}

void bcast_double(double* object, const int n)
{
#ifdef __MPI
    bcast_world_impl(object, n);
#endif
}

void bcast_int(int& object)
{
#ifdef __MPI
    bcast_world_impl(&object, 1);
#endif
}

void bcast_int(int* object, const int n)
{
#ifdef __MPI
    bcast_world_impl(object, n);
#endif
}

void bcast_bool(bool& object)
{
#ifdef __MPI
    bcast_bool(object, MPI_COMM_WORLD);
#endif
}

#ifdef __MPI
void bcast_bool(bool& object, const MPI_Comm& comm)
{
    int swap = object;
    int my_rank;
    MPI_Comm_rank(comm, &my_rank);
    MPI_Bcast(&swap, 1, MPI_INT, 0, comm);
    if (my_rank != 0)
    {
        object = static_cast<bool>(swap);
    }
}
#endif

void bcast_char(char* object, const int n)
{
#ifdef __MPI
    MPI_Bcast(object, n, MPI_CHAR, 0, MPI_COMM_WORLD);
#endif
}

#ifdef __MPI
void bcast_mpi_offset(MPI_Offset& object, const MPI_Comm& comm)
{
    MPI_Bcast(&object, 1, MPI_OFFSET, 0, comm);
}
#endif


#ifdef __MPI
namespace
{
void check_shared_call(const int status, const char* operation, const MPI_Comm comm)
{
    if (status == MPI_SUCCESS)
    {
        return;
    }
    char message[MPI_MAX_ERROR_STRING];
    int length = 0;
    MPI_Error_string(status, message, &length);
    std::cerr << operation << " failed: " << std::string(message, length) << std::endl;
    MPI_Abort(comm, status);
    std::abort();
}
} // namespace
#endif

std::shared_ptr<SharedDoubleBuffer> SharedMemoryContext::allocate(const std::size_t count,
                                                                const std::uint64_t layout) const
{
#ifdef __MPI
    if (parent_ == MPI_COMM_NULL)
    {
        return nullptr;
    }
    MPI_Comm node = MPI_COMM_NULL;
    int status = MPI_Comm_split_type(parent_, MPI_COMM_TYPE_SHARED, 0, MPI_INFO_NULL, &node);
    check_shared_call(status, "MPI_Comm_split_type", parent_);
    MPI_Comm_set_errhandler(node, MPI_ERRORS_RETURN);
    int rank = 0;
    int ranks = 0;
    MPI_Comm_rank(node, &rank);
    MPI_Comm_size(node, &ranks);
    const std::uint64_t description[2] = {static_cast<std::uint64_t>(count), layout};
    std::uint64_t minimum[2];
    std::uint64_t maximum[2];
    status = MPI_Allreduce(description, minimum, 2, MPI_UINT64_T, MPI_MIN, node);
    check_shared_call(status, "shared layout minimum", node);
    status = MPI_Allreduce(description, maximum, 2, MPI_UINT64_T, MPI_MAX, node);
    check_shared_call(status, "shared layout maximum", node);
    const bool compatible = minimum[0] == maximum[0] && minimum[1] == maximum[1];
    if (ranks == 1 || count == 0 || !compatible)
    {
        MPI_Comm_free(&node);
        return nullptr;
    }
    const std::size_t limit = static_cast<std::size_t>(std::numeric_limits<MPI_Aint>::max()) / sizeof(double);
    if (count > limit)
    {
        std::cerr << "Shared radial table size exceeds MPI_Aint: " << count << " doubles" << std::endl;
        MPI_Abort(node, MPI_ERR_COUNT);
        std::abort();
    }
    std::shared_ptr<SharedDoubleBuffer> buffer(new SharedDoubleBuffer());
    buffer->node_comm_ = node;
    buffer->node_rank_ = rank;
    buffer->node_size_ = ranks;
    buffer->size_ = count;
    const std::size_t bytes = count * sizeof(double);
    const MPI_Aint local_bytes = rank == 0 ? static_cast<MPI_Aint>(bytes) : 0;
    const int displacement = sizeof(double);
    void* local = nullptr;
    status = MPI_Win_allocate_shared(local_bytes, displacement, MPI_INFO_NULL, node, &local, &buffer->window_);
    check_shared_call(status, "MPI_Win_allocate_shared", node);
    MPI_Aint queried_bytes = 0;
    int queried_displacement = 0;
    void* shared = nullptr;
    status = MPI_Win_shared_query(buffer->window_, 0, &queried_bytes, &queried_displacement, &shared);
    check_shared_call(status, "MPI_Win_shared_query", node);
    if (queried_bytes != static_cast<MPI_Aint>(bytes) || queried_displacement != displacement || shared == nullptr)
    {
        std::cerr << "Invalid shared radial table mapping" << std::endl;
        MPI_Abort(node, MPI_ERR_OTHER);
        std::abort();
    }
    buffer->data_ = static_cast<double*>(shared);
    status = MPI_Win_lock_all(0, buffer->window_);
    check_shared_call(status, "MPI_Win_lock_all", node);
    return buffer;
#else
    (void)count;
    (void)layout;
    return nullptr;
#endif
}

void SharedDoubleBuffer::publish() const
{
#ifdef __MPI
    int status = MPI_Win_sync(window_);
    check_shared_call(status, "MPI_Win_sync before publication", node_comm_);
    status = MPI_Barrier(node_comm_);
    check_shared_call(status, "shared publication barrier", node_comm_);
    status = MPI_Win_sync(window_);
    check_shared_call(status, "MPI_Win_sync after publication", node_comm_);
#endif
}

SharedDoubleBuffer::~SharedDoubleBuffer()
{
#ifdef __MPI
    if (window_ != MPI_WIN_NULL)
    {
        int finalized = 0;
        MPI_Finalized(&finalized);
        if (finalized)
        {
            std::cerr << "Shared radial window outlived MPI; release table owners before finalization" << std::endl;
            std::abort();
        }
        int status = MPI_Win_unlock_all(window_);
        check_shared_call(status, "MPI_Win_unlock_all", node_comm_);
        status = MPI_Win_free(&window_);
        check_shared_call(status, "MPI_Win_free", node_comm_);
    }
    if (node_comm_ != MPI_COMM_NULL)
    {
        MPI_Comm_free(&node_comm_);
    }
#endif
}

} // namespace Parallel_Common
