#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <stdint.h>
#include <signal.h>
#include <pthread.h>
#include <sys/stat.h>
#include <sys/socket.h>
#include <arpa/inet.h>

#include "storage.h"

#define SERVER_PORT 		9000

storage_files storage_manager;

/**
 * Creates, maps, and initializes a new persistent storage volume
 * (kv_store_N.bin).
 * Sets file size using ftruncate, maps the file into memory using mmap, and
 * zeroes out the index/bitmap.
 */
int create_volume(int id) {
    char filename[64];
    int fd;
    uint8_t *map;
    storage_file *sf;
    int is_new = 0;

    sprintf(filename, "%s/%s_%d.bin", STORAGE_PATH, BASE_STORAGE_FILE, id);

    if (access(filename, F_OK) != 0)
        is_new = 1;

    fd = open(filename, O_RDWR | O_CREAT, 0644);
    if (fd < 0) {
        perror("open/create volume error");
        return -1;
    }

    if (is_new) {
        if (ftruncate(fd, TOTAL_STORAGE_SIZE) < 0) {
            perror("ftruncate error");
            close(fd);
            return -1;
        }
    }

    map = mmap(NULL, TOTAL_STORAGE_SIZE,
               PROT_READ | PROT_WRITE,
               MAP_SHARED, fd, 0);
    if (map == MAP_FAILED) {
        perror("mmap error");
        close(fd);
        return -1;
    }

    sf = calloc(1, sizeof(storage_file));
    if (!sf) {
        munmap(map, TOTAL_STORAGE_SIZE);
        close(fd);
        return -1;
    }

    sf->id = id;
    sf->fd = fd;
    sf->map = map;
    sf->file_size = TOTAL_STORAGE_SIZE;
    sf->index = (index_entry *)map;
    sf->bitmap = map + INDEX_SIZE;
    sf->data_start = map + DATA_OFFSET;

    storage_manager.files[id] = sf;
    storage_manager.total_storage++;

    if (is_new) {
        memset(sf->index, 0, INDEX_SIZE);
        memset(sf->bitmap, 0, BITMAP_SIZE);
        msync(map, INDEX_SIZE + BITMAP_SIZE, MS_SYNC);
    }

    return 0;
}

/**
 * Scans the on-disk index (index_entry array) of all active storage files.
 * Rebuilds the fast, in-memory hash map (mem_index) used for quick key lookups.
 */
void rebuild_index() {
    int i, k;
    storage_file *sf;

    printf("Rebuilding the in-memory index...\n");

    for (i = 0; i <= storage_manager.active_file_id; i++) {
	sf = storage_manager.files[i];

        for (k = 0; k < KEYS_PER_FILE; k++) {
	    if (sf->index[k].in_use)
		mem_index_put(sf->index[k].key, sf->id, k);
        }
    }
    printf("Index rebuild complete\n");
}

/**
 * Handles storage overflow by creating and initializing a new, larger volume
 * file.
 * Requires the global_lock (Write Lock) to safely update the active file ID
 * and the global file array.
 */
int expand_storage() {
    int new_id;
    pthread_rwlock_wrlock(&storage_manager.global_lock);
    
    new_id = storage_manager.active_file_id + 1;
    if (new_id >= MAX_STORAGE_FILES) {
        printf("ERROR: Maximum volume limit reached (%d)\n", MAX_STORAGE_FILES);
        pthread_rwlock_unlock(&storage_manager.global_lock);
        return -1;
    }
    
    printf("Expanding storage: Creating Volume %d\n", new_id);
    if (create_volume(new_id) != 0) {
        pthread_rwlock_unlock(&storage_manager.global_lock);
        return -1;
    }
    
    storage_manager.active_file_id = new_id;

    pthread_rwlock_unlock(&storage_manager.global_lock);
    return 0;
}

/**
 * Worker thread routine: handles a single client connection over the socket.
 * Reads commands (PUT/GET/DEL) from the client_fd, parses them, and delegates
 * to the appropriate handler.
 */
