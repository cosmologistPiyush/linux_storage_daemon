#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <sys/mman.h>
#include <pthread.h>

#include "storage.h"

extern storage_files storage_manager;

/**
 * Retrieves a key's location from the in-memory hash map.
 * Returns a hash_node containing the file ID and index entry offset,
 * or NULL if the key is not found.
 */
hash_node* mem_index_get(const char *key) {
    unsigned long h  = hash((char*) key);
    hash_node *node = storage_manager.buckets[h];

    pthread_rwlock_rdlock(&storage_manager.index_lock);
    while(node) {
	if(strncmp(node->key, key, KEY_LEN) == 0) {
	    pthread_rwlock_unlock(&storage_manager.index_lock);
	    return node;
	}
	node = node->next;
    }
    pthread_rwlock_unlock(&storage_manager.index_lock);
    return NULL;
}

/**
 * Inserts or updates a key's location in the in-memory hash map.
 * This function is used during PUT operations and during index rebuilding.
 */
void mem_index_put(const char *key, int sf_id, int index_idx) {
    unsigned long h = hash((char *)key);
    pthread_rwlock_wrlock(&storage_manager.index_lock);
    
    hash_node *node = storage_manager.buckets[h];
    while (node) {
        if (strncmp(node->key, key, KEY_LEN) == 0) {
            node->storage_file_id = sf_id;
            node->index_idx = index_idx;
            pthread_rwlock_unlock(&storage_manager.index_lock);
            return;
        }
        node = node->next;
    }

    hash_node *new_node = malloc(sizeof(hash_node));
    strncpy(new_node->key, key, KEY_LEN);
    new_node->storage_file_id = sf_id;
    new_node->index_idx = index_idx;
    new_node->next = storage_manager.buckets[h];
    storage_manager.buckets[h] = new_node;
    
    pthread_rwlock_unlock(&storage_manager.index_lock);
}

/**
 * Removes a key from the in-memory hash map.
 * Used when a key is logically deleted or replaced during a PUT operation.
 */
void mem_index_del(const char *key) {
    unsigned long h = hash((char *)key);
    hash_node *node, *prev = NULL;
    pthread_rwlock_wrlock(&storage_manager.index_lock);

    node = storage_manager.buckets[h];

    while (node) {
        if (strncmp(node->key, key, KEY_LEN) == 0) {
            if (prev == NULL)
                storage_manager.buckets[h] = node->next;
            else
                prev->next = node->next;

            free(node);
            break;
        }
        
        prev = node;
        node = node->next;
    }
    pthread_rwlock_unlock(&storage_manager.index_lock);
}

/**
 * Searches the volume's bitmap for the first available (free) data block.
 * Returns the block ID (offset from data_start) if found, or -1 if the volume
 * is full.
 */
int find_free_block(storage_file *sf) {
    ssize_t i;
    unsigned short int byte, bit;

    for (i = 0; i < BLOCKS_PER_FILE; i++) {
        byte = i / 8;
        bit = i % 8;
        if (!((sf->bitmap[byte] >> bit) & 1)) {
            sf->bitmap[byte] |= (1 << bit);
            return i;
        }
    }
    return -1;
}

/**
 * Marks a data block in the volume's bitmap as free for reuse.
 * This is called during the DELETE command to reclaim space.
 */
void free_block(storage_file *sf, int block_id) {
    unsigned short int byte, bit;
    if (block_id < 0 || block_id >= BLOCKS_PER_FILE)
	return;
    byte = block_id / 8;
    bit = block_id % 8;
    sf->bitmap[byte] &= ~(1 << bit);
}

/**
 * Scans the volume's index entry array to find the first entry marked 'in_use=0'.
 * This entry is reserved to hold the metadata for a new key-value pair.
 */
index_entry *find_free_index(storage_file *sf) {
    ssize_t i;
    for (i = 0; i < KEYS_PER_FILE; i++) {
        if (!sf->index[i].in_use) {
            return &sf->index[i];
        }
    }
    return NULL;
}

/**
 * Searches the in-memory hash map for a key and returns the associated index entry.
 * Also returns a pointer to the storage_file pointer associated with that entry's volume.
 */
index_entry* find_entry(const char *key, storage_file **sf) {
    hash_node *node;
    storage_file *sf_p;
    index_entry *entry;

    node = mem_index_get(key);
    if (!node)
	return NULL;

    sf_p = storage_manager.files[node->storage_file_id];
    entry = &sf_p->index[node->index_idx];

    if(sf)
	*sf = sf_p;

    // Double checking that the hash map points to a valid entry
    if (!entry->in_use) {
	return NULL;
    }
    return entry;
}

