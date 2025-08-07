CXX=g++
CXXFLAGS=-std=c++14 -O2 -Wall -Wno-deprecated


LDFLAGS= -lquickfix -lpqxx -lpq -lpthread

TARGET=fix_server
SRC=fix_server.cpp

all: $(TARGET)

$(TARGET): $(SRC)
	$(CXX) $(CXXFLAGS) -o $(TARGET) $(SRC) $(LDFLAGS)

clean:
	rm -f $(TARGET)
	rm -rf store/ log/