#ifndef ABACUS_RADIAL_TABLE_H
#define ABACUS_RADIAL_TABLE_H

#include "source_base/parallel_shared_memory.h"
#include <cstddef>
#include <memory>
#include <stdexcept>
#include <vector>

// Private storage for independent updates, or a view into a collectively owned
// immutable table. The enclosing matrix retains the window during local updates.
class RadialTable
{
  public:
    std::size_t size() const { return storage_ ? length_ : local_.size(); }
    std::size_t capacity() const { return storage_ ? length_ : local_.capacity(); }
    double* data() { return storage_ ? storage_->data() + offset_ : local_.data(); }
    const double* data() const { return storage_ ? storage_->data() + offset_ : local_.data(); }
    double& operator[](const std::size_t index) { return data()[index]; }
    const double& operator[](const std::size_t index) const { return data()[index]; }
    const double& at(const std::size_t index) const
    {
        if (index >= size())
        {
            throw std::out_of_range("radial table index");
        }
        return data()[index];
    }
    void bind(const std::shared_ptr<Parallel_Common::SharedDoubleBuffer>& storage,
              const std::size_t offset,
              const std::size_t length)
    {
        if (!storage || offset > storage->size() || length > storage->size() - offset)
        {
            throw std::out_of_range("radial table shared view");
        }
        std::vector<double>().swap(local_);
        storage_ = storage;
        offset_ = offset;
        length_ = length;
    }
    std::vector<double>& local_values()
    {
        if (storage_)
        {
            const double* first = data();
            const double* last = first + length_;
            local_.assign(first, last);
            storage_.reset();
            offset_ = 0;
            length_ = 0;
        }
        return local_;
    }
    void resize(const std::size_t count)
    {
        local_values().resize(count);
    }
    void resize(const std::size_t count, const double value)
    {
        local_values().resize(count, value);
    }

  private:
    std::vector<double> local_;
    std::shared_ptr<Parallel_Common::SharedDoubleBuffer> storage_;
    std::size_t offset_ = 0;
    std::size_t length_ = 0;
};

#endif
