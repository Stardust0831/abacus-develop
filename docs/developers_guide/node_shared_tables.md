# Node-shared read-only tables

`source_base/parallel_shared_memory.h` provides `SharedMemoryContext` and
`SharedDoubleBuffer` in `Parallel_Common`. The component manages a contiguous
host array of doubles independently of RI, orbitals, and GPU backends.

Pass the communicator whose ranks build the same data. `build()` splits it
into MPI shared-memory groups, checks the element count and layout identifier,
then invokes the initializer on one rank per group. It publishes the written
array before returning a read-only owner to every participant. Each node has
its own copy; subsequent reads require no collective calls.

```cpp
const Parallel_Common::SharedMemoryContext sharing(calculation_comm);
std::vector<double> private_values;
const std::function<void(double*)> initialize = [&private_values, count](double* values)
{
    if (values == nullptr)
    {
        private_values.resize(count);
        values = private_values.data();
    }
    for (std::size_t i = 0; i < count; ++i)
    {
        values[i] = static_cast<double>(i);
    }
};
const std::shared_ptr<const Parallel_Common::SharedDoubleBuffer> table =
    sharing.build(count, layout_id, initialize);
const double* values = private_values.data();
if (table)
{
    values = table->data();
}
```

A default-constructed context works without MPI. Default contexts, singleton
node groups, empty arrays, and mismatched layouts invoke the initializer with
`nullptr` on each participating rank and return an empty owner. This lets an
existing caller retain its own private storage representation.

The initializer may write only during its callback and must not retain the
writable pointer. Published owners expose only `const double*`; the component
has no update or copy-on-write API. The caller supplies the meaning of the
layout identifier and must ensure matching input values; matching layouts do
not establish matching scientific inputs.

Call `build()` in the same order on all communicator participants. Keep an
owner alive for every view, then release the final owners in the same order
within each shared-memory group, before MPI finalization. Rebuild changed data
as a new buffer. MPI allocation errors and exceptions from a shared initializer
abort the calculation rather than leaving readers waiting for publication.

The RI radial tables are one consumer. Their private, selective-update
compatibility remains in `RadialTable`, outside this component. The component
does not share GPU allocations or arbitrary C++ objects containing pointers.
