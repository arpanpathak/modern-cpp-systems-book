// ─────────────────────────────────────────────────────────────────────────────
// device_buffer.hpp - Chapter 13: RAII device memory (Ch. 3, applied to CUDA).
//
// Build: nvcc -std=c++20 -arch=sm_90 test.cpp -o test   (needs CUDA 12.x)
// ─────────────────────────────────────────────────────────────────────────────
#pragma once
#include <cuda_runtime.h>
#include <cstddef>
#include <stdexcept>

class DeviceBuffer
{
public:
    explicit DeviceBuffer(std::size_t bytes)
    {
        // The constructor acquires the device allocation.
        const cudaError_t err = cudaMalloc(&ptr_, bytes);
        if (err != cudaSuccess)
        {
            throw std::runtime_error(cudaGetErrorString(err));
        }
    }

    // Move-only: a device allocation has exactly one owner (Ch. 3).
    DeviceBuffer(DeviceBuffer&& other) noexcept
        : ptr_(other.ptr_) { other.ptr_ = nullptr; }
    DeviceBuffer(const DeviceBuffer&)            = delete;
    DeviceBuffer& operator=(const DeviceBuffer&) = delete;

    ~DeviceBuffer() { if (ptr_) cudaFree(ptr_); }   // release, exactly once

    void* get() const noexcept { return ptr_; }

private:
    void* ptr_ = nullptr;
};