/**
 * Handles the PUT command: Writes a key-value pair to the active storage volume.
 * Acquires global_lock (Write) to ensure safe disk access and index updates,
 * then uses msync() for data durability.
 */
void handle_put(int client_fd, char *key, char *value) {
    storage_file *sf_old = NULL, *sf;
    index_entry *entry_old, *entry;
    int block_id;
    ssize_t val_len;
    void *dest_addr;
    size_t page_size = sysconf(_SC_PAGESIZE);
    uintptr_t start, end;
    
    pthread_rwlock_wrlock(&storage_manager.global_lock); 
    
    entry_old = find_entry(key, &sf_old);
    sf = storage_manager.files[storage_manager.active_file_id];
    
    // Handle Update / Invalidation
    if (entry_old) {
        if (sf_old->id != sf->id) {
            entry_old->in_use = 0; 
            mem_index_del(key);
        } 
    }

    // Find Space in Active Volume
    entry = find_free_index(sf);
    block_id = find_free_block(sf);
    
    if (!entry || block_id == -1) {
        expand_storage(); 
        sf = storage_manager.files[storage_manager.active_file_id]; 
        dprintf(client_fd, "ERROR: Storage Full\n");
        pthread_rwlock_unlock(&storage_manager.global_lock);
        return;
    }
    // Write Data to Disk
    val_len = strlen(value);
    if (val_len > BLOCK_SIZE)
	val_len = BLOCK_SIZE;

    dest_addr = sf->data_start + (block_id * BLOCK_SIZE);
    memset(dest_addr, 0, BLOCK_SIZE);
    memcpy(dest_addr, value, val_len);

    start = (uintptr_t)dest_addr & ~(page_size - 1);
    end = ((uintptr_t)dest_addr + BLOCK_SIZE + page_size - 1)
                & ~(page_size - 1);
    if (msync((void *)start, end - start, MS_SYNC) == -1)
	perror("msync error during write");

    // Update Index Entry
    strncpy(entry->key, key, KEY_LEN);
    entry->block_id = block_id;
    entry->in_use = 1;
    entry->data_len = val_len;

    // Update Hash Map
    mem_index_put(key, sf->id, entry - sf->index);
    
    dprintf(client_fd, "OK\n");
    pthread_rwlock_unlock(&storage_manager.global_lock);
}

/**
 * Handles the GET command: Retrieves a value for a given key.
 * Acquires the global_lock (Read) to safely access the memory-mapped data and,
 * streams the value back to the client_fd.
 */
void handle_get(int client_fd, char* key) {
    void *src;
    storage_file *sf;
    index_entry *entry;
  
    pthread_rwlock_rdlock(&storage_manager.global_lock);

    sf = NULL;
    entry = find_entry(key, &sf);

    if (!entry || !sf) {
        dprintf(client_fd, "NOT_FOUND\n");
    } else {
        src = sf->data_start + (entry->block_id * BLOCK_SIZE);
	write(client_fd, src, entry->data_len);
        write(client_fd, "\n", 1);
    }

    pthread_rwlock_unlock(&storage_manager.global_lock);
}

/**
 * Handles the DELETE command: Marks a key's data block and index entry as free.
 * Requires the global_lock (Write) to update the index on disk and remove the
 * key from the in-memory map.
 */
void handle_delete(int client_fd, char *key) {
    storage_file *sf;
    index_entry *entry;
    size_t page_size = sysconf(_SC_PAGESIZE);
    uintptr_t start, end;

    pthread_rwlock_wrlock(&storage_manager.global_lock);

    sf = NULL;
    entry = find_entry(key, &sf);

    if (!entry || !sf) {
        dprintf(client_fd, "NOT_FOUND\n");
    } else {
        // 1. Clear on-disk index and bitmap
        free_block(sf, entry->block_id);
        entry->in_use = 0;
        entry->block_id = -1;
        memset(entry->key, 0, KEY_LEN);

        // 2. Clear in-memory hash map entry
        mem_index_del(key);
        
        // Synchronize index metadata change to disk for durability
	start = (uintptr_t)entry & ~(page_size - 1);
	end = ((uintptr_t)entry + sizeof(index_entry) + page_size - 1)
                & ~(page_size - 1);
        if (msync((void *)start, end - start, MS_SYNC) == -1) {
             perror("msync index error");
        }

        dprintf(client_fd, "DELETED\n");
    }

    pthread_rwlock_unlock(&storage_manager.global_lock);
}
