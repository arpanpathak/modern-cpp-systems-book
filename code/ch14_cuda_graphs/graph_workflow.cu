// ─────────────────────────────────────────────────────────────────────────────
// graph_workflow.cu - Chapter 14: the CUDA graph lifecycle.
//
// Build (Linux, CUDA 12.x): nvcc -std=c++20 -arch=sm_90 graph_workflow.cu
// Run:   ./a.out
//
// Pattern: capture -> instantiate -> (update) -> replay -> destroy.
// ─────────────────────────────────────────────────────────────────────────────
#include <cuda_runtime.h>
#include <cstdio>
#include <cstdlib>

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

__global__ void scale_kernel(const float* in, float* out, float k, int n)
{
    const int i = blockIdx.x * blockDim.x + threadIdx.x;
    if (i < n)
    {
        out[i] = in[i] * k;
    }
}

int main()
{
    constexpr int kSize = 1 << 18;       // 256K floats
    constexpr int kThreads = 256;

    float* h_in = nullptr;  float* h_out = nullptr;
    CHECK(cudaMallocHost(&h_in,  kSize * sizeof(float)));
    CHECK(cudaMallocHost(&h_out, kSize * sizeof(float)));

    float* d_in  = nullptr;  float* d_out = nullptr;
    CHECK(cudaMalloc(&d_in,  kSize * sizeof(float)));
    CHECK(cudaMalloc(&d_out, kSize * sizeof(float)));

    cudaStream_t stream;
    CHECK(cudaStreamCreate(&stream));

    // 1. CAPTURE: launches on the stream are recorded, not executed.
    cudaGraph_t graph;
    CHECK(cudaStreamBeginCapture(stream, cudaStreamCaptureModeThreadLocal));
    CHECK(cudaMemcpyAsync(d_in, h_in, kSize * sizeof(float),
                          cudaMemcpyHostToDevice, stream));
    scale_kernel<<<(kSize + kThreads - 1) / kThreads, kThreads,
                   0, stream>>>(d_in, d_out, 2.0f, kSize);
    CHECK(cudaMemcpyAsync(h_out, d_out, kSize * sizeof(float),
                          cudaMemcpyDeviceToHost, stream));
    CHECK(cudaStreamEndCapture(stream, &graph));

    // 2. INSTANTIATE: compile the DAG into a device-side execution plan.
    cudaGraphExec_t exec;
    CHECK(cudaGraphInstantiate(&exec, graph, nullptr, nullptr, 0));

    // 3. UPDATE (optional): swap params without recapturing.
    //    cudaGraphExecKernelNodeSetParams(exec, node, &params);

    // 4. REPLAY: one launch for the WHOLE pipeline, ~1-2 us total.
    for (int i = 0; i < 1000; ++i)
    {
        CHECK(cudaGraphLaunch(exec, stream));
    }

    // 5. TEARDOWN: reverse order.
    CHECK(cudaGraphExecDestroy(exec));
    CHECK(cudaGraphDestroy(graph));
    cudaStreamDestroy(stream);
    cudaFree(d_out); cudaFree(d_in);
    cudaFreeHost(h_out); cudaFreeHost(h_in);

    std::printf("graph replayed 1000x; h_out[0] = %f\n", h_out[0]);
    return 0;
}
