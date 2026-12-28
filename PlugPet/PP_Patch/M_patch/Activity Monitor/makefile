# Activity Monitor（M 型插件，MinGW g++，x64）
CC      := g++
TARGET  := m_activity.dll
SRC     := m_activity.cpp
INCS    := -I..\..\include
CFLAGS  := -O2 -Wall -Wextra -shared -static-libgcc -static-libstdc++

all: $(TARGET)

$(TARGET): $(SRC) ..\..\include\plugin_api.h config.rc activity_config.json
	windres config.rc -O coff -o config.res
	$(CC) $(CFLAGS) $(INCS) $(SRC) config.res -o $(TARGET)
	@del /Q config.res

clean:
	@if exist $(TARGET) del /Q $(TARGET)

.PHONY: all clean
