#ifndef CSHARP_GLOBAL_HELPER_H
#define CSHARP_GLOBAL_HELPER_H

#include <cstdint>

#ifdef _WIN32
#define EDGAR_CALL __cdecl
#else
#define EDGAR_CALL
#endif

// All visitors are synchronous. Pointers are borrowed only for the call.
using VisitItem = int32_t (EDGAR_CALL *)(void *);
using VisitTemplate = int32_t (EDGAR_CALL *)(const char *, void *);
using VisitPoint = int32_t (EDGAR_CALL *)(int32_t, int32_t);
using VisitSegment = int32_t (EDGAR_CALL *)(int32_t, int32_t, int32_t, int32_t);
using VisitNode = int32_t (EDGAR_CALL *)(const char *, int32_t, int32_t, int32_t);
using VisitEdge = int32_t (EDGAR_CALL *)(const char *, const char *);
using VisitTransformation = int32_t (EDGAR_CALL *)(int32_t);

template <typename Visitor>
using Iterate = int32_t (EDGAR_CALL *)(void *, Visitor);

// Field order matches NativeCallbacks in GlobalHelper.cs.
struct NativeCallbacks {
    void (EDGAR_CALL *print)(const char *);
    Iterate<VisitItem> layers;
    Iterate<VisitTemplate> layer;
    Iterate<VisitPoint> boundary;
    Iterate<VisitItem> doors;
    Iterate<VisitSegment> door;
    Iterate<VisitNode> nodes;
    Iterate<VisitEdge> edges;
    Iterate<VisitTransformation> transformations;
};

template <typename Operation>
int32_t interop_status(Operation operation) noexcept {
#if defined(__cpp_exceptions) || defined(_CPPUNWIND)
    try {
#endif
        return operation() ? 1 : 0;
#if defined(__cpp_exceptions) || defined(_CPPUNWIND)
    } catch (...) {
        return 0;
    }
#endif
}

extern "C" {
    void EDGAR_CALL edgar_set_callbacks_v2(const NativeCallbacks *callbacks);
    void EDGAR_CALL edgar_free_v2(void *handle);
}

#endif // CSHARP_GLOBAL_HELPER
