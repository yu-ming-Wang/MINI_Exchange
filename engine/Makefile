CXX = g++
CXXFLAGS = -std=c++17 -O3 -pthread -Wall

SRC = src/main.cpp src/gateway.cpp src/market_feed.cpp src/engine_manager.cpp \
      src/portfolio_manager.cpp src/latency_monitor.cpp src/ZMQBroadcaster.cpp \
      src/KafkaBroadcaster.cpp

INCLUDE = -Iinclude -I/usr/local/include

TARGET = engine_main

LIBS = -lzmq -lrdkafka   # ✅ 如果 KafkaBroadcaster 有用到 librdkafka

# 預設編譯
all: $(TARGET)

# compile rule
$(TARGET): $(SRC) $(wildcard include/*.hpp)
	$(CXX) $(CXXFLAGS) $(SRC) $(INCLUDE) $(LIBS) -o $(TARGET)

# 執行規則：確保 results 目錄存在並執行
run: $(TARGET)
	mkdir -p results
	./$(TARGET)

# clean
clean:
	rm -f $(TARGET)

.PHONY: all clean run
