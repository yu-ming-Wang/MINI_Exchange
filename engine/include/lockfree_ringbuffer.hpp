#pragma once
#include "bounded_queue.hpp"

// Legacy source compatibility only; production uses BoundedQueue.
// This implementation is mutex-protected, NOT lock-free.
template <typename T, std::size_t Size>
using LockFreeRingBuffer = BoundedQueue<T, Size>;
