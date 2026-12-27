#include "sync.h"
#include <stddef.h>

static void cpu_relax(void) { __asm__ volatile("pause" ::: "memory"); }
static void lock_queue(editek_spinlock_t *lock) {
    while (__atomic_exchange_n(&lock->held, 1u, __ATOMIC_ACQUIRE)) {
        while (__atomic_load_n(&lock->held, __ATOMIC_RELAXED)) cpu_relax();
    }
}
void editek_spinlock_init(editek_spinlock_t *lock) {
    if (lock) __atomic_store_n(&lock->held, 0u, __ATOMIC_RELAXED);
}
void editek_spinlock_lock(editek_spinlock_t *lock) {
    if (lock) lock_queue(lock);
}
int editek_spinlock_try_lock(editek_spinlock_t *lock) {
    uint32_t expected = 0;
    return lock && __atomic_compare_exchange_n(&lock->held, &expected, 1u, 0,
                                                __ATOMIC_ACQUIRE, __ATOMIC_RELAXED);
}
void editek_spinlock_unlock(editek_spinlock_t *lock) {
    if (lock) __atomic_store_n(&lock->held, 0u, __ATOMIC_RELEASE);
}
int editek_semaphore_init(editek_semaphore_t *sem, uint32_t initial, uint32_t maximum) {
    if (!sem || !maximum || maximum > EDI_SEMAPHORE_MAX || initial > maximum) return 0;
    sem->maximum = maximum;
    __atomic_store_n(&sem->count, initial, __ATOMIC_RELEASE);
    return 1;
}
int editek_semaphore_try_wait(editek_semaphore_t *sem) {
    if (!sem || !sem->maximum) return 0;
    uint32_t current = __atomic_load_n(&sem->count, __ATOMIC_ACQUIRE);
    while (current) {
        if (__atomic_compare_exchange_n(&sem->count, &current, current - 1u, 1,
                                        __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return 1;
    }
    return 0;
}
int editek_semaphore_post(editek_semaphore_t *sem) {
    if (!sem || !sem->maximum) return 0;
    uint32_t current = __atomic_load_n(&sem->count, __ATOMIC_ACQUIRE);
    for (;;) {
        if (current >= sem->maximum) return 0;
        if (__atomic_compare_exchange_n(&sem->count, &current, current + 1u, 1,
                                        __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return 1;
    }
}
int editek_ipc_queue_init(editek_ipc_queue_t *queue) {
    if (!queue) return 0;
    editek_spinlock_init(&queue->lock);
    queue->head = queue->tail = queue->count = queue->closed = 0;
    for (uint32_t i = 0; i < EDI_IPC_CAPACITY; ++i) {
        queue->slots[i].sender = 0;
        queue->slots[i].length = 0;
    }
    return 1;
}
int editek_ipc_send(editek_ipc_queue_t *queue, uint32_t sender,
                    const void *data, uint32_t length) {
    if (!queue || (!data && length) || length > EDI_IPC_MESSAGE_BYTES) return 0;
    lock_queue(&queue->lock);
    if (queue->closed || queue->count == EDI_IPC_CAPACITY) {
        editek_spinlock_unlock(&queue->lock);
        return 0;
    }
    editek_ipc_message_t *slot = &queue->slots[queue->tail];
    slot->sender = sender;
    slot->length = length;
    const uint8_t *src = (const uint8_t *)data;
    for (uint32_t i = 0; i < length; ++i) slot->bytes[i] = src[i];
    queue->tail = (queue->tail + 1u) % EDI_IPC_CAPACITY;
    ++queue->count;
    editek_spinlock_unlock(&queue->lock);
    return 1;
}
int editek_ipc_receive(editek_ipc_queue_t *queue, editek_ipc_message_t *message) {
    if (!queue || !message) return 0;
    lock_queue(&queue->lock);
    if (!queue->count) {
        editek_spinlock_unlock(&queue->lock);
        return 0;
    }
    *message = queue->slots[queue->head];
    queue->head = (queue->head + 1u) % EDI_IPC_CAPACITY;
    --queue->count;
    editek_spinlock_unlock(&queue->lock);
    return 1;
}
int editek_ipc_close(editek_ipc_queue_t *queue) {
    if (!queue) return 0;
    lock_queue(&queue->lock);
    if (queue->closed) {
        editek_spinlock_unlock(&queue->lock);
        return 0;
    }
    queue->closed = 1;
    editek_spinlock_unlock(&queue->lock);
    return 1;
}