void* connection_handler(void* arg) {
    int client_fd;
    char buffer[1024], *cmd, *val, *key;

    client_fd = *(int*)arg;
    free(arg); // Free the dynamically allocated file descriptor copy
    
    while (1) {
        ssize_t n = read(client_fd, buffer, sizeof(buffer) - 1);
        if (n <= 0) break; 
        buffer[n] = '\0';

        // Basic line parsing: CMD KEY [VALUE]
        buffer[strcspn(buffer, "\r\n")] = 0;
        cmd = strtok(buffer, " ");
        key = strtok(NULL, " ");
        val = strtok(NULL, ""); 

        if (!cmd) continue;

        if (strcmp(cmd, CMD_PUT) == 0 && key && val) {
            handle_put(client_fd, key, val);
        } else if (strcmp(cmd, CMD_GET) == 0 && key) {
            handle_get(client_fd, key);
        } else if (strcmp(cmd, CMD_DEL) == 0 && key) {
            handle_delete(client_fd, key);
        } else {
            dprintf(client_fd, "ERROR: Malformed Command\n");
        }
    }

    close(client_fd);
    return NULL;
}

/**
 * Detaches the process from the controlling terminal, making it a background
 * service (daemon).
 * Forks twice, sets the session ID, and redirects STDIN/STDOUT/STDERR to
 * /dev/null or a log file.
 */
static void daemonize() {
    pid_t pid;

    // 1. Fork off the parent process
    pid = fork();
    if (pid < 0) exit(EXIT_FAILURE);
    if (pid > 0) exit(EXIT_SUCCESS); // Parent exits

    // 2. Create a new SID for the child process
    if (setsid() < 0) exit(EXIT_FAILURE);

    // 3. Catch, ignore and handle signals (optional but recommended)
    signal(SIGCHLD, SIG_IGN);
    signal(SIGHUP, SIG_IGN);

    // 4. Fork off again (prevent acquiring controlling terminal)
    pid = fork();
    if (pid < 0) exit(EXIT_FAILURE);
    if (pid > 0) exit(EXIT_SUCCESS);

    // 5. Change file mode mask
    umask(0);

    // 6. Change working directory
    chdir("/");

    // 7. Close standard file descriptors
    close(STDIN_FILENO);
    close(STDOUT_FILENO);
    close(STDERR_FILENO);
}

int main() {
    int id, *client_fd, server_fd;
    struct sockaddr_in addr;
    char filename[64];
    pthread_t tid;

    daemonize();
    
    // Initialization and Recovery
    pthread_rwlock_init(&storage_manager.global_lock, NULL);
    pthread_rwlock_init(&storage_manager.index_lock, NULL);
    
    // 3. Recovery: Discover and load existing volumes
    id = 0;
    while (id < MAX_STORAGE_FILES) {
        sprintf(filename, "%s/%s_%d.bin", STORAGE_PATH, BASE_STORAGE_FILE, id);
        
        if (access(filename, F_OK) == 0) {
            if (create_volume(id) != 0)
                break;
             storage_manager.active_file_id = id;
             id++;
        } else {
            break;
        }
    }

    // 4. Initial Setup: If no volumes found, create the first one
    if (storage_manager.total_storage == 0) {
        printf("Creating initial volume %s_0.bin\n", BASE_STORAGE_FILE);
        if (create_volume(0) != 0)
            exit(EXIT_FAILURE);
        storage_manager.active_file_id = 0;
    }
    
    rebuild_index();
    
    // 6. Setup UNIX Domain Socket
    if ((server_fd = socket(AF_INET, SOCK_STREAM, 0)) == -1) {
        perror("socket error");
        exit(EXIT_FAILURE);
    }

    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(SERVER_PORT);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);

    if (bind(server_fd, (struct sockaddr*)&addr, sizeof(addr)) == -1) {
        perror("bind error");
        exit(EXIT_FAILURE);
    }

    if (listen(server_fd, 100) == -1) {
        perror("listen error");
        exit(EXIT_FAILURE);
    }
    
    printf("Storage Daemon running, listening on Port: 9000\n");

    // 7. Accept Loop (Thread-per-connection)
    while (1) {
        client_fd = malloc(sizeof(int));
        *client_fd = accept(server_fd, NULL, NULL);
        
        if (*client_fd == -1) {
            free(client_fd);
            continue;
        }

        if (pthread_create(&tid, NULL, connection_handler, client_fd) != 0) {
            close(*client_fd);
            free(client_fd);
        } else {
            pthread_detach(tid); 
        }
    }

    return 0;
}
