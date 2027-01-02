#pragma once
#include "bounded_queue.hpp"
#include "order.hpp"

inline constexpr std::size_t OrderQueueCapacity = 1 << 16;
using OrderQueue = BoundedQueue<Order, OrderQueueCapacity>;
