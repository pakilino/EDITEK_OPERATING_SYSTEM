#include "sync.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
int main(void) {
    editek_spinlock_t lock;
    editek_spinlock_init(&lock);
    assert(editek_spinlock_try_lock(&lock));
    assert(!editek_spinlock_try_lock(&lock));
    editek_spinlock_unlock(&lock);
    assert(editek_spinlock_try_lock(&lock));
    editek_spinlock_unlock(&lock);

    editek_semaphore_t sem;
    assert(editek_semaphore_init(&sem, 2, 3));
    assert(editek_semaphore_try_wait(&sem));
    assert(editek_semaphore_try_wait(&sem));
    assert(!editek_semaphore_try_wait(&sem));
    /* Blocking operations require a managed kernel thread; host tests have none. */
    assert(!editek_semaphore_wait(&sem));
    assert(sem.waiter_count == 0);
    assert(editek_semaphore_post(&sem));
    assert(editek_semaphore_post(&sem));
    assert(editek_semaphore_post(&sem));
    assert(!editek_semaphore_post(&sem));
    assert(!editek_semaphore_init(&sem, 4, 3));

    editek_ipc_queue_t q;
    editek_ipc_message_t msg;
    const char payload[] = "kernel message";
    assert(editek_ipc_queue_init(&q));
    assert(!editek_ipc_receive(&q, &msg));
    assert(!editek_ipc_receive_wait(&q, &msg));
    assert(q.receive_waiter_count == 0);
    assert(!editek_ipc_send(&q, 7, payload, EDI_IPC_MESSAGE_BYTES + 1));
    for (unsigned i = 0; i < EDI_IPC_CAPACITY; ++i)
        assert(editek_ipc_send(&q, i + 1, payload, sizeof(payload)));
    assert(!editek_ipc_send(&q, 99, payload, sizeof(payload)));
    assert(!editek_ipc_send_wait(&q, 99, payload, sizeof(payload)));
    assert(q.send_waiter_count == 0);
    for (unsigned i = 0; i < EDI_IPC_CAPACITY; ++i) {
        assert(editek_ipc_receive(&q, &msg));
        assert(msg.sender == i + 1);
        assert(msg.length == sizeof(payload));
        assert(memcmp(msg.bytes, payload, sizeof(payload)) == 0);
    }
    assert(!editek_ipc_receive(&q, &msg));
    assert(editek_ipc_send(&q, 42, payload, sizeof(payload)));
    assert(editek_ipc_close(&q));
    assert(!editek_ipc_close(&q));
    assert(!editek_ipc_send(&q, 1, payload, sizeof(payload)));
    assert(editek_ipc_receive(&q, &msg) && msg.sender == 42);
    assert(!editek_ipc_receive(&q, &msg));
    puts("synchronization and IPC primitive tests passed");
    return 0;
}
