#pragma once

#ifdef __APPLE__
#include <oneapi/tbb/task_group.h>
#include <oneapi/tbb/parallel_for.h>
#include <oneapi/tbb/parallel_for_each.h>
#include <oneapi/tbb/parallel_sort.h>
#include <oneapi/tbb/concurrent_unordered_map.h>
#include <oneapi/tbb/concurrent_vector.h>
namespace concurrency { using namespace oneapi::tbb; }
#elif defined(_MSC_VER)
#include <ppl.h>
#include <concurrent_unordered_map.h>
#include <concurrent_vector.h>
#else
#include "tbb/compat/ppl.h"
#include "tbb/parallel_sort.h"
#include "tbb/concurrent_unordered_map.h"
#include "tbb/concurrent_vector.h"
namespace concurrency {
    using namespace tbb;
}
#endif
#include <atomic>
#include <functional>
#include <algorithm>
#include <iterator>
#include <type_traits>

// Atomic types
using xr_atomic_u32 = std::atomic_uint32_t;
using xr_atomic_s32 = std::atomic_int;
using xr_atomic_bool = std::atomic_bool;

// Tasks Redefinition
#ifdef __APPLE__
// The native adapter drains pending work without making owner destructors throw.
// This is a Darwin fallback, not PPL destructor parity: both raw PPL and oneTBB
// require explicit waits. Owners must wait before destroying task dependencies;
// explicit wait() also remains the place where worker exceptions propagate.
class xr_task_group : public concurrency::task_group
{
public:
	~xr_task_group() noexcept
	{
		try { wait(); }
		catch (...) {}
	}
};
#elif defined(XRCORE_PROFILER) && defined(PROFILER_OPTICK) && XRCORE_PROFILER == PROFILER_OPTICK
#include "profiler.h"
#define XR_PROFILER_WORKERS

// Registers each pool worker with the profiler before it runs an engine task
class xr_task_group : public concurrency::task_group
{
public:
	template <typename Function>
	void run(const Function& Func)
	{
		concurrency::task_group::run([Func]() { ::xrProfiler::RegisterWorker(); Func(); });
	}
};
#else
using xr_task_group = concurrency::task_group;
#endif

template <typename T, typename U>
using xr_concurrent_unordered_map = concurrency::concurrent_unordered_map<T, U>;

template <typename T, typename allocator = xalloc<T>>
using xr_concurrent_vector = concurrency::concurrent_vector<T, allocator>;

template<typename BlockRangeType, typename Body>
inline void xr_parallel_for(BlockRangeType Begin, BlockRangeType End, Body Functor)
{
#ifdef XR_PROFILER_WORKERS
	concurrency::parallel_for(Begin, End, [&Functor](BlockRangeType i) { ::xrProfiler::RegisterWorker(); Functor(i); });
#else
	concurrency::parallel_for(Begin, End, Functor);
#endif
}

template<typename Index, typename Body>
inline void xr_parallel_foreach(Index Begin, Index End, Body Functor)
{
#ifdef XR_PROFILER_WORKERS
	concurrency::parallel_for_each(Begin, End, [&Functor](auto&& v) { ::xrProfiler::RegisterWorker(); Functor(v); });
#else
	concurrency::parallel_for_each(Begin, End, Functor);
#endif
}
// Helper to deduce the value type for the default predicate
template <typename RandomIt>
using IterValueT = typename std::iterator_traits<RandomIt>::value_type;

// Helper to check if an iterator is Random Access
template <typename It>
using IsRandomAccess = std::is_base_of<
    std::random_access_iterator_tag,
    typename std::iterator_traits<It>::iterator_category
>;

// PPL behaviour - fallback to std::sort if chunk size < 2048 and cores < 2
template<typename RandomIt, typename P = std::less<IterValueT<RandomIt>>>
IC void xr_parallel_sort(RandomIt first, RandomIt last, P pred = {})
{
#ifdef XR_PROFILER_WORKERS
    concurrency::parallel_sort(first, last, [pred](const IterValueT<RandomIt>& a, const IterValueT<RandomIt>& b) { ::xrProfiler::RegisterWorker(); return pred(a, b); });
#else
    concurrency::parallel_sort(first, last, pred);
#endif
}
