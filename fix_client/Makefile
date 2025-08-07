CXX = g++
CXXFLAGS = -std=c++14 -O2 -Wall -Wno-deprecated
LDFLAGS = -lquickfix -lpthread

TARGET = fix_client
SRC = client.cpp

all: $(TARGET)

$(TARGET): $(SRC)
	$(CXX) $(CXXFLAGS) -o $(TARGET) $(SRC) $(LDFLAGS)

run1:
	./$(TARGET) client1.cfg

run2:
	./$(TARGET) client2.cfg

clean:
	rm -f $(TARGET)
	rm -rf store_client1 store_client2 log_client1 log_client2
