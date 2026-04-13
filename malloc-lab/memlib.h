/*
 * 한글 안내 주석
 * - 가상 힙 메모리 API 선언 파일입니다.
 */

#include <unistd.h>

// memlib.c안에서만? 쓸꺼니까 얘는 ex

void mem_init(void);               
void mem_deinit(void);
void *mem_sbrk(int incr);
void mem_reset_brk(void); 
void *mem_heap_lo(void);
void *mem_heap_hi(void);
size_t mem_heapsize(void);
size_t mem_pagesize(void);

