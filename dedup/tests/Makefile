CXX ?= c++
CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra
CPPFLAGS += -I ../include/chunking -I ../include/config -I ../include/hashing

SOURCES = chunking_state_test.cpp \
    ../src/chunking/maxcdc_chunking.cpp \
    ../src/chunking/repmaxcdc_chunking.cpp \
    ../src/chunking/chunking_common.cpp \
    ../src/hashing/hash.cpp \
    ../src/config/config.cpp ../src/config/parser.cpp ../src/config/config_error.cpp
HEADERS = $(wildcard ../include/chunking/*.hpp ../include/config/*.hpp ../include/hashing/*.hpp)

.PHONY: test sanitize
test: chunking_state_test.exe
	./chunking_state_test.exe

chunking_state_test.exe: $(SOURCES) $(HEADERS) Makefile
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(SOURCES) -o $@

sanitize: $(SOURCES) $(HEADERS) Makefile
	$(CXX) $(CPPFLAGS) -std=c++17 -O1 -g -Wall -Wextra \
	    -fsanitize=address,undefined -fno-omit-frame-pointer $(SOURCES) -o chunking_state_sanitize.exe
	./chunking_state_sanitize.exe
