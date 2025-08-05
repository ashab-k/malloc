#include <assert.h>
#include <unistd.h> 
#include <sys/types.h>
#include <string.h>
#include <sys/mman.h> 

static size_t page_size = 0;

struct block_meta {
    size_t size;
    struct block_meta *next;
    int free;
    int magic; // For debugging only. TODO: remove this in non-debug mode.
};

const size_t META_SIZE = sizeof(struct block_meta);

void *global_base = NULL;

// Helper function to get page size once.
static void init_page_size() {
    if (page_size == 0) {
        page_size = sysconf(_SC_PAGESIZE);
        if (page_size == -1) {
            assert(0 && "sysconf(_SC_PAGESIZE) failed!");
        }
    }
}

// Function to align a size to the next page boundary
static size_t align_to_page_size(size_t size) {
    init_page_size(); // Ensure page_size is initialized
    return (size + page_size - 1) & ~(page_size - 1);
}

struct block_meta *request_space(struct block_meta* last, size_t size) {
    struct block_meta *block;
    size_t total_request_size;

    total_request_size = align_to_page_size(size + META_SIZE);

    block = mmap(NULL, total_request_size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

    if (block == MAP_FAILED) {
        return NULL; // mmap failed.
    }

    if (last) { // NULL on first request.
        last->next = block;
    }
    block->size = size; 
    block->next = NULL;
    block->free = 0;
    block->magic = 0x12345678;
    return block;
}

struct block_meta *find_free_block(struct block_meta **last, size_t size) {
    struct block_meta *current = global_base;
    while (current && !(current->free && current->size >= size)) {
        *last = current;
        current = current->next;
    }
    return current;
}


void *malloc(size_t size) {
    struct block_meta *block;

    if (size <= 0) {
        return NULL;
    }

    if (!page_size) { 
        init_page_size();
    }

    if (!global_base) { // First call.
        block = request_space(NULL, size);
        if (!block) {
            return NULL;
        }
        global_base = block;
    } else {
        struct block_meta *last = (struct block_meta*)global_base; // Start 'last' at global_base
        block = find_free_block(&last, size);
        if (!block) { // Failed to find free block.
            block = request_space(last, size);
            if (!block) {
                return NULL;
            }
        } else {      
            block->free = 0;
            block->magic = 0x77777777;
        }
    }

    return (block + 1); // Return pointer past the metadata
}

struct block_meta *get_block_ptr(void *ptr) {
    return (struct block_meta*)ptr - 1;
}

void free(void *ptr) {
    if (!ptr) {
        return;
    }
    struct block_meta* block_ptr = get_block_ptr(ptr);
    assert(block_ptr->free == 0);
    assert(block_ptr->magic == 0x77777777 || block_ptr->magic == 0x12345678);
    block_ptr->free = 1;
    block_ptr->magic = 0x55555555;

}

void *realloc(void *ptr, size_t size) {
    if (!ptr) {
        return malloc(size);
    }

    struct block_meta* block_ptr = get_block_ptr(ptr);
    if (block_ptr->size >= size) {
        return ptr;
    }

    void *new_ptr;
    new_ptr = malloc(size);
    if (!new_ptr) {
        return NULL; // TODO: set errno on failure.
    }
    memcpy(new_ptr, ptr, block_ptr->size);
    free(ptr);
    return new_ptr;
}

void *calloc(size_t nelem, size_t elsize) {
    size_t size = nelem * elsize;
    void *ptr = malloc(size);
    if (ptr) {
        memset(ptr, 0, size);
    }
    return ptr;
}