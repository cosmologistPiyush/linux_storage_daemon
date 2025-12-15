# Linux mmap-based Key–Value Storage Daemon

A lightweight, persistent **key–value storage engine** implemented in C using **`mmap(2)`**, **page-aligned `msync(2)`**, and **thread-safe in-memory indexing**. The project demonstrates low-level Linux systems concepts such as virtual memory–backed storage, crash recovery, concurrency control, and custom on-disk data layout.

This project is intended as a **systems / kernel-adjacent learning project**, not a production database.

---

## ✨ Features

* Persistent key–value storage backed by regular files
* Memory-mapped I/O (`mmap`) for zero-copy reads and writes
* Page-aligned `msync()` for durability
* Thread-safe concurrent access using POSIX RW locks
* Hash-map based in-memory index for fast lookups
* Multiple storage volumes with automatic expansion
* Crash recovery via index rebuild from on-disk metadata
* Simple TCP client/server protocol (PUT / GET / DEL)

---

## 🏗 Architecture Overview

```
+---------------------------+
|        kv_client          |
+-------------+-------------+
              |
              v
+---------------------------+
|        kv_daemon          |
|                           |
|  +---------------------+  |
|  | In-memory Hash Map  |  |
|  | (key -> file,index)|  |
|  +---------------------+  |
|            |              |
|            v              |
|  +---------------------+  |
|  | mmap-backed files   |  |
|  | (volumes)           |  |
|  +---------------------+  |
+---------------------------+
```

Each **volume** is a single file on disk, memory-mapped into the daemon’s address space.

---

## 📦 On-Disk Layout (per volume)

Each storage file (`key_val_store_<id>.bin`) has a fixed layout:

```
+--------------------+  <-- offset 0
| Index Region       |  (array of index_entry)
+--------------------+
| Bitmap Region      |  (block allocation bitmap)
+--------------------+
| Data Blocks        |  (fixed-size value blocks)
+--------------------+
```

### Index Entry (`index_entry`)

Each key stored has a corresponding index entry containing:

* `key`        – fixed-size key string
* `block_id`   – data block number
* `data_len`   – actual value length
* `in_use`     – validity flag

Only index entries with `in_use == 1` are considered valid.

---

## 🧠 In-Memory Structures

### Global Storage Manager

* Tracks all active volumes
* Maintains current active volume ID
* Holds global read/write lock

### Hash Map Index

* Maps `key -> (volume_id, index_idx)`
* Protected by a dedicated RW lock
* Rebuilt on daemon startup from on-disk index entries

---

## 🔒 Concurrency Model

* **Global RW lock** (`global_lock`)

  * Writers (PUT / DEL) acquire write lock
  * Readers (GET) acquire read lock

* **Index RW lock** (`index_lock`)

  * Protects in-memory hash map

This ensures:

* No concurrent modification of mmap-backed metadata
* Readers always see consistent index + data

---

## 💾 Persistence & Durability

### Writes (PUT)

1. Find free index entry and data block
2. Write value into mmap’d data block
3. `msync()` data block (page-aligned)
4. Update index entry
5. `msync()` index metadata
6. Update in-memory hash map

### Deletes (DEL)

1. Invalidate index entry
2. `msync()` index metadata
3. Free data block in bitmap
4. `msync()` bitmap metadata
5. Remove hash map entry

### Why page-aligned `msync()`?

Linux requires `msync()` addresses and lengths to operate on page boundaries. All sync operations therefore round to page-aligned ranges.

---

## 🔄 Crash Recovery

On startup, the daemon:

1. Discovers existing volume files
2. Memory-maps each volume
3. **Does not overwrite index or bitmap** for existing files
4. Rebuilds the in-memory hash map by scanning index entries

As long as index + bitmap were synced, all committed data is recoverable after crash or kill.

---

## 📡 Client Protocol

The daemon listens on a TCP socket.

### Commands

* `PUT <key> <value>`
* `GET <key>`
* `DEL <key>`

### Example

```bash
./kv_client PUT foo bar
OK

./kv_client GET foo
bar

./kv_client DEL foo
DELETED
```

---

## 🚀 Building & Running

### Build

```bash
make
```

### Run daemon

```bash
./kv_daemon
```

### Run client

```bash
./kv_client PUT key value
./kv_client GET key
./kv_client DEL key
```

---

## ⚠️ Limitations & Design Trade-offs

* No write-ahead log (PUT / DEL are not atomic across crashes)
* Fixed-size keys and values
* One value per block (no spanning blocks)
* Thread-per-connection model (not event-driven)
* No checksum or data integrity verification

This project prioritizes **clarity and systems learning** over completeness.

---

## 🧪 Debugging Notes

* `cat` on storage files will show garbage-looking output (binary data)
* Index corruption symptoms usually indicate recovery logic issues
* Always distinguish **data persistence** from **metadata persistence**

---

## 📚 What This Project Demonstrates

* Practical use of `mmap`, `msync`, and virtual memory semantics
* Designing crash-recoverable storage formats
* Page-level durability reasoning
* Correct synchronization in mmap-backed data structures
* Common pitfalls in persistence (metadata vs data ordering)

---

## 🧭 Possible Extensions

* Add a write-ahead log (WAL)
* Support variable-sized values
* Implement fsck / verifier
* Replace thread-per-connection with epoll
* Add checksums and versioned superblock

---

**Author**: Piyush Sachdeva
