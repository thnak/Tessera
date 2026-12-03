# MSan and CFI lanes

Two sanitizer lanes beyond the nightly `asan` and `tsan` ones (see [testing.md](testing.md) section 6). Both are Linux and
clang only and run by hand; neither is in `.github/workflows/sanitizers.yml`.

## msan

`cmake --preset msan` builds with `-fsanitize=memory -fsanitize-memory-track-origins=2`. MSan needs every library in the
process instrumented, so the preset links an MSan build of libc++ and libc++abi. `TESSERA_MSAN_LIBCXX` is its install prefix.

```bash
git clone --depth 1 --branch llvmorg-21.1.8 --filter=blob:none --sparse https://github.com/llvm/llvm-project.git llvm-src
git -C llvm-src sparse-checkout set runtimes libcxx libcxxabi libc cmake llvm/cmake llvm/utils/llvm-lit third-party
cmake -S llvm-src/runtimes -B llvm-b -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang \
  -DCMAKE_CXX_COMPILER=clang++ -DLLVM_ENABLE_RUNTIMES="libcxx;libcxxabi" -DLLVM_USE_SANITIZER=MemoryWithOrigins \
  -DLIBCXXABI_USE_LLVM_UNWINDER=OFF -DCMAKE_INSTALL_PREFIX=$HOME/msan-libcxx
ninja -C llvm-b install-cxx install-cxxabi
export TESSERA_MSAN_LIBCXX=$HOME/msan-libcxx
cmake --preset msan && cmake --build --preset msan && ctest --preset msan
```

- Leave libunwind out. An instrumented libunwind recurses inside MSan's own unwinder the first time an exception is thrown
  and every test that throws dies with a bogus `stack-overflow`.
- Tests that load the system Vulkan loader report uninitialised reads inside `libvulkan.so.1`, which is not instrumented.
  Those are not Tessera bugs: triage by the top frame and ignore reports whose first frame is in a system library. On the
  2026-12-03 run 186 of 188 failures were that, and the other two were real test lifetime bugs.

## cfi

`cmake --preset cfi` builds with `-fsanitize=cfi`, ThinLTO, `-fvisibility=hidden` and lld. `-fno-sanitize-trap=cfi` makes a
violation print through the UBSan runtime instead of trapping, so the failing call site is named. `cfi` cannot be combined with
`address`, `thread` or `memory`.

What is checked and what is not, all learned from the first run (every exclusion was a false positive, none a Tessera bug):

- `cfi-icall` is off. Vulkan entry points come from `dlsym` through volk and are called through pointers whose declared type
  CFI cannot match, so every Vulkan call reported. Virtual calls, non-virtual calls and the two cast checks stay on.
- `cmake/cfi_ignorelist.txt` skips libstdc++'s headers (`make_shared` and allocators construct objects in raw storage, and CFI
  checks the object before its vptr is set).
- `src/vma_impl.cpp` is built with `-fno-sanitize=cfi -fsplit-lto-unit`: the Vulkan Memory Allocator does the same placement
  construction. The flag is needed because CFI requires every translation unit in the link to be split-LTO.

Result on 2026-12-03 (main plus the id-slot fix): 1109 of 1109 tests pass with no violation in Tessera's code.
