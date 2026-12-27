#include "sync.h"
#include <stddef.h>
extern uint32_t scheduler_current_tid(void) __attribute__((weak));
extern int scheduler_block_current_unlock(editek_spinlock_t *) __attribute__((weak));
extern int scheduler_wake_thread(uint32_t) __attribute__((weak));
static void cpu_relax(void){__asm__ volatile("pause":::"memory");}
static uint64_t irq_save_disable(void) {
#ifdef EDI_KERNEL_BUILD
    uint64_t flags;
    __asm__ volatile("pushfq; popq %0; cli" : "=r"(flags) :: "memory");
    return flags;
#else
    return 0;
#endif
}
static void irq_restore(uint64_t flags) {
#ifdef EDI_KERNEL_BUILD
    if(flags & (1ull<<9)) __asm__ volatile("sti" ::: "memory");
#else
    (void)flags;
#endif
}
static void lock_queue(editek_spinlock_t*l){
    uint64_t flags=irq_save_disable();
    while(__atomic_exchange_n(&l->held,1u,__ATOMIC_ACQUIRE)){
        while(__atomic_load_n(&l->held,__ATOMIC_RELAXED))cpu_relax();
    }
    l->irq_flags=flags;
}
void editek_spinlock_init(editek_spinlock_t*l){
    if(l){__atomic_store_n(&l->held,0u,__ATOMIC_RELAXED);l->irq_flags=0;}
}
void editek_spinlock_lock(editek_spinlock_t*l){if(l)lock_queue(l);}
int editek_spinlock_try_lock(editek_spinlock_t*l){
    if(!l)return 0;
    uint64_t flags=irq_save_disable();
    uint32_t e=0;
    if(__atomic_compare_exchange_n(&l->held,&e,1u,0,__ATOMIC_ACQUIRE,__ATOMIC_RELAXED)){
        l->irq_flags=flags;
        return 1;
    }
    irq_restore(flags);
    return 0;
}
void editek_spinlock_unlock(editek_spinlock_t*l){
    if(l){uint64_t flags=l->irq_flags;__atomic_store_n(&l->held,0u,__ATOMIC_RELEASE);irq_restore(flags);}
}
static int add(uint32_t*a,uint32_t*n,uint32_t tid){if(!tid||*n>=EDI_SYNC_MAX_WAITERS)return 0;for(uint32_t i=0;i<*n;i++)if(a[i]==tid)return 1;a[(*n)++]=tid;return 1;}
static void remove_tid(uint32_t*a,uint32_t*n,uint32_t tid){for(uint32_t i=0;i<*n;i++)if(a[i]==tid){for(uint32_t j=i+1;j<*n;j++)a[j-1]=a[j];--*n;return;}}
static void wake_one(uint32_t*a,uint32_t*n){while(*n){uint32_t tid=a[0];remove_tid(a,n,tid);if(scheduler_wake_thread&&scheduler_wake_thread(tid))return;}}
static void wake_all(uint32_t*a,uint32_t*n){while(*n){uint32_t tid=a[0];remove_tid(a,n,tid);if(scheduler_wake_thread)(void)scheduler_wake_thread(tid);}}
static uint32_t current_tid(void){return scheduler_current_tid?scheduler_current_tid():0;}
static int block_unlock(editek_spinlock_t*l){return scheduler_block_current_unlock&&scheduler_block_current_unlock(l);}
int editek_semaphore_init(editek_semaphore_t*s,uint32_t initial,uint32_t maximum){if(!s||!maximum||maximum>EDI_SEMAPHORE_MAX||initial>maximum)return 0;editek_spinlock_init(&s->lock);s->maximum=maximum;s->waiter_count=0;__atomic_store_n(&s->count,initial,__ATOMIC_RELEASE);return 1;}
int editek_semaphore_try_wait(editek_semaphore_t*s){if(!s||!s->maximum)return 0;lock_queue(&s->lock);uint32_t c=s->count;if(!c){editek_spinlock_unlock(&s->lock);return 0;}__atomic_store_n(&s->count,c-1,__ATOMIC_RELEASE);editek_spinlock_unlock(&s->lock);return 1;}
int editek_semaphore_wait(editek_semaphore_t*s){if(!s||!s->maximum)return 0;for(;;){lock_queue(&s->lock);uint32_t c=s->count;if(c){__atomic_store_n(&s->count,c-1,__ATOMIC_RELEASE);editek_spinlock_unlock(&s->lock);return 1;}uint32_t tid=current_tid();if(!add(s->waiters,&s->waiter_count,tid)){editek_spinlock_unlock(&s->lock);return 0;}if(!block_unlock(&s->lock)){lock_queue(&s->lock);remove_tid(s->waiters,&s->waiter_count,tid);editek_spinlock_unlock(&s->lock);return 0;}}}
int editek_semaphore_post(editek_semaphore_t*s){if(!s||!s->maximum)return 0;lock_queue(&s->lock);uint32_t c=s->count;if(c>=s->maximum){editek_spinlock_unlock(&s->lock);return 0;}__atomic_store_n(&s->count,c+1,__ATOMIC_RELEASE);wake_one(s->waiters,&s->waiter_count);editek_spinlock_unlock(&s->lock);return 1;}
int editek_ipc_queue_init(editek_ipc_queue_t*q){if(!q)return 0;editek_spinlock_init(&q->lock);q->head=q->tail=q->count=q->closed=0;q->send_waiter_count=q->receive_waiter_count=0;for(uint32_t i=0;i<EDI_IPC_CAPACITY;i++){q->slots[i].sender=0;q->slots[i].length=0;}return 1;}
static int enqueue(editek_ipc_queue_t*q,uint32_t sender,const void*d,uint32_t n){if(q->closed||q->count==EDI_IPC_CAPACITY)return 0;editek_ipc_message_t*m=&q->slots[q->tail];m->sender=sender;m->length=n;const uint8_t*p=d;for(uint32_t i=0;i<n;i++)m->bytes[i]=p[i];q->tail=(q->tail+1)%EDI_IPC_CAPACITY;++q->count;return 1;}
int editek_ipc_send(editek_ipc_queue_t*q,uint32_t sender,const void*d,uint32_t n){if(!q||(!d&&n)||n>EDI_IPC_MESSAGE_BYTES)return 0;lock_queue(&q->lock);int ok=enqueue(q,sender,d,n);if(ok)wake_one(q->receive_waiters,&q->receive_waiter_count);editek_spinlock_unlock(&q->lock);return ok;}
int editek_ipc_send_wait(editek_ipc_queue_t*q,uint32_t sender,const void*d,uint32_t n){if(!q||(!d&&n)||n>EDI_IPC_MESSAGE_BYTES)return 0;for(;;){lock_queue(&q->lock);if(q->closed){editek_spinlock_unlock(&q->lock);return 0;}if(enqueue(q,sender,d,n)){wake_one(q->receive_waiters,&q->receive_waiter_count);editek_spinlock_unlock(&q->lock);return 1;}uint32_t tid=current_tid();if(!add(q->send_waiters,&q->send_waiter_count,tid)){editek_spinlock_unlock(&q->lock);return 0;}if(!block_unlock(&q->lock)){lock_queue(&q->lock);remove_tid(q->send_waiters,&q->send_waiter_count,tid);editek_spinlock_unlock(&q->lock);return 0;}}}
static int dequeue(editek_ipc_queue_t*q,editek_ipc_message_t*m){if(!q->count)return 0;*m=q->slots[q->head];q->head=(q->head+1)%EDI_IPC_CAPACITY;--q->count;return 1;}
int editek_ipc_receive(editek_ipc_queue_t*q,editek_ipc_message_t*m){if(!q||!m)return 0;lock_queue(&q->lock);int ok=dequeue(q,m);if(ok)wake_one(q->send_waiters,&q->send_waiter_count);editek_spinlock_unlock(&q->lock);return ok;}
int editek_ipc_receive_wait(editek_ipc_queue_t*q,editek_ipc_message_t*m){if(!q||!m)return 0;for(;;){lock_queue(&q->lock);if(dequeue(q,m)){wake_one(q->send_waiters,&q->send_waiter_count);editek_spinlock_unlock(&q->lock);return 1;}if(q->closed){editek_spinlock_unlock(&q->lock);return 0;}uint32_t tid=current_tid();if(!add(q->receive_waiters,&q->receive_waiter_count,tid)){editek_spinlock_unlock(&q->lock);return 0;}if(!block_unlock(&q->lock)){lock_queue(&q->lock);remove_tid(q->receive_waiters,&q->receive_waiter_count,tid);editek_spinlock_unlock(&q->lock);return 0;}}}
int editek_ipc_close(editek_ipc_queue_t*q){if(!q)return 0;lock_queue(&q->lock);if(q->closed){editek_spinlock_unlock(&q->lock);return 0;}q->closed=1;wake_all(q->send_waiters,&q->send_waiter_count);wake_all(q->receive_waiters,&q->receive_waiter_count);editek_spinlock_unlock(&q->lock);return 1;}
