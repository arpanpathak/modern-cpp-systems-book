# CODING_STANDARDS.md

This project has a constitution. It applies to every line of code in this book.

1. **Every primitive is explained.** No code block appears without a preceding
   explanation of every type, function and built-in variable it uses.
2. **No magic numbers.** Any value other than `0`, `1`, `-1` or a power of two
   required by a platform API is declared as a named constant.
3. **Every line of code is commented.** A reviewer must be able to verify the
   index arithmetic, the memory accesses and the synchronization from the
   comments alone.
4. **No silent error handling.** Every API call that can fail is checked, and
   the failure is logged or propagated.
5. **Boundary conditions are explicit.** Code that guards against out-of-range
   indices says so, and code whose invariants guarantee in-range access proves
   it in the comments.
6. **Synchronization is justified.** Every mutex, fence, atomic and memory
   order carries a comment explaining which data it protects and why.
7. **No assumptions about the reader.** The book never refers to a framework
   or library API without first defining the primitive it is built upon.
8. **Benchmarks are reproducible.** Any performance claim is accompanied by
   the hardware, the OS, the compiler version, the flags, and the measurement
   method.
9. **Memory safety is the default.** Raw pointers appear only where ownership
   is documented; views (`std::span`, `std::string_view`) are preferred over
   pointers wherever the bounds are known; every allocation is owned by an RAII
   object.
10. **The code is the truth.** Every snippet in the book lives in `code/`,
    builds standalone, and is verified before the book is published.

These rules are not here to annoy you. Every violation listed above has been,
at some point, a production incident, a silent numerical error, or a failed
systems interview.
