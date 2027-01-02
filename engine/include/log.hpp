#pragma once
#include <iostream>

#ifdef ENABLE_DEBUG_LOG
    #define LOG_DEBUG(msg) do { std::cout << msg << "\n"; } while(0)
    #define LOG_DEBUG_ERR(msg) do { std::cerr << msg << "\n"; } while(0)
#else
    #define LOG_DEBUG(msg) do {} while(0)
    #define LOG_DEBUG_ERR(msg) do {} while(0)
#endif
