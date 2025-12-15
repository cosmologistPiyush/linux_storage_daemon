#ifndef STORAGE_H
#define STORAGE_H

#include <stdio.h>
#include <stdint.h>
#include <sys/types.h>
#include <pthread.h>
#include <sys/mman.h>


#define BASE_STORAGE_FILE 	"key_val_store"
#define STORAGE_PATH		"/tmp"
#define MAX_STORAGE_FILES 	100
#define BLOCK_SIZE 		4096
#define KEYS_PER_FILE 		1024
#define BLOCKS_PER_FILE 	1024
#define KEY_LEN 		32
#define HASH_SIZE 		4096
#define BITMAP_SIZE 		(BLOCKS_PER_FILE / 8)
#define INDEX_SIZE 		(sizeof(index_entry) * KEYS_PER_FILE)
#define DATA_OFFSET 		(INDEX_SIZE + BITMAP_SIZE)
#define TOTAL_STORAGE_SIZE 	(DATA_OFFSET + (BLOCKS_PER_FILE * BLOCK_SIZE))
#define HASH_SIZE 		4096


#define CMD_PUT "PUT"
#define CMD_GET "GET"
#define CMD_DEL "DELETE"

typedef struct hash_node{
    char key [KEY_LEN];
    int storage_file_id;
    int index_idx;
    struct hash_node *next;
} hash_node;

typedef struct {
    char key[KEY_LEN];
    int block_id;
    int data_len;
    unsigned int in_use: 1;
} index_entry;

typedef struct {
    int id;
    int fd;
    uint8_t *map;
    ssize_t file_size;
    index_entry *index;
    uint8_t *bitmap;
    uint8_t *data_start;
    unsigned int is_full: 1;
} storage_file;

typedef struct {
    storage_file *files[MAX_STORAGE_FILES];
    int active_file_id;
    int total_storage;
    pthread_rwlock_t index_lock;
    hash_node *buckets[HASH_SIZE];
    pthread_rwlock_t global_lock;
} storage_files;

extern storage_files storage_manager;

unsigned long hash(char *);

hash_node *mem_index_get(const char *);
void mem_index_put(const char *, int, int);
void mem_index_del(const char *);
int free_find_block(storage_file *);
void free_block(storage_file *, int);
index_entry *find_free_index(storage_file *);
index_entry *find_entry(const char *, storage_file **);
void handle_put(int, char *, char *);
void handle_get(int, char *);
void handle_delete(int, char *);

int create_volume(int);
void rebuild_index();
int expand_storage();
void *connection_handler(void *);

#endif
