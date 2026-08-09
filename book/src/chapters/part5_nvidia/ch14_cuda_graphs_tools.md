# Chapter 14: CUDA Graphs, Streams & the NVIDIA Tools Ecosystem

> *"A CUDA graph is Chapter 9's lesson applied to the driver: if the launch
> sequence is the same every time, stop paying to rebuild it every time."*

Chapter 13 gave the CUDA systems layer: streams, events, memory. This
chapter's problem is the one NVIDIA systems engineers actually fight in
production: **launch overhead**. A kernel that runs in 2 µs but costs 5 µs
to launch is 71% overhead - and real pipelines have *chains* of kernels and
copies. **CUDA Graphs** fix this by capturing the entire sequence once and
replaying it as a single operation, dropping per-node launch costs to
almost nothing. We close with the tools ecosystem - **NVTX** for
profiler-visible tracing, **Nsight Systems** for timelines, **Compute
Sanitizer** for memory checking - because the NVIDIA interview, like this
book, is about *measured* systems, not vibes.

## 14.1 Why Graphs Exist: The Launch-Tax Problem

Every `kernel<<<...>>>` is a driver round-trip: argument marshalling,
kernel resolution, queue enqueue - ~3-10 µs of *host* time per launch.
Chapter 13's streaming pipeline launched one kernel; a real inference or
quant pipeline launches *dozens per item*, and the total host overhead
dwarfs the kernels. The stream/event machinery also pays a subtle tax: each
cross-stream dependency (`cudaStreamWaitEvent`) is itself a launch-shaped
operation the driver must process.

> **Primitive - CUDA graph.** A DAG of work nodes (kernels, memcpys,
> event waits) captured once, instantiated into a device-side execution
> plan, and replayed with a single `cudaGraphLaunch`. Launch overhead
> becomes ~1-2 µs *for the whole graph*, and dependencies are resolved by
> the device scheduler, not the host.

The diagram shows the shape of the fix:

![CUDA graphs: the launch-tax problem, the DAG of kernels/copies/event edges captured once, and cudaGraphLaunch replaying it as one operation; NVTX ranges mark the timeline for Nsight](../../assets/ch14_cuda_graphs.svg)

The systems view: a graph is the *same happens-before structure* as Chapter
13's stream/event pipeline (Chapter 7's edges, drawn explicitly), but
compiled once into device-side scheduling - exactly how a JIT-compiled
database query beats per-row interpretation, and how Chapter 11's pools
beat per-object malloc. **Capture once, replay many.**

## 14.2 The Capture Workflow

The pattern has five steps; the code companion is the full version:

```cpp
// demo/graph_workflow.cpp - the CUDA graph lifecycle (skeleton; needs CUDA)
#include <cuda_runtime.h>

int main()
{
    cudaStream_t stream;
    cudaStreamCreate(&stream);

    // 1. CAPTURE: any launches/waits on the stream are recorded, not run.
    cudaGraph_t graph;
    cudaStreamBeginCapture(stream, cudaStreamCaptureModeThreadLocal);
    //    ... kernel<<<..., stream>>>(); cudaMemcpyAsync(...); ...
    cudaStreamEndCapture(stream, &graph);   // graph now owns the DAG

    // 2. INSTANTIATE: compile the DAG into a device-side executable plan.
    cudaGraphExec_t exec;
    cudaGraphInstantiate(&exec, graph, nullptr, nullptr, 0);

    // 3. UPDATE (optional): swap params (buffers, sizes) without recapture.
    //    cudaGraphExecKernelNodeSetParams(exec, node, &params);

    // 4. REPLAY: one launch, ~1-2 us total.
    for (int i = 0; i < 1000; ++i)
    {
        cudaGraphLaunch(exec, stream);
    }

    // 5. TEARDOWN: destroy in reverse order.
    cudaGraphExecDestroy(exec);
    cudaGraphDestroy(graph);
    cudaStreamDestroy(stream);
    return 0;
}
```

The interview-worthy details of the workflow:

- **Capture mode is stream-local**: only work on the captured stream (and
  streams it waits on, transitively) is recorded. Host-side
  synchronization during capture is an error in thread-local mode.
- **Instantiation is the compile step**: the driver builds the execution
  plan (kernel modules resolved, dependencies scheduled). This is why
  graphs are for *repeated* pipelines - the one-time instantiation cost is
  amortized over replays.
- **Updating beats recapturing**: `cudaGraphExecKernelNodeSetParams` and
  `cudaGraphExecMemcpyNodeSetParams` swap runtime parameters (buffer
  pointers, sizes) between replays without rebuilding the DAG - the graph
  equivalent of reusing a prepared statement.
