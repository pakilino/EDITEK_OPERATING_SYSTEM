#include "syscall.h"
#include <stddef.h>
_Static_assert(offsetof(editek_syscall_frame_t,r15)==0,"syscall r15");
_Static_assert(offsetof(editek_syscall_frame_t,rax)==112,"syscall rax");
_Static_assert(offsetof(editek_syscall_frame_t,rip)==120,"syscall RIP");
_Static_assert(offsetof(editek_syscall_frame_t,cs)==128,"syscall CS");
_Static_assert(offsetof(editek_syscall_frame_t,rflags)==136,"syscall RFLAGS");
_Static_assert(offsetof(editek_syscall_frame_t,rsp)==144,"syscall RSP");
_Static_assert(offsetof(editek_syscall_frame_t,ss)==152,"syscall SS");
int main(void){return 0;}
