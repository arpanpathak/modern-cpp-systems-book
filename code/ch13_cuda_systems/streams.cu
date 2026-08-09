// ─────────────────────────────────────────────────────────────────────────────
// streams.cu - Chapter 13: two streams overlapping copy and compute.
//
// Build (Linux, CUDA 12.x): nvcc -std=c++20 -arch=sm_90 streams.cu -o streams
// Run:   ./streams        (any NVIDIA GPU with compute capability >= 9.0)
// ─────────────────────────────────────────────────────────────────────────────
#include <cuda_runtime.h>
#include <cstdio>
#include <cstdlib>

// CHECK: every CUDA call can fail; systems code checks every one.
#define CHECK(call)                                                       \
    do {                                                                  \
        const cudaError_t err_ = (call);                                  \
        if (err_ != cudaSuccess)                                          \
        {                                                                 \
            std::fprintf(stderr, "CUDA error %s at %s:%d\n",              \
                         cudaGetErrorString(err_), __FILE__, __LINE__);   \
            std::abort();                                                 \
        }                                                                 \
    } while (0)

__global__ void saxpy_kernel(float a, const float* x, float* y, int n)
{
    // One thread per element; guard the tail of a non-multiple-of-256 n.
    const int i = blockIdx.x * blockDim.x + threadIdx.x;
    if (i < n)
    {
        y[i] = a * x[i] + y[i];   // the classic SAXPY
    }
}

int main()
{
    constexpr int kSize = 1 << 20;             // 1M floats
    constexpr int kThreads = 256;

    // Pinned host memory: DMA-able, no staged copy (see 13.4).
    float* h_x;  float* h_y;
    CHECK(cudaMallocHost(&h_x, kSize * sizeof(float)));
    CHECK(cudaMallocHost(&h_y, kSize * sizeof(float)));
    for (int i = 0; i < kSize; ++i) { h_x[i] = 1.0f; h_y[i] = 0.0f; }

    float* d_x;  float* d_y;
    CHECK(cudaMalloc(&d_x, kSize * sizeof(float)));
    CHECK(cudaMalloc(&d_y, kSize * sizeof(float)));

    // Two streams: one for the (slow) copy engine, one for kernels.
    cudaStream_t copy_stream, kernel_stream;
    CHECK(cudaStreamCreate(&copy_stream));
    CHECK(cudaStreamCreate(&kernel_stream));

    // Stage 1 on the copy stream: H->D transfers, in order.
    CHECK(cudaMemcpyAsync(d_x, h_x, kSize * sizeof(float),
                          cudaMemcpyHostToDevice, copy_stream));
    CHECK(cudaMemcpyAsync(d_y, h_y, kSize * sizeof(float),
                          cudaMemcpyHostToDevice, copy_stream));

    // Stage 2 on the kernel stream: waits for the copies via an event.
    cudaEvent_t copied;
    CHECK(cudaEventCreate(&copied));
    CHECK(cudaEventRecord(copied, copy_stream));          // mark "copies done"
    CHECK(cudaStreamWaitEvent(kernel_stream, copied, 0)); // kernel stream waits

    const int blocks = (kSize + kThreads - 1) / kThreads;
    saxpy_kernel<<<blocks, kThreads, 0, kernel_stream>>>(2.0f, d_x, d_y, kSize);

    // Stage 3 back on the copy stream: D->H after the kernel event.
    cudaEvent_t computed;
    CHECK(cudaEventCreate(&computed));
    CHECK(cudaEventRecord(computed, kernel_stream));
    CHECK(cudaStreamWaitEvent(copy_stream, computed, 0));
    CHECK(cudaMemcpyAsync(h_y, d_y, kSize * sizeof(float),
                          cudaMemcpyDeviceToHost, copy_stream));

    // The whole pipeline is asynchronous; this is the only sync point.
    CHECK(cudaStreamSynchronize(kernel_stream));
    CHECK(cudaStreamSynchronize(copy_stream));

    std::printf("streamed SAXPY done: y[0] = %f (expect 2.0)\n", h_y[0]);

    // Teardown: reverse order, every resource released (RAII in Ch. 14).
    cudaEventDestroy(computed);
    cudaEventDestroy(copied);
    cudaStreamDestroy(kernel_stream);
    cudaStreamDestroy(copy_stream);
    cudaFree(d_y); cudaFree(d_x);
    cudaFreeHost(h_y); cudaFreeHost(h_x);
    return 0;
}
