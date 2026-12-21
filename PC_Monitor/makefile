#================  工具链  ==================
CC      := g++
WINDRES := windres
RM      := rd /S /Q
MKDIR   := mkdir

#================  目录与文件  ===============
SRCDIR  := src
INCDIR  := inc
OBJDIR  := obj
TARGET  := PC_Monitor.exe
RC      := app.rc
RES     := $(OBJDIR)/app.res

# 自动扫描源文件
SRCS    := $(wildcard $(SRCDIR)/*.cpp) main.cpp
OBJS    := $(patsubst %.cpp,$(OBJDIR)/%.o,$(notdir $(SRCS)))

#================  标志  =====================
CFLAGS  := -O2 -Wall -g
INCS    := -I$(INCDIR) -I../PC_Patch/include
# GUI 子系统：双击时不显示控制台；托盘菜单双击图标后再显示隐藏的控制台。
LDFLAGS := -mwindows
LIBS    := -luser32 -lshell32 -ladvapi32 -lgdi32 -lwinhttp -lbcrypt -lcrypt32 -static-libgcc -static-libstdc++

#================  默认目标  =================
all: $(TARGET)

#================  链接  =====================
$(TARGET): $(OBJS) $(RES)
	$(CC) $(CFLAGS) $(LDFLAGS) $^ -o $@ $(LIBS)

#================  编译  =====================
$(OBJDIR)/%.o: $(SRCDIR)/%.cpp | $(OBJDIR)
	$(CC) $(CFLAGS) $(INCS) -MMD -MP -c $< -o $@

$(OBJDIR)/main.o: main.cpp | $(OBJDIR)
	$(CC) $(CFLAGS) $(INCS) -MMD -MP -c $< -o $@

$(RES): $(RC) resource.h ../PC_Assistant/app/plugpet.ico | $(OBJDIR)
	$(WINDRES) -I. $< -O coff -o $@

$(OBJDIR):
	@if not exist $(OBJDIR) $(MKDIR) $(OBJDIR)

#================  运行  =====================
run: all
	@.\$(TARGET)

#================  清理（含目录）  ===========
clean:
	@if exist $(OBJDIR) $(RM) $(OBJDIR)

-include $(OBJS:.o=.d)

.PHONY: all clean run
