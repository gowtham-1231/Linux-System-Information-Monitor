CC = gcc
CPPFLAGS ?=
CFLAGS ?=
LDFLAGS ?=
override CPPFLAGS += -Iinclude -MMD -MP
override CFLAGS += -std=c11 -Wall -Wextra -Wpedantic

TARGET := build/linux-system-monitor
TEST_OS_TARGET := build/test-os-info
TEST_CPU_TARGET := build/test-cpu-monitor
TEST_HARDWARE_TARGET := build/test-hardware-monitor
TEST_MEM_TARGET := build/test-memory-monitor
TEST_UPTIME_TARGET := build/test-uptime-monitor
TEST_DASHBOARD_TARGET := build/test-dashboard
TEST_DASHBOARD_DRIVER_TARGET := build/test-dashboard-driver
TEST_TARGETS := $(TEST_OS_TARGET) $(TEST_CPU_TARGET) $(TEST_HARDWARE_TARGET) $(TEST_MEM_TARGET) $(TEST_UPTIME_TARGET) $(TEST_DASHBOARD_TARGET)
OBJ_DIR := build/obj

SOURCES := src/main.c src/app.c src/dashboard.c src/os_info.c src/cpu_monitor.c src/hardware_monitor.c src/memory_monitor.c src/uptime_monitor.c
OBJECTS := $(patsubst src/%.c,$(OBJ_DIR)/%.o,$(SOURCES))
DEPS := $(OBJECTS:.o=.d)

TEST_OS_OBJECTS := $(OBJ_DIR)/test_os_info.o $(OBJ_DIR)/os_info.o
TEST_CPU_OBJECTS := $(OBJ_DIR)/test_cpu_monitor.o $(OBJ_DIR)/cpu_monitor.o
TEST_HARDWARE_OBJECTS := $(OBJ_DIR)/test_hardware_monitor.o $(OBJ_DIR)/hardware_monitor.o
TEST_MEM_OBJECTS := $(OBJ_DIR)/test_memory_monitor.o $(OBJ_DIR)/memory_monitor.o
TEST_UPTIME_OBJECTS := $(OBJ_DIR)/test_uptime_monitor.o $(OBJ_DIR)/uptime_monitor.o
TEST_DASHBOARD_OBJECTS := $(OBJ_DIR)/test_dashboard.o
TEST_DASHBOARD_DRIVER_OBJECTS := $(OBJ_DIR)/dashboard_test_driver.o $(OBJ_DIR)/dashboard.o
TEST_DEPS := $(OBJ_DIR)/test_os_info.d $(OBJ_DIR)/test_cpu_monitor.d $(OBJ_DIR)/test_hardware_monitor.d $(OBJ_DIR)/test_memory_monitor.d $(OBJ_DIR)/test_uptime_monitor.d $(OBJ_DIR)/test_dashboard.d $(OBJ_DIR)/dashboard_test_driver.d

.PHONY: all run test clean

all: $(TARGET)

$(TARGET): $(OBJECTS)
	mkdir -p $(dir $@)
	$(CC) $(OBJECTS) $(CFLAGS) $(LDFLAGS) -o $@

$(TEST_OS_TARGET): $(TEST_OS_OBJECTS)
	mkdir -p $(dir $@)
	$(CC) $(TEST_OS_OBJECTS) $(CFLAGS) $(LDFLAGS) -o $@

$(TEST_CPU_TARGET): $(TEST_CPU_OBJECTS)
	mkdir -p $(dir $@)
	$(CC) $(TEST_CPU_OBJECTS) $(CFLAGS) $(LDFLAGS) -o $@

$(TEST_HARDWARE_TARGET): $(TEST_HARDWARE_OBJECTS)
	mkdir -p $(dir $@)
	$(CC) $(TEST_HARDWARE_OBJECTS) $(CFLAGS) $(LDFLAGS) -o $@

$(TEST_MEM_TARGET): $(TEST_MEM_OBJECTS)
	mkdir -p $(dir $@)
	$(CC) $(TEST_MEM_OBJECTS) $(CFLAGS) $(LDFLAGS) -o $@

$(TEST_UPTIME_TARGET): $(TEST_UPTIME_OBJECTS)
	mkdir -p $(dir $@)
	$(CC) $(TEST_UPTIME_OBJECTS) $(CFLAGS) $(LDFLAGS) -o $@

$(TEST_DASHBOARD_TARGET): $(TEST_DASHBOARD_OBJECTS) $(TEST_DASHBOARD_DRIVER_TARGET) $(TARGET)
	mkdir -p $(dir $@)
	$(CC) $(TEST_DASHBOARD_OBJECTS) $(CFLAGS) $(LDFLAGS) -o $@

$(TEST_DASHBOARD_DRIVER_TARGET): $(TEST_DASHBOARD_DRIVER_OBJECTS)
	mkdir -p $(dir $@)
	$(CC) $(TEST_DASHBOARD_DRIVER_OBJECTS) $(CFLAGS) $(LDFLAGS) -o $@

$(OBJ_DIR)/%.o: src/%.c
	mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(OBJ_DIR)/%.o: tests/%.c
	mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

-include $(DEPS) $(TEST_DEPS)

run: $(TARGET)
	./$(TARGET)

test: $(TEST_TARGETS)
	./$(TEST_OS_TARGET)
	./$(TEST_CPU_TARGET)
	./$(TEST_HARDWARE_TARGET)
	./$(TEST_MEM_TARGET)
	./$(TEST_UPTIME_TARGET)
	./$(TEST_DASHBOARD_TARGET)
	./$(TARGET) --once >/dev/null
	./$(TARGET) >/dev/null

clean:
	rm -rf build
