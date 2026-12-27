#ifndef EDITEK_SYNC_H
#define EDITEK_SYNC_H
#include <stdint.h>
#define EDI_SEMAPHORE_MAX 0x7fffffffu
#define EDI_IPC_CAPACITY 16u
#define EDI_IPC_MESSAGE_BYTES 64u
#define EDI_SYNC_MAX_WAITERS 128u
/* UP kernel spinlocks mask local interrupts to prevent timer-preemption
 * deadlocks. SMP locking is not yet enabled. Lock operations are not IRQ-safe. */
typedef struct editek_spinlock { volatile uint32_t held; uint64_t irq_flags; } editek_spinlock_t;
typedef struct { editek_spinlock_t lock; volatile uint32_t count; uint32_t maximum; uint32_t waiters[EDI_SYNC_MAX_WAITERS]; uint32_t waiter_count; } editek_semaphore_t;
typedef struct { uint32_t sender; uint32_t length; uint8_t bytes[EDI_IPC_MESSAGE_BYTES]; } editek_ipc_message_t;
typedef struct {
 editek_spinlock_t lock; editek_ipc_message_t slots[EDI_IPC_CAPACITY];
 uint32_t head,tail,count,closed;
 uint32_t send_waiters[EDI_SYNC_MAX_WAITERS],send_waiter_count;
 uint32_t receive_waiters[EDI_SYNC_MAX_WAITERS],receive_waiter_count;
} editek_ipc_queue_t;
void editek_spinlock_init(editek_spinlock_t *);
void editek_spinlock_lock(editek_spinlock_t *);
int editek_spinlock_try_lock(editek_spinlock_t *);
void editek_spinlock_unlock(editek_spinlock_t *);
int editek_semaphore_init(editek_semaphore_t *,uint32_t,uint32_t);
int editek_semaphore_try_wait(editek_semaphore_t *);
/* Blocking calls are task-context only; never call them from an IRQ handler.
 * They require a live scheduler-managed thread, have no timeout, and each
 * wait queue is bounded by EDI_SYNC_MAX_WAITERS (128). Signal/post/close may
 * be called from task context; these primitives are not IRQ-safe. */
int editek_semaphore_wait(editek_semaphore_t *);
int editek_semaphore_post(editek_semaphore_t *);
int editek_ipc_queue_init(editek_ipc_queue_t *);
int editek_ipc_send(editek_ipc_queue_t *,uint32_t,const void *,uint32_t);
int editek_ipc_send_wait(editek_ipc_queue_t *,uint32_t,const void *,uint32_t);
int editek_ipc_receive(editek_ipc_queue_t *,editek_ipc_message_t *);
int editek_ipc_receive_wait(editek_ipc_queue_t *,editek_ipc_message_t *);
int editek_ipc_close(editek_ipc_queue_t *);
#endif