- **Graphs compose**: a node can itself be a subgraph (`cudaGraphChildGraphNodeGetParams`), giving hierarchical pipelines - and CUDA's newer
  "conditional graphs" even encode device-side branches, for adaptive
  algorithms with fixed launch latency.

## 14.3 Streams, Events, Graphs: The Same Ideas, Three Depths

One table closes the loop between this chapter, Chapter 13, and Chapters
7-9 - and it is the answer to the interview question "how do you order GPU
work?":

| Mechanism | Granularity | Who orders | Cost | Use when |
|---|---|---|---|---|
| Same stream | coarse | the stream (FIFO) | zero (implicit) | simple sequential pipelines |
| Streams + events | medium | host-enforced edges | per-event launch | overlap + explicit dependencies |
| CUDA graphs | fine (DAG) | device scheduler | ~1-2 µs total | repeated pipelines, low latency |

All three are the same happens-before idea; graphs are the *compiled* form.
The NVIDIA systems answer: **default to streams; add events for overlap;
move to graphs when launch overhead shows up in the profiler** - and know
how to measure it (Nsight, below).

## 14.4 NVTX: Making Your Timeline Readable

**NVTX** (NVIDIA Tools Extension) lets *your code* annotate the timeline
that Nsight Systems captures. A few lines turn an anonymous wall of kernel
launches into a named pipeline:

```cpp
// demo/nvtx_ranges.cpp - NVTX ranges: named spans on the profiler timeline
#include <nvtx3/nvToolsExt.h>   // header-only NVTX C++ API (nvtx3)

// RAII range: the annotation lives exactly as long as the scope - the
// same RAII discipline as Chapter 3, applied to profiling.
class NvtxRange
{
public:
    explicit NvtxRange(const char* name)
    {
        nvtx3::scoped_range range(name);   // marks the current thread
        (void)range;
    }
};

void pipeline_stage_decode()  { NvtxRange r("decode");  /* ... */ }
void pipeline_stage_match()   { NvtxRange r("match");   /* ... */ }
void pipeline_stage_publish() { NvtxRange r("publish"); /* ... */ }

int main()
{
    pipeline_stage_decode();
    pipeline_stage_match();
    pipeline_stage_publish();
    return 0;
}
```

Why NVTX matters in interviews and production alike: **the first question
about any slow pipeline is "which stage, and how long?"** - and the answer
comes from ranges, not guesses. NVIDIA engineers live in Nsight Systems
timelines with NVTX ranges marking every pipeline stage; the equivalent of
the flame graphs and `perf` traces of Chapters 10-12, on the GPU side.

## 14.5 The Tools, and the Discipline

The NVIDIA tools ecosystem maps 1:1 onto this book's CPU tooling:

| CPU (this book) | GPU (NVIDIA) | What it catches |
|---|---|---|
| ASan / UBSan (Ch. 1) | Compute Sanitizer (`compute-sanitizer --tool memcheck`) | device OOB, UAF, misaligned access |
| TSan (Ch. 7) | Compute Sanitizer `--tool racecheck` | device data races |
| `perf` / flame graphs (Ch. 10) | Nsight Systems (`nsys`) | timelines, gaps, overlap |
| micro-benchmarks (Ch. 15) | Nsight Compute (`ncu`) | per-kernel occupancy, memory analysis |
| NVTX ranges | (the annotation layer) | names for all of the above |

The discipline is the same one this book has enforced since Chapter 1:
**sanitizers first, profilers second, intuition last.** An NVIDIA systems
interview probes exactly this stack: *"your CUDA pipeline is slow - walk me
through your debugging process"* has a correct answer: run it under
`compute-sanitizer` for correctness, capture with `nsys` + NVTX ranges for
the timeline, drill into the hot kernel with `ncu`, fix the measured
bottleneck, re-measure.

## Summary

- **Launch overhead** (~3-10 µs per launch) dominates short kernels - the
  reason CUDA Graphs exist.
- **CUDA graphs** capture a DAG of kernels/copies/event-edges once,
  instantiate it into a device-side plan, and replay with
  `cudaGraphLaunch` at ~1-2 µs total. Update params between replays
  instead of recapturing.
- Graphs are the **compiled form of the stream/event happens-before
  structure**; streams → events → graphs is a cost/depth ladder, chosen by
  measurement.
- **NVTX** annotates the timeline (RAII ranges); **Nsight Systems** shows
  it; **Compute Sanitizer** checks device memory and races; **Nsight
  Compute** drills into kernels.
- The NVIDIA tool stack mirrors the CPU sanitizer/profiler discipline of
  this book: correctness first, measurement second, intuition last.

**Next:** Part VI brings it all home - the interview playbook of mental
models (Chapter 15) and the capstone: a complete lock-free order book built
from every tool in this book (Chapter 16).
