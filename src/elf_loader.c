#include "elf_loader.h"
#include "paging.h"
#include <stddef.h>
#include <stdint.h>
#define USER_MIN 0x10000ULL
#define USER_TOP 0x0000800000000000ULL
#define PAGE_MASK (VMM_PAGE_SIZE-1u)
#define MAX_IMAGE (64u*1024u*1024u)
typedef struct __attribute__((packed)){uint8_t ident[16];uint16_t type,machine;uint32_t version;uint64_t entry,phoff,shoff;uint32_t flags;uint16_t ehsize,phentsize,phnum,shentsize,shnum,shstrndx;} ehdr_t;
typedef struct __attribute__((packed)){uint32_t type,flags;uint64_t offset,vaddr,paddr,filesz,memsz,align;} phdr_t;
static int range_ok(uint64_t o,uint64_t n,size_t z){return o<=z&&n<=(uint64_t)z-o;}
static int add_ok(uint64_t a,uint64_t b,uint64_t*out){if(b>UINT64_MAX-a)return 0;*out=a+b;return 1;}
static int zero_user_page(editek_process_t *proc, uint64_t virtual_address) {
 uint64_t physical=0,flags=0;
 if(!editek_as_translate(&proc->address_space,virtual_address,&physical,&flags)||
    !(flags&VMM_PAGE_USER)) return 0;
 uint8_t *page=(uint8_t *)proc->address_space.vmm.phys_to_virt(
     proc->address_space.vmm.context,physical&~PAGE_MASK);
 if(!page) return 0;
 for(size_t i=0;i<VMM_PAGE_SIZE;i++) page[i]=0;
 return 1;
}
int editek_elf_validate(const void *image,size_t size,editek_elf_image_info_t*out){
 if(!image||!out||size<sizeof(ehdr_t)||size>MAX_IMAGE)return 0;
 const uint8_t*b=image;const ehdr_t*e=(const ehdr_t*)b;
 if(e->ident[0]!=0x7f||e->ident[1]!='E'||e->ident[2]!='L'||e->ident[3]!='F'||e->ident[4]!=2||e->ident[5]!=1||e->ident[6]!=1||e->type!=2||e->machine!=62||e->version!=1||e->ehsize!=sizeof(*e)||e->phentsize!=sizeof(phdr_t)||!e->phnum||e->phnum>64||!range_ok(e->phoff,(uint64_t)e->phnum*e->phentsize,size))return 0;
 out->entry=e->entry;out->segment_count=0;int entry_x=0;const phdr_t*p=(const phdr_t*)(b+e->phoff);
 for(uint16_t i=0;i<e->phnum;i++){
  if(p[i].type!=1){if(p[i].type==2||p[i].type==3||p[i].type==7)return 0;continue;}
  if(out->segment_count>=EDI_ELF_MAX_LOAD_SEGMENTS||!p[i].memsz||p[i].filesz>p[i].memsz||!range_ok(p[i].offset,p[i].filesz,size)||(p[i].offset&PAGE_MASK)||(p[i].vaddr&PAGE_MASK)||(p[i].align&&p[i].align!=VMM_PAGE_SIZE)||(p[i].flags&~7u)||((p[i].flags&6u)==6u))return 0;
  uint64_t end=0;if(p[i].vaddr<USER_MIN||p[i].vaddr>=USER_TOP||!add_ok(p[i].vaddr,p[i].memsz,&end)||end>USER_TOP)return 0;
  uint64_t rounded=(end+PAGE_MASK)&~PAGE_MASK;if(rounded<end||rounded>USER_TOP)return 0;
  if((p[i].flags&1u)&&e->entry>=p[i].vaddr&&e->entry<end)entry_x=1;
  for(uint32_t j=0;j<out->segment_count;j++){uint64_t oe=out->segments[j].virtual_address+out->segments[j].memory_size;uint64_t ro=(oe+PAGE_MASK)&~PAGE_MASK;if(p[i].vaddr<ro&&rounded>out->segments[j].virtual_address)return 0;}
  editek_elf_segment_t*s=&out->segments[out->segment_count++];s->offset=p[i].offset;s->virtual_address=p[i].vaddr;s->file_size=p[i].filesz;s->memory_size=p[i].memsz;s->flags=p[i].flags;
 }
 return out->segment_count&&entry_x;
}
int editek_elf_load(editek_process_t*proc,const void*image,size_t size,uint64_t stack_top,editek_elf_loaded_image_t*out){
 editek_elf_image_info_t info;if(!proc||!proc->address_space.initialized||!out||(stack_top&PAGE_MASK)||stack_top<EDI_ELF_STACK_PAGES*VMM_PAGE_SIZE||stack_top>=USER_TOP||!editek_elf_validate(image,size,&info))return 0;
 uint64_t stack_base=stack_top-EDI_ELF_STACK_PAGES*VMM_PAGE_SIZE;
 for(uint32_t i=0;i<info.segment_count;i++){uint64_t e=info.segments[i].virtual_address+info.segments[i].memory_size;uint64_t re=(e+PAGE_MASK)&~PAGE_MASK;if(info.segments[i].virtual_address<stack_top&&re>stack_base)return 0;}
 uint64_t mapped[EDI_ELF_MAX_LOAD_SEGMENTS*16u+EDI_ELF_STACK_PAGES];size_t count=0;const uint8_t*b=image;
 for(uint32_t i=0;i<info.segment_count;i++){
  const editek_elf_segment_t*s=&info.segments[i];uint64_t end=s->virtual_address+s->memory_size,rounded=(end+PAGE_MASK)&~PAGE_MASK,flags=VMM_PAGE_USER;
  if(s->flags&2u)flags|=VMM_PAGE_WRITABLE;if(!(s->flags&1u))flags|=VMM_PAGE_NO_EXEC;
  for(uint64_t va=s->virtual_address;va<rounded;va+=VMM_PAGE_SIZE){if(count>=sizeof(mapped)/sizeof(mapped[0])||!editek_as_map_owned(&proc->address_space,va,flags))goto fail;mapped[count++]=va;if(!zero_user_page(proc,va))goto fail;}
  uint64_t copied=0;while(copied<s->file_size){uint64_t va=s->virtual_address+copied,pa=0,pf=0;if(!editek_as_translate(&proc->address_space,va,&pa,&pf)||!(pf&VMM_PAGE_USER))goto fail;void*page=proc->address_space.vmm.phys_to_virt(proc->address_space.vmm.context,pa&~PAGE_MASK);if(!page)goto fail;size_t off=(size_t)(va&PAGE_MASK),n=(size_t)(VMM_PAGE_SIZE-off);if((uint64_t)n>s->file_size-copied)n=(size_t)(s->file_size-copied);for(size_t k=0;k<n;k++)((uint8_t*)page)[off+k]=b[s->offset+copied+k];copied+=n;}
 }
 for(uint64_t va=stack_base;va<stack_top;va+=VMM_PAGE_SIZE){if(count>=sizeof(mapped)/sizeof(mapped[0])||!editek_as_map_owned(&proc->address_space,va,VMM_PAGE_USER|VMM_PAGE_WRITABLE|VMM_PAGE_NO_EXEC))goto fail;mapped[count++]=va;if(!zero_user_page(proc,va))goto fail;}
 out->entry=info.entry;out->stack_top=stack_top;out->segment_count=info.segment_count;return 1;
fail: while(count)(void)editek_as_unmap_owned(&proc->address_space,mapped[--count]);return 0;
}
static void app_launch_abandon_process(const editek_app_launch_ops_t *ops,
                                      editek_process_t *process) {
 if(!ops||!process) return;
 uint32_t pid=process->pid;
 (void)ops->exit_process(ops->context,process,-1);
 (void)ops->reap_process(ops->context,pid);
}

