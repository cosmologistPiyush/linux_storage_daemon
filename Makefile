# KvDaemon Makefile - Clean & Efficient Version

CC      = gcc
CFLAGS  = -Wall -Wextra -O2
LDFLAGS = -lpthread

TARGET_SERVER = kv_daemon
TARGET_CLIENT = kv_client

SERVER_DIR = src
CLIENT_DIR = client_tool
OBJ_DIR = obj

# Allow make to find sources automatically in these dirs
VPATH = $(SERVER_DIR) $(CLIENT_DIR)

# Source file lists (file names only)
SERVER_SRCS_FILES = main.c block_ops.c hash.c
CLIENT_SRCS_FILES = client.c

# Object files (convert %.c -> obj/%.o)
OBJ_SERVER = $(SERVER_SRCS_FILES:%.c=$(OBJ_DIR)/%.o)
OBJ_CLIENT = $(CLIENT_SRCS_FILES:%.c=$(OBJ_DIR)/%.o)

.PHONY: all clean clean_data clean_all

all: $(OBJ_DIR) $(TARGET_SERVER) $(TARGET_CLIENT)

# Create the object directory
$(OBJ_DIR):
	@mkdir -p $(OBJ_DIR)

# Unified compilation rule (works for both server & client sources)
$(OBJ_DIR)/%.o: %.c
	@echo "Compiling: $<"
	$(CC) $(CFLAGS) -c $< -o $@

# Link server
$(TARGET_SERVER): $(OBJ_SERVER)
	@echo "Linking Server: $@"
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS)
	@echo "Server built: ./$@"

# Link client
$(TARGET_CLIENT): $(OBJ_CLIENT)
	@echo "Linking Client: $@"
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS)
	@echo "Client built: ./$@"

# Cleaning rules
clean:
	@echo "Cleaning objects and executables..."
	rm -f $(TARGET_SERVER) $(TARGET_CLIENT)
	rm -rf $(OBJ_DIR)
	rm -f /tmp/kv_daemon.sock

clean_data:
	@echo "Cleaning persistent data files..."
	rm -f kv_store_*.bin

clean_all: clean clean_data
	@echo "Everything cleaned."
