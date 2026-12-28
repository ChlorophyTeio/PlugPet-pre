# Typewriter 插件（MinGW g++，x64）
CC      := g++
TARGET  := typewriter.dll
SRC     := typewriter.cpp
INCS    := -I..\..\include
CFLAGS  := -O2 -Wall -Wextra -shared -static-libgcc -static-libstdc++

all: $(TARGET)

$(TARGET): $(SRC) font_metrics.h ..\..\include\plugin_api.h config.rc typewriter_config.json
	windres config.rc -O coff -o config.res
	$(CC) $(CFLAGS) $(INCS) $(SRC) config.res -o $(TARGET)
	@del /Q config.res

clean:
	@if exist $(TARGET) del /Q $(TARGET)

.PHONY: all clean

.PHONY: test
test: $(TARGET) test.cpp
	$(CC) -Wall -Wextra $(INCS) test.cpp $(TARGET) -o test.exe
	.\test.exe