int editek_app_launch(const editek_app_launch_ops_t *ops,
                      const editek_app_launch_config_t *config,
                      int node_id, size_t file_size, uint32_t *process_id) {
 if(process_id) *process_id=0;
 if(!ops||!config||node_id<0||!ops->allocate||!ops->deallocate||
    !ops->read_file||!ops->create_process||!ops->load_image||
    !ops->create_thread||!ops->exit_process||!ops->reap_process||
    !config->process_name||!config->thread_name||!config->thread_entry)
  return 0;
 size_t image_limit=config->max_image_size;
 if(!image_limit||image_limit>MAX_IMAGE) image_limit=MAX_IMAGE;
 if(file_size<sizeof(ehdr_t)||file_size>image_limit) return 0;

 void *image=ops->allocate(ops->context,file_size);
 if(!image) return 0;
 size_t bytes_read=0;
 if(!ops->read_file(ops->context,node_id,0,image,file_size,&bytes_read)||
    bytes_read!=file_size) {
  ops->deallocate(ops->context,image);
  return 0;
 }

 editek_process_t *process=ops->create_process(
     ops->context,config->parent_pid,config->process_name);
 if(!process) {
  ops->deallocate(ops->context,image);
  return 0;
 }

 editek_elf_loaded_image_t loaded={0};
 int loaded_ok=ops->load_image(ops->context,process,image,file_size,
                               config->stack_top,&loaded);
 ops->deallocate(ops->context,image);
 if(!loaded_ok || !loaded.entry || loaded.entry>=USER_TOP ||
    !loaded.stack_top || loaded.stack_top!=config->stack_top ||
    (loaded.stack_top&(VMM_PAGE_SIZE-1u)) ||
    !loaded.segment_count ||
    loaded.segment_count>EDI_ELF_MAX_LOAD_SEGMENTS) {
  app_launch_abandon_process(ops,process);
  return 0;
 }

 editek_app_thread_context_t *thread_context=
     (editek_app_thread_context_t *)ops->allocate(
         ops->context,sizeof(*thread_context));
 if(!thread_context) {
  app_launch_abandon_process(ops,process);
  return 0;
 }
 thread_context->entry=loaded.entry;
 thread_context->stack_top=loaded.stack_top;
 if(!ops->create_thread(ops->context,process->pid,config->thread_name,
                        config->thread_entry,thread_context)) {
  ops->deallocate(ops->context,thread_context);
  app_launch_abandon_process(ops,process);
  return 0;
 }
 if(process_id) *process_id=process->pid;
 return 1;
}

